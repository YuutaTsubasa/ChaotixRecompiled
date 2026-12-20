// VS RACE online (issue #203) without the ROM: the link between a race's
// devices (net/vs_link.h) over the in-process network with latency, jitter and
// loss. Two to four devices in every mix of players; the games are stand-ins
// that send made-up pads. The ROM tests (tests/CMakeLists.txt, vs_race*) race
// the real game.
#include "frontend/vs_race.h"
#include "net/loopback.h"
#include "net/vs_link.h"
#include "test_framework.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace chaotix;
using vs_race::Race;
using net::LoopbackNetwork;
using net::VsLink;
using net::VsMsg;
using Phase = net::VsLink::Phase;

namespace {

net::Identity identity(const std::string& rom = "rom") {
    net::Identity id;
    id.protocol = net::kVsProtocolVersion;
    id.game_version = "1.0";
    id.rom_sha1 = rom;
    id.data_sha1 = rom;
    return id;
}

std::vector<uint8_t> fake_state(size_t n, uint32_t seed) {
    std::vector<uint8_t> s(n);
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        s[i] = uint8_t(seed >> 24);
    }
    return s;
}

ghost::Settings settings(int wide) {
    ghost::Settings s;
    s.wide_enabled = wide > 0;
    s.wide_extra = wide;
    return s;
}

stage_select::Request stage(int place = 2, int level = 1, int attime = 2) {
    stage_select::Request st;
    st.place = uint16_t(place);
    st.level = uint16_t(level);
    st.attime = uint16_t(attime);
    return st;
}

LoopbackNetwork::Conditions lossy() {
    LoopbackNetwork::Conditions c;
    c.latency_ms = 60;
    c.jitter_ms = 25;
    c.loss = 0.1;
    return c;
}

uint16_t pad_of(int race, int player, uint32_t frame) {
    return uint16_t((frame * 7 + uint32_t(player) * 1009 + uint32_t(race) * 77) ^ (frame >> 3));
}

// What a player does in a race.
struct Script {
    uint32_t goal = 0;        // at the goal on this frame (0: never)
    uint32_t lose = 0;        // loses on this frame...
    Race::Loss how = Race::Loss::Surrender;
    uint32_t out = 0;
    uint32_t pause_from = 0;  // holds the pause from this frame, for pause_ms
    uint32_t pause_ms = 0;
    uint32_t stand_still_at = 0;   // the game runs no further
    uint32_t state = 0;            // its start state's size (0: the usual)
};

// Devices with stand-in games: each local player runs a frame a step.
struct Party {
    struct Game {
        net::VsProgress g;
        uint32_t paused_ms = 0;
        std::vector<uint32_t> heard;   // the pads of others, by arrival
    };
    struct Device {
        VsLink link;
        bool on = true;                    // off: its program hangs
        std::vector<Game> games;           // by player number: own ones run, others' pads collected
        uint16_t race = 0;
    };
    LoopbackNetwork net;
    uint32_t now = 1;
    std::vector<std::unique_ptr<Device>> d;
    std::vector<Script> scripts = std::vector<Script>(size_t(kVsMaxPlayers));
    std::vector<int> brings;
    VsLink::Options options;

    Party(const LoopbackNetwork::Conditions& c, uint32_t seed, const std::vector<int>& players, int most = kVsMaxPlayers,
          const vs_race::Rules& rules = {})
        : net(c, seed), brings(players) {
        // One after the other, so that device 1's players come before 2's.
        for (size_t i = 0; i < players.size(); ++i) {
            add(int(i), players[i], most, rules);
            until([&] { return link(0).devices().size() == i + 1 || link(int(i)).phase() == Phase::Ended; }, 900);
        }
    }
    static std::vector<net::VsEntry> entries(int device, int n) {
        std::vector<net::VsEntry> e;
        for (int k = 0; k < n; ++k)
            e.push_back({net::VsTeam{uint16_t((device + k) % 2 ? 3 : 2), uint16_t(k % 2 ? 4 : 7)},
                         std::string(1, char('A' + device)) + std::to_string(k + 1)});
        return e;
    }
    void add(int i, int n, int most = kVsMaxPlayers, const vs_race::Rules& rules = {}) {
        d.push_back(std::make_unique<Device>());
        if (i == 0) d[0]->link.host(net.make(0), identity(), stage(), entries(0, n), most, options, now, rules);
        else d.back()->link.join(net.make(i), LoopbackNetwork::endpoint(0), identity(), entries(i, n), options, now);
    }
    VsLink& link(int i) { return d[size_t(i)]->link; }
    void step(uint32_t ms = 16) {
        now += ms;
        net.set_now(double(now));
        for (auto& p : d)
            if (p->on) run(*p, ms);
    }
    void steps(int n) {
        for (int i = 0; i < n; ++i) step();
    }
    bool until(const std::function<bool()>& done, int most = 4000) {
        for (int i = 0; i < most; ++i) {
            if (done()) return true;
            step();
        }
        return done();
    }
    void run(Device& dev, uint32_t ms) {
        VsLink& l = dev.link;
        l.update(now);
        const bool racing = l.phase() == Phase::Racing || (l.phase() == Phase::Ended && !l.over());
        if (racing && dev.race != l.race_number()) {
            dev.race = l.race_number();
            dev.games.assign(l.racers().size(), Game{});
        }
        for (size_t p = 0; p < dev.games.size(); ++p) {
            Game& game = dev.games[p];
            if (!l.local(int(p))) {
                std::vector<uint32_t> pads;
                std::vector<ghost::SettingsChange> ch;
                l.take(int(p), pads, ch);
                game.heard.insert(game.heard.end(), pads.begin(), pads.end());
                continue;
            }
            if (!racing) continue;
            const Script& s = scripts[p];
            net::VsProgress& g = game.g;
            if (!g.started) l.set_start(int(p), fake_state(s.state ? s.state : 20000 + p * 3001, uint32_t(p) + 1));
            g.started = true;
            g.pausing = s.pause_from && g.frames >= s.pause_from && game.paused_ms < s.pause_ms;
            if (g.pausing) game.paused_ms += ms;
            if (!l.frozen() && !(s.stand_still_at && g.frames >= s.stand_still_at)) {
                l.push(int(p), pad_of(dev.race, int(p), g.frames), settings(g.frames < 100 ? 53 : 80));
                ++g.frames;
                if (s.goal && g.frames == s.goal) g.goal = true, g.goal_frame = s.goal;
                if (g.goal && g.frames == s.goal + 5) g.timed = true, g.time = int32_t(s.goal - 30);
                if (s.lose && g.frames == s.lose) g.loss = s.how, g.loss_frame = s.lose;
                if (s.out && g.frames == s.out) g.out = true, g.out_frame = s.out;
            }
            l.set_progress(int(p), g);
        }
    }
    bool all(Phase ph) {
        for (auto& p : d)
            if (p->on && p->link.phase() != ph) return false;
        return true;
    }
    void ready(int i, bool on = true) { link(i).ready(on, entries(i, brings[size_t(i)])); }
    // Everyone in, ready and racing.
    void start() {
        until([&] {
            int n = 0;
            for (int b : brings) n += b;
            for (auto& p : d)
                if (p->on && p->link.players_here() != n) return false;
            return true;
        });
        for (size_t i = 0; i < d.size(); ++i) ready(int(i));
        CHECK(until([&] { return all(Phase::Racing); }, 400));
    }
    bool ended() {
        for (auto& p : d)
            if (p->on && !p->link.over()) return false;
        return true;
    }
    // "2 0 1 3: 1 2 3 3 ..." as device i has it, with every fact.
    std::string result(int i) {
        const Race& r = link(i).race();
        std::string s = std::to_string(int(r.end())) + "/" + std::to_string(r.winner());
        for (const Race::Standing& t : r.ranking())
            s += " " + std::to_string(t.player) + "=" + std::to_string(t.place) + "(" + r.time_text(t.player) + ")";
        return s;
    }
    // The same result everywhere; device `from`'s.
    std::string same_result(int from = 0) {
        const std::string want = result(from);
        for (size_t i = 0; i < d.size(); ++i)
            if (d[i]->on && link(int(i)).phase() != Phase::Ended) CHECK_STR(result(int(i)), want);
        return want;
    }
    // Every other player's pads, as far as they have come, are the ones run.
    void check_pads(bool whole = false) {
        for (auto& p : d)
            for (size_t k = 0; k < p->games.size(); ++k) {
                if (p->link.local(int(k))) continue;
                const std::vector<uint32_t>& h = p->games[k].heard;
                bool same = true;
                for (size_t f = 0; f < h.size(); ++f) same &= h[f] == pad_of(p->race, int(k), uint32_t(f));
                CHECK(same);
                if (whole) CHECK(h.size() > 100);
            }
    }
    void check_starts() {
        for (auto& p : d)
            for (size_t k = 0; k < p->games.size(); ++k) {
                CHECK(p->link.start_ready(int(k)));
                if (p->link.start_ready(int(k)))
                    CHECK(p->link.start(int(k)) == fake_state(20000 + k * 3001, uint32_t(k) + 1));
            }
    }
};

// A device that speaks the protocol as it likes.
struct Stranger {
    std::unique_ptr<net::Transport> t;
    uint32_t session = 0;
    uint32_t ms = 1;
    explicit Stranger(LoopbackNetwork& n, int side) : t(n.make(side)) {}
    void send(net::VsMessage m) {
        m.session = session;
        m.send_ms = ++ms;
        const std::vector<uint8_t> b = net::encode(m);
        t->send(LoopbackNetwork::endpoint(0), b.data(), b.size());
    }
    void hello(int count = 1, const net::Identity& id = identity()) {
        net::VsMessage h;
        h.type = VsMsg::Hello;
        h.identity = id;
        h.count = uint8_t(count);
        send(h);
    }
    void lobby(int players, bool ready, uint16_t offer = 1, uint16_t race = 0) {
        net::VsMessage m;
        m.type = VsMsg::Lobby;
        m.offer = offer;
        m.race = race;
        m.devices.push_back({0, ready, false, Party::entries(5, players)});
        send(m);
    }
    // Everything there is, the last of each type kept.
    std::vector<net::VsMessage> read() {
        std::vector<net::VsMessage> all;
        net::Endpoint from;
        std::vector<uint8_t> b;
        net::VsMessage m;
        while (t->receive(from, b))
            if (net::decode(b.data(), b.size(), m)) {
                if (m.type == VsMsg::Welcome) session = m.session;
                all.push_back(m);
            }
        return all;
    }
    const net::VsMessage* find(const std::vector<net::VsMessage>& all, VsMsg type) {
        for (auto it = all.rbegin(); it != all.rend(); ++it)
            if (it->type == type) return &*it;
        return nullptr;
    }
};

} // namespace

// ---- the wire -------------------------------------------------------------------

TEST(vs_link, messages_round_trip) {
    net::VsMessage m;
    m.type = VsMsg::Run;
    m.session = 0x12345678u;
    m.race = 3;
    m.acks = {{1, 77}, {3, 1234567}};
    m.sections.resize(2);
    net::VsSection& s = m.sections[0];
    s.player = 2;
    s.progress.started = true;
    s.progress.frames = 4000;
    s.progress.goal = true;
    s.progress.goal_frame = 3999;
    s.progress.timed = true;
    s.progress.time = 2086;
    s.progress.pausing = true;
    s.progress.loss = Race::Loss::NoRings;
    s.progress.loss_frame = 480;
    s.progress.out = true;
    s.progress.out_frame = 470;
    s.state_size = 143663;
    s.state_crc = 0xDEADBEEFu;
    s.first = 1000;
    for (int i = 0; i < 100; ++i) s.pads.push_back(uint16_t(i * 37));
    s.changes.push_back({1000, settings(53)});
    s.changes.push_back({1050, settings(0)});
    m.sections[1].player = 0;
    m.sections[1].progress.left = true;
    m.send_ms = 5;
    m.echo_ms = 6;
    const std::vector<uint8_t> bytes = net::encode(m);
    net::VsMessage d;
    CHECK(net::decode(bytes.data(), bytes.size(), d));
    CHECK(d.type == VsMsg::Run);
    CHECK_EQ(d.session, 0x12345678u);
    CHECK_EQ(d.race, 3);
    CHECK_EQ(d.acks.size(), size_t(2));
    CHECK_EQ(d.acks[1].pads, 1234567u);
    CHECK_EQ(d.sections.size(), size_t(2));
    const net::VsSection& e = d.sections[0];
    CHECK_EQ(int(e.player), 2);
    CHECK(e.progress.started && e.progress.goal && e.progress.timed && e.progress.out && e.progress.pausing);
    CHECK_EQ(e.progress.frames, 4000u);
    CHECK_EQ(e.progress.goal_frame, 3999u);
    CHECK_EQ(e.progress.time, 2086);
    CHECK(e.progress.loss == Race::Loss::NoRings);
    CHECK_EQ(e.progress.loss_frame, 480u);
    CHECK_EQ(e.progress.out_frame, 470u);
    CHECK_EQ(e.state_size, 143663u);
    CHECK_EQ(e.state_crc, 0xDEADBEEFu);
    CHECK_EQ(e.first, 1000u);
    CHECK(e.pads == s.pads);
    CHECK_EQ(e.changes.size(), size_t(2));
    CHECK(e.changes[0].settings == settings(53));
    CHECK(e.changes[1].settings == settings(0));
    CHECK(d.sections[1].progress.left);
    // A broken one is refused, not half read.
    for (size_t n = 0; n < bytes.size(); ++n) CHECK(!net::decode(bytes.data(), n, d));
    std::vector<uint8_t> bad = bytes;
    bad[0] ^= 0xFF;  // not "CXVS"
    CHECK(!net::decode(bad.data(), bad.size(), d));
    m.sections[0].progress.frames = net::kVsMaxFrames + 1;
    const std::vector<uint8_t> longer = net::encode(m);
    CHECK(!net::decode(longer.data(), longer.size(), d));

    net::VsMessage w;
    w.type = VsMsg::Hello;
    w.identity = identity("abc");
    w.identity.must_match = "music=1";
    w.count = 3;
    const std::vector<uint8_t> wb = net::encode(w);
    CHECK(net::decode(wb.data(), wb.size(), d));
    CHECK_STR(d.identity.rom_sha1, std::string("abc"));
    CHECK_STR(d.identity.must_match, std::string("music=1"));
    CHECK_EQ(int(d.count), 3);
}

TEST(vs_link, the_lobby_the_start_and_the_result_round_trip_and_bad_ones_are_refused) {
    net::VsMessage l;
    l.type = VsMsg::Lobby;
    l.race = 2;
    l.offer = 9;
    l.you = 1;
    l.max_players = 4;
    l.race_on = true;
    l.stage = stage(4, 5, 6);
    l.rules.pause = false;
    l.rules.end = vs_race::EndRule::BothFinish;
    l.rules.bosses = false;
    l.rules.ringless_loses = true;
    l.devices.push_back({0, true, true, Party::entries(0, 2)});
    l.devices.push_back({1, false, false, Party::entries(1, 1)});
    net::VsMessage st;
    st.type = VsMsg::Start;
    st.race = 2;
    st.stage = stage(4, 5, 6);
    st.rules = l.rules;
    st.racers = {{Party::entries(0, 1)[0], 0}, {Party::entries(1, 1)[0], 1}, {Party::entries(2, 1)[0], 2}};
    net::VsMessage r;
    r.type = VsMsg::Result;
    r.race = 2;
    r.end = Race::End::Goal;
    r.winner = 1;
    r.result.resize(3);
    r.result[1].frames = 900;
    r.result[1].goal = true;
    r.result[1].goal_frame = 880;
    r.result[2].left = true;
    r.result[2].frames = r.result[2].left_frame = 300;
    net::VsMessage d;
    for (const net::VsMessage* m : {&l, &st, &r}) {
        const std::vector<uint8_t> b = net::encode(*m);
        CHECK(b.size() < net::kMaxDatagram);
        CHECK(net::decode(b.data(), b.size(), d));
        for (size_t n = 0; n < b.size(); ++n) CHECK(!net::decode(b.data(), n, d));
        // No byte changed makes a message with something out of range.
        for (size_t i = 0; i < b.size(); ++i)
            for (int v : {0x00, 0x05, 0x7F, 0xFF}) {
                std::vector<uint8_t> x = b;
                x[i] = uint8_t(v);
                net::VsMessage e;
                if (!net::decode(x.data(), x.size(), e) || e.type != m->type) continue;
                CHECK(int(e.rules.end) >= 0 && int(e.rules.end) < vs_race::kEndRules);
                CHECK(e.devices.size() <= size_t(kVsMaxPlayers) && e.racers.size() <= size_t(kVsMaxPlayers));
                CHECK(e.winner >= -1 && e.winner < int(std::max<size_t>(e.result.size(), 1)));
                for (const net::VsDevice& dev : e.devices)
                    for (const net::VsEntry& p : dev.players) {
                        CHECK_STR(p.name, vs_race::clean_name(p.name));
                        CHECK(p.team.player < stage_select::kCharacterCount);
                    }
            }
    }
    std::vector<uint8_t> b = net::encode(l);
    CHECK(net::decode(b.data(), b.size(), d));
    CHECK(d.rules == l.rules);
    CHECK(d.race_on);
    CHECK_EQ(d.devices.size(), size_t(2));
    CHECK(d.devices[0].players == l.devices[0].players);
    CHECK(d.devices[0].ready && !d.devices[1].ready);
    // A name as another program might send it, and too many players.
    l.devices[0].players[0].name = "<script>%n%n a name that does not end";
    b = net::encode(l);
    if (net::decode(b.data(), b.size(), d))
        CHECK_STR(d.devices[0].players[0].name, vs_race::clean_name(d.devices[0].players[0].name));
    for (int i = 0; i < kVsMaxPlayers; ++i) l.devices.push_back({uint8_t(2 + i), false, false, Party::entries(2, 1)});
    b = net::encode(l);
    CHECK(!net::decode(b.data(), b.size(), d));
    b = net::encode(r);
    CHECK(net::decode(b.data(), b.size(), d));
    CHECK(d.end == Race::End::Goal);
    CHECK_EQ(int(d.winner), 1);
    CHECK_EQ(d.result[1].goal_frame, 880u);
    CHECK_EQ(d.result[2].left_frame, 300u);
}

// ---- a race ------------------------------------------------------------------------

TEST(vs_link, every_mix_of_devices_races_and_gets_the_same_ranking) {
    const std::vector<std::vector<int>> mixes = {{1, 1}, {2, 1}, {1, 2}, {1, 1, 1}, {2, 2}, {3, 1}, {1, 3}, {2, 1, 1}, {1, 2, 1}, {1, 1, 1, 1}};
    uint32_t seed = 3;
    for (const std::vector<int>& mix : mixes) {
        vs_race::Rules rules;
        rules.end = vs_race::EndRule::BothFinish;
        Party p(lossy(), seed++, mix, kVsMaxPlayers, rules);
        p.scripts[0].goal = 700;
        p.scripts[1].goal = 620;
        p.scripts[2].goal = 810;
        p.scripts[3].goal = 700;
        p.start();
        size_t n = 0;
        for (int b : mix) n += size_t(b);
        for (size_t i = 0; i < mix.size(); ++i) {
            CHECK_EQ(p.link(int(i)).racers().size(), n);
            CHECK_EQ(p.link(int(i)).stage().place, 2);
            CHECK(p.link(int(i)).rules() == rules);
            int own = 0;
            for (size_t k = 0; k < n; ++k) own += p.link(int(i)).local(int(k));
            CHECK_EQ(own, mix[i]);
        }
        CHECK(p.until([&] { return p.ended(); }));
        p.check_pads(true);
        p.check_starts();
        const std::string r = p.same_result();
        const Race& race = p.link(0).race();
        CHECK_EQ(race.winner(), 1);
        CHECK_EQ(race.place(1), 1);
        CHECK_EQ(race.place(0), 2);
        if (n > 2) CHECK_EQ(race.place(2), n == 4 ? 4 : 3);
        if (n > 3) CHECK_EQ(race.place(3), 2);
        CHECK(p.net.lost() > 0);
        CHECK(p.link(0).ping_ms() >= 100 && p.link(0).ping_ms() < 300);
        (void)r;
    }
}

TEST(vs_link, settings_changes_arrive_at_the_frame_they_were_made) {
    Party p(lossy(), 7, {1, 1, 1});
    p.start();
    std::vector<ghost::SettingsChange> got;
    std::vector<uint32_t> pads;
    // (Device 1's first: this test takes them itself.)
    Party::Device& dev = *p.d[1];
    for (int i = 0; i < 200; ++i) {
        p.now += 16;
        p.net.set_now(double(p.now));
        p.run(*p.d[0], 16);
        p.run(*p.d[2], 16);
        dev.link.update(p.now);
        std::vector<uint32_t> a;
        std::vector<ghost::SettingsChange> c;
        dev.link.take(2, a, c);
        got.insert(got.end(), c.begin(), c.end());
    }
    ghost::Settings first;
    CHECK(dev.link.first_settings(2, first));
    CHECK(first == settings(53));
    bool changed = false;
    for (const ghost::SettingsChange& c : got) changed |= c.frame == 100 && c.settings == settings(80);
    CHECK(changed);
}

TEST(vs_link, giving_up_and_losing_take_only_that_player_out) {
    Party p(lossy(), 21, {2, 1, 1});
    p.scripts[1].lose = 200;                  // surrenders
    p.scripts[2].lose = 300;
    p.scripts[2].how = Race::Loss::NoRings;
    p.scripts[0].goal = 900;
    p.scripts[3].goal = 800;
    p.start();
    p.until([&] { return p.link(1).progress(1).loss != Race::Loss::None && p.link(0).progress(2).loss != Race::Loss::None; });
    p.steps(400 - 300);
    CHECK(!p.link(0).race().decided());   // two are still in it
    CHECK(p.until([&] { return p.ended(); }));
    p.same_result();
    const Race& r = p.link(2).race();
    CHECK_EQ(r.winner(), 3);
    CHECK_EQ(r.place(0), 2);
    CHECK_EQ(r.place(2), 3);   // the last one out is ranked first of them
    CHECK_EQ(r.place(1), 4);
}

TEST(vs_link, the_last_one_in_the_race_wins) {
    Party p(lossy(), 22, {2, 1});
    p.scripts[0].lose = 200;
    p.scripts[2].lose = 300;
    p.start();
    CHECK(p.until([&] { return p.ended(); }, 1500));
    p.same_result();
    CHECK(p.link(1).race().end() == Race::End::LastIn);
    CHECK_EQ(p.link(1).race().winner(), 1);
}

TEST(vs_link, a_pause_by_anyone_stops_everyone) {
    for (int who = 0; who < 4; ++who) {
        Party p(lossy(), 31 + uint32_t(who), {2, 1, 1});
        p.scripts[size_t(who)].pause_from = 150;
        p.scripts[size_t(who)].pause_ms = 3000;
        for (Script& s : p.scripts) s.goal = 600;
        p.scripts[2].goal = 500;
        p.start();
        CHECK(p.until([&] {
            for (auto& d : p.d)
                if (!d->link.frozen() || d->link.paused_by() != who) return false;
            return true;
        }));
        p.steps(60);   // what was on the way is there
        std::vector<uint32_t> frames;
        for (int k = 0; k < 4; ++k) frames.push_back(p.link(0).progress(k).frames);
        p.steps(60);
        for (int k = 0; k < 4; ++k) CHECK_EQ(p.link(0).progress(k).frames, frames[size_t(k)]);
        CHECK(p.until([&] { return p.ended(); }));
        p.same_result();
        p.check_pads(true);
        CHECK_EQ(p.link(0).race().winner(), 2);
    }
}

TEST(vs_link, with_pausing_off_nobody_stops_the_race) {
    vs_race::Rules rules;
    rules.pause = false;
    Party p(lossy(), 41, {1, 1, 1}, 3, rules);
    p.scripts[1].pause_from = 100;
    p.scripts[1].pause_ms = 100000;
    p.scripts[0].goal = p.scripts[2].goal = p.scripts[1].goal = 400;
    p.start();
    for (int i = 0; i < 500; ++i) {
        p.step();
        CHECK(!p.link(0).frozen() && !p.link(1).frozen() && !p.link(2).frozen());
    }
}

// ---- leaving, at each stage ---------------------------------------------------------

TEST(vs_link, a_device_that_goes_takes_only_its_own_players_out) {
    for (const bool cut : {false, true})          // leaves, or its cable is pulled
        for (int at = 0; at < 4; ++at) {          // in the lobby, as the race starts, in it, while it holds the pause
            Party p(lossy(), 50 + uint32_t(at) + (cut ? 10 : 0), {1, 2, 1});
            p.scripts[0].goal = 900;
            p.scripts[3].goal = 1000;
            p.scripts[1].goal = p.scripts[2].goal = 850;
            if (at == 3) p.scripts[2].pause_from = 200, p.scripts[2].pause_ms = 100000000;
            auto go = [&] {
                if (cut) p.net.cut(1);
                else p.link(1).leave(p.now);
                p.d[1]->on = false;
            };
            p.until([&] { return p.link(2).players_here() == 4 && p.link(1).players_here() == 4; });
            if (at == 0) {
                go();
                CHECK(p.until([&] { return p.link(0).players_here() == 2 && p.link(2).players_here() == 2; }, 600));
                p.brings[1] = 0;
                p.ready(0);
                p.ready(2);
                CHECK(p.until([&] { return p.all(Phase::Racing); }));
                CHECK_EQ(p.link(2).racers().size(), size_t(2));
                continue;
            }
            for (int i = 0; i < 3; ++i) p.ready(i);
            CHECK(p.until([&] { return p.link(0).phase() == Phase::Racing; }, 400));
            if (at == 1) go();
            else if (at == 2) p.steps(200), go();
            else {
                CHECK(p.until([&] { return p.link(2).frozen() && p.link(0).frozen(); }));
                go();
            }
            // Heard of at once when it said so, after the silence otherwise.
            CHECK(p.until([&] { return p.link(2).phase() == Phase::Racing && p.link(2).progress(1).left && p.link(2).progress(2).left; }, 800));
            CHECK(!p.link(0).frozen() && !p.link(2).frozen());
            CHECK(!p.link(0).race().decided());
            CHECK(p.until([&] { return p.ended(); }));
            p.same_result();
            const Race& r = p.link(2).race();
            CHECK_EQ(r.winner(), 0);
            CHECK_EQ(r.place(3), 2);
            CHECK_EQ(r.place(1), r.place(2));   // gone together
            // And the next race, without it.
            p.ready(0);
            p.ready(2);
            CHECK(p.until([&] { return p.link(0).phase() == Phase::Racing && p.link(2).phase() == Phase::Racing; }, 400));
            CHECK_EQ(p.link(2).racers().size(), size_t(2));
            CHECK_EQ(p.link(2).race_number(), 2);
        }
}

TEST(vs_link, without_the_host_the_race_is_over_for_everyone) {
    for (const bool cut : {false, true}) {
        Party p(lossy(), cut ? 71 : 70, {1, 1, 1});
        p.scripts[1].goal = 150;
        p.start();
        p.steps(300);
        if (cut) p.net.cut(0);
        else p.link(0).leave(p.now);
        p.d[0]->on = false;
        CHECK(p.until([&] { return p.link(1).phase() == Phase::Ended && p.link(2).phase() == Phase::Ended; }, 600));
        for (int i = 1; i < 3; ++i) {
            CHECK(p.link(i).end() == (cut ? VsLink::End::Lost : VsLink::End::HostLeft));
            CHECK(!p.link(i).end_reason().empty());
            CHECK(p.link(i).over());
            CHECK(p.link(i).called_off());
            CHECK_EQ(p.link(i).race().place(1), 1);   // as far as it went
        }
    }
    // Between races too.
    Party p(lossy(), 72, {1, 1, 1});
    p.until([&] { return p.link(2).players_here() == 3; });
    p.link(0).leave(p.now);
    p.steps(60);
    CHECK(p.link(1).phase() == Phase::Ended && p.link(2).phase() == Phase::Ended);
    CHECK(!p.link(1).called_off());
}

TEST(vs_link, with_two_players_the_one_who_is_left_goes_on_to_the_goal) {
    // As 0.19.0 had it, whichever side goes.
    for (int gone = 0; gone < 2; ++gone) {
        LoopbackNetwork::Conditions c;
        c.latency_ms = 20;
        Party p(c, 80, {1, 1});
        p.scripts[0].goal = p.scripts[1].goal = 800;
        p.start();
        p.steps(200);
        p.link(gone).leave(p.now);
        p.d[size_t(gone)]->on = false;
        const int here = 1 - gone;
        p.steps(20);
        CHECK(p.link(here).race().decided());
        CHECK(p.link(here).race().end() == Race::End::OtherLeft);
        CHECK_EQ(p.link(here).race().winner(), here);
        CHECK(!p.link(here).over());
        CHECK(p.until([&] { return p.link(here).over(); }, 1500));
        CHECK(p.link(here).race().player(here).timed);
        CHECK(p.link(here).phase() == (here == 0 ? Phase::Lobby : Phase::Ended));   // the host can be joined again
    }
}

// ---- race after race -----------------------------------------------------------------

TEST(vs_link, another_race_on_the_same_connections) {
    Party p(lossy(), 11, {2, 1, 1});
    for (int k = 0; k < 4; ++k) p.scripts[size_t(k)].goal = 300 + 20 * uint32_t(k);
    p.start();
    CHECK(p.until([&] { return p.ended(); }, 2500));
    CHECK(p.all(Phase::Lobby));
    const std::string first = p.same_result();

    // Nothing starts before everyone is ready, the host included.
    p.ready(1);
    p.ready(0);
    p.steps(60);
    CHECK(p.all(Phase::Lobby));
    CHECK_STR(p.same_result(), first);   // still to be read
    // The host changes the race: everyone has to say so again.
    const stage_select::Request other = stage(1, 3, 4);
    vs_race::Rules rules;
    rules.bosses = false;
    p.link(0).offer(other, rules);
    p.steps(60);
    for (int i = 0; i < 3; ++i) {
        CHECK(!p.link(i).is_ready());
        for (const net::VsDevice& d : p.link(i).devices()) CHECK(!d.ready);
        CHECK_EQ(p.link(i).stage().place, 1);
        CHECK(p.link(i).rules() == rules);
    }
    stage_select::Request bad = other;
    bad.place = 99;
    p.link(0).offer(bad, rules);
    CHECK_EQ(p.link(0).stage().place, 1);
    p.link(1).offer(stage(3, 1, 0), {});     // not the host's to offer
    p.steps(30);
    CHECK_EQ(p.link(1).stage().place, 1);
    // Other teams; the number of players stays.
    p.link(1).ready(true, {{net::VsTeam{0, 3}, "NEW"}});
    p.link(2).ready(true, Party::entries(2, 2));
    p.steps(30);
    CHECK(!p.link(2).is_ready());
    p.ready(0);
    p.ready(2);
    CHECK(p.until([&] { return p.all(Phase::Racing); }, 400));
    for (int i = 0; i < 3; ++i) {
        CHECK_EQ(p.link(i).race_number(), 2);
        CHECK_STR(p.link(i).racers()[2].entry.name, std::string("NEW"));
        CHECK(p.link(i).racers()[2].entry.team == (net::VsTeam{0, 3}));
        CHECK(!p.link(i).race().decided());
    }
    CHECK(p.until([&] { return p.ended(); }, 2500));
    p.check_pads(true);   // the second race's, not the first's
    p.same_result();
}

TEST(vs_link, a_device_that_comes_during_a_race_is_in_the_next) {
    Party p(lossy(), 13, {1, 1});
    p.scripts[0].goal = 500;
    p.scripts[1].goal = 520;
    p.start();
    p.steps(100);
    p.brings.push_back(2);
    p.add(2, 2);
    CHECK(p.until([&] { return p.link(2).waiting_for_race(); }, 300));
    CHECK_EQ(p.link(2).players_here(), 4);
    p.ready(2);
    p.steps(60);
    CHECK_EQ(p.link(1).racers().size(), size_t(2));   // not in this one
    CHECK(p.until([&] { return p.link(0).over() && p.link(1).over(); }));
    p.steps(60);
    CHECK(!p.link(2).waiting_for_race());
    p.ready(0);
    p.ready(1);
    p.ready(2);
    CHECK(p.until([&] { return p.all(Phase::Racing); }, 400));
    CHECK_EQ(p.link(1).racers().size(), size_t(4));
}

TEST(vs_link, waiting_in_the_lobby_is_not_silence) {
    LoopbackNetwork::Conditions c;
    c.latency_ms = 20;
    Party p(c, 5, {1, 1, 1});
    p.steps(1500);
    CHECK(p.all(Phase::Lobby));
    CHECK_EQ(p.link(0).players_here(), 3);
}

TEST(vs_link, who_does_not_fit_is_told_so) {
    Party p(lossy(), 14, {2, 1}, 4);
    p.until([&] { return p.link(1).players_here() == 3; });
    p.brings.push_back(2);
    p.add(2, 2);
    CHECK(p.until([&] { return p.link(2).phase() == Phase::Ended; }, 400));
    CHECK(p.link(2).end() == VsLink::End::Rejected);
    CHECK_STR(p.link(2).end_reason(), std::string("the race has room for 1 more, and you bring 2 players"));
    p.brings.push_back(1);
    p.add(3, 1);
    CHECK(p.until([&] { return p.link(1).players_here() == 4; }, 400));
    p.brings.push_back(1);
    p.add(4, 1);
    CHECK(p.until([&] { return p.link(4).phase() == Phase::Ended; }, 400));
    CHECK_STR(p.link(4).end_reason(), std::string("the race is full (4 players)"));
    CHECK_EQ(p.link(0).players_here(), 4);
    // A race for two is for two.
    Party q(lossy(), 15, {1, 1, 1}, 2);
    CHECK(q.until([&] { return q.link(1).phase() == Phase::Ended || q.link(2).phase() == Phase::Ended; }, 400));
    q.steps(100);
    CHECK_EQ(q.link(0).players_here(), 2);
}

TEST(vs_link, another_rom_is_turned_away) {
    LoopbackNetwork::Conditions c;
    Party p(c, 9, {1});
    VsLink guest;
    guest.join(p.net.make(1), LoopbackNetwork::endpoint(0), identity("another rom"), Party::entries(1, 1), {}, p.now);
    for (int i = 0; i < 100; ++i) p.step(), guest.update(p.now);
    CHECK(guest.phase() == Phase::Ended);
    CHECK(guest.end() == VsLink::End::Rejected);
    CHECK(!guest.end_reason().empty());
    CHECK(p.link(0).phase() == Phase::Lobby);  // still there for the right player
    CHECK_EQ(p.link(0).players_here(), 1);
}

TEST(vs_link, a_host_that_never_answers) {
    LoopbackNetwork::Conditions c;
    LoopbackNetwork net(c, 1);
    VsLink guest;
    guest.join(net.make(1), LoopbackNetwork::endpoint(0), identity(), Party::entries(1, 1), {}, 1);
    for (uint32_t now = 1; now < 20000; now += 16) {
        net.set_now(double(now));
        guest.update(now);
    }
    CHECK(guest.phase() == Phase::Ended);
    CHECK(guest.end() == VsLink::End::Lost);
}

// ---- versions --------------------------------------------------------------------------

TEST(vs_link, versions_say_which_they_are) {
    for (const int version : {1, 2}) {
        net::Identity older = identity();
        older.protocol = uint16_t(version);
        older.game_version = version == 1 ? "0.18.3" : "0.19.0";
        const std::string why = net::vs_mismatch(identity(), older);
        CHECK(why.find("different versions") != std::string::npos);
        CHECK(why.find(older.game_version) != std::string::npos);
        CHECK(why.find("race protocol " + std::to_string(version)) != std::string::npos);
        // An older one at this host: its HELLO (the protocol is the first
        // thing after the header; what follows the first strings may be
        // anything) is answered with those words, in a REJECT it can read,
        // and the host waits on.
        LoopbackNetwork::Conditions c;
        Party p(c, 1, {1});
        net::VsMessage hello;
        hello.type = VsMsg::Hello;
        hello.identity = older;
        std::vector<uint8_t> b = net::encode(hello);
        b.resize(b.size() - 5);
        const size_t at = 4 + 1 + 4;   // magic, type, session
        CHECK_EQ(int(b[at]) + int(b[at + 1]) * 256, int(net::kVsProtocolVersion));
        b[at] = uint8_t(version);
        Stranger s(p.net, 1);
        s.t->send(LoopbackNetwork::endpoint(0), b.data(), b.size());
        std::string answer;
        for (int i = 0; i < 60; ++i) {
            p.step();
            const std::vector<net::VsMessage> got = s.read();
            if (const net::VsMessage* r = s.find(got, VsMsg::Reject)) answer = r->reason;
        }
        CHECK_STR(answer, why);
        CHECK(p.link(0).phase() == Phase::Lobby);
        CHECK_EQ(p.link(0).players_here(), 1);
        // This one at an older host: told by its WELCOME's version, or by the
        // REJECT its host sends.
        for (const bool welcome : {true, false}) {
            LoopbackNetwork net(c, 1);
            VsLink guest;
            guest.join(net.make(1), LoopbackNetwork::endpoint(0), identity(), Party::entries(1, 1), {}, 1);
            std::unique_ptr<net::Transport> host = net.make(0);
            net::VsMessage m;
            m.type = welcome ? VsMsg::Welcome : VsMsg::Reject;
            m.identity = identity();
            m.reason = why;
            std::vector<uint8_t> w = net::encode(m);
            if (welcome) w[at] = uint8_t(version);
            host->send(LoopbackNetwork::endpoint(1), w.data(), w.size());
            guest.update(2);
            CHECK(guest.phase() == Phase::Ended);
            CHECK(guest.end() == VsLink::End::Rejected);
            CHECK(guest.end_reason().find("race protocol " + std::to_string(version)) != std::string::npos);
        }
    }
}

TEST(vs_link, the_hello_is_laid_out_as_version_1_reads_it) {
    // Version 1 drops a HELLO that is not exactly: magic, type, session,
    // protocol, four strings, a team and a stage.
    net::VsMessage h;
    h.type = VsMsg::Hello;
    h.identity = identity();
    h.identity.must_match = "x=1";
    h.count = 2;
    const std::vector<uint8_t> b = net::encode(h);
    size_t at = 4 + 1 + 4 + 2;
    for (int i = 0; i < 4; ++i) {
        CHECK(at + 2 <= b.size());
        at += 2 + size_t(b[at] | b[at + 1] << 8);
    }
    CHECK_EQ(at + 4 + 6, b.size());
}

// ---- hostile and broken devices ----------------------------------------------------------

TEST(vs_link, a_device_speaks_only_for_its_own_players) {
    LoopbackNetwork::Conditions c;
    c.latency_ms = 10;
    Party p(c, 91, {1, 1});
    Stranger s(p.net, 2);
    s.hello();
    p.steps(3);
    s.read();
    CHECK(s.session != 0);
    s.lobby(1, true);
    p.steps(10);
    CHECK_EQ(p.link(0).players_here(), 3);
    p.ready(0);
    p.ready(1);
    s.lobby(1, true);
    CHECK(p.until([&] { return p.link(1).phase() == Phase::Racing; }, 200));
    // It says that player 1 gave up, player 0 has gone and holds the pause,
    // that it has their pads, and sends pads for them.
    for (int i = 0; i < 100; ++i) {
        net::VsMessage m;
        m.type = VsMsg::Run;
        m.race = 1;
        m.acks = {{0, 1000000}, {1, 1000000}, {2, 5}, {200, 7}};
        for (int who : {0, 1, 2, 3}) {
            net::VsSection x;
            x.player = uint8_t(who == 3 ? 250 : who);
            x.progress.started = true;
            x.progress.frames = 5000;
            if (who != 2) {
                x.progress.loss = Race::Loss::Surrender;
                x.progress.pausing = x.progress.left = true;
            }
            x.state_size = 9999;
            x.pads.assign(50, 0xFFFF);
            m.sections.push_back(x);
        }
        s.send(m);
        net::VsMessage chunk;
        chunk.type = VsMsg::StateChunk;
        chunk.race = 1;
        chunk.player = 1;
        chunk.data.assign(1024, 0xEE);
        s.send(chunk);
        p.step();
        s.read();
    }
    CHECK(!p.link(0).frozen() && !p.link(1).frozen());
    for (int i = 0; i < 2; ++i)
        for (int k = 0; k < 2; ++k) {
            CHECK(p.link(i).progress(k).loss == Race::Loss::None);
            CHECK(!p.link(i).progress(k).left);
        }
    for (int i = 0; i < 2; ++i) {
        const std::vector<uint32_t>& h = p.d[size_t(i)]->games[size_t(1 - i)].heard;
        bool same = h.size() > 50;   // the race goes on
        for (size_t f = 0; f < h.size(); ++f) same &= h[f] == pad_of(1, 1 - i, uint32_t(f));
        CHECK(same);
    }
    CHECK(p.link(1).start_ready(0) && p.link(1).start(0) == fake_state(20000, 1));
    CHECK(p.link(0).start_ready(1) && p.link(0).start(1) == fake_state(23001, 2));
}

TEST(vs_link, a_flood_and_garbage_do_not_stop_the_others) {
    LoopbackNetwork::Conditions c;
    c.latency_ms = 10;
    Party p(c, 92, {1, 1, 1});
    for (int k = 0; k < 3; ++k) p.scripts[size_t(k)].goal = 400 + uint32_t(k) * 10;
    p.start();
    Stranger in(p.net, 3), out(p.net, 4);
    in.hello();
    p.steps(3);
    in.read();
    in.lobby(1, false);
    p.steps(5);
    CHECK_EQ(p.link(0).devices().size(), size_t(4));
    uint32_t seed = 7;
    const uint64_t before = p.net.sent();
    int steps = 0;
    while (!p.ended() && steps < 2000) {
        ++steps;
        for (Stranger* s : {&in, &out})
            for (int k = 0; k < 100; ++k) {
                std::vector<uint8_t> b(size_t(1 + (seed >> 8) % 200));
                for (uint8_t& x : b) x = uint8_t((seed = seed * 1664525u + 1013904223u) >> 24);
                if (k % 3 && b.size() > 9) {
                    const char* magic = "CXVS";
                    for (int i = 0; i < 4; ++i) b[size_t(i)] = uint8_t(magic[i]);
                    b[4] = uint8_t(1 + b[4] % 10);
                    for (int i = 0; i < 4; ++i) b[size_t(5 + i)] = uint8_t(s->session >> (8 * i));
                }
                s->t->send(LoopbackNetwork::endpoint(0), b.data(), b.size());
            }
        out.hello();
        in.lobby(1, true);
        p.step();
        in.read();
        out.read();
    }
    CHECK(p.ended());
    p.same_result();
    p.check_pads(true);
    // What the host answers is bounded, whatever it is sent: a few messages a
    // step for the race, and at most one for each HELLO looked at.
    const uint64_t ours = p.net.sent() - before - uint64_t(steps) * 202;
    CHECK(ours < uint64_t(steps) * 40);
}

TEST(vs_link, a_hello_alone_gets_one_answer_and_no_place) {
    // Nothing is kept or sent on for an address that only says HELLO (it may
    // be somebody else's): no place is taken, and the answers are no larger.
    LoopbackNetwork::Conditions c;
    Party p(c, 93, {1});
    std::vector<std::unique_ptr<Stranger>> s;
    for (int i = 1; i < 12; ++i) {
        s.push_back(std::make_unique<Stranger>(p.net, i));
        s.back()->hello(4 - i % 4 > 3 ? 3 : 1);
    }
    const uint64_t sent = p.net.sent();
    p.steps(300);
    CHECK_EQ(p.link(0).players_here(), 1);
    CHECK(p.net.sent() - sent <= 11);
    // A LOBBY with a made-up session number is nobody's.
    s[0]->session = 0x1234;
    s[0]->lobby(1, true);
    s[1]->read();
    s[2]->session = s[1]->session;   // nor is another's
    s[2]->lobby(1, true);
    p.steps(10);
    CHECK_EQ(p.link(0).players_here(), 1);
}

TEST(vs_link, a_start_larger_than_any_save_state_is_not_taken) {
    LoopbackNetwork::Conditions c;
    Party p(c, 3, {1, 1, 1});
    p.scripts[1].state = net::kVsMaxStateSize + 1;
    p.start();
    p.steps(200);
    CHECK(p.link(2).start_ready(0));
    for (int i : {0, 2}) {
        CHECK(!p.link(i).start_ready(1));
        CHECK(p.link(i).start(1).empty());
    }
}

TEST(vs_link, a_damaged_start_is_not_asked_for_again_for_ever) {
    LoopbackNetwork::Conditions c;
    Party p(c, 4, {1, 1});
    Stranger s(p.net, 2);
    s.hello();
    p.steps(3);
    s.read();
    s.lobby(1, false);
    p.steps(5);
    p.ready(0);
    p.ready(1);
    s.lobby(1, true);
    p.until([&] { return p.link(1).phase() == Phase::Racing; }, 200);
    int asked = 0;
    for (int i = 0; i < 400; ++i) {
        net::VsMessage m;
        m.type = VsMsg::Run;
        m.race = 1;
        net::VsSection x;
        x.player = 2;
        x.progress.started = true;
        x.progress.frames = uint32_t(i);
        x.state_size = 1000;
        x.state_crc = 1234;   // never right
        x.pads.assign(1, 0);
        x.first = uint32_t(i);
        m.sections.push_back(x);
        s.send(m);
        p.step();
        for (const net::VsMessage& q : s.read())
            if (q.type == VsMsg::StateRequest) {
                ++asked;
                net::VsMessage chunk;
                chunk.type = VsMsg::StateChunk;
                chunk.race = 1;
                chunk.player = 2;
                chunk.data.assign(1000, uint8_t(i));
                s.send(chunk);
            }
    }
    CHECK(asked >= 3 && asked < 12);
    CHECK(!p.link(0).start_ready(2) && !p.link(1).start_ready(2));
    CHECK(p.link(1).start_ready(0));
}

TEST(vs_link, a_device_that_stands_still_is_taken_out) {
    Party p(lossy(), 17, {1, 1, 1});
    p.scripts[0].goal = 2300;
    p.scripts[1].goal = 2400;
    p.scripts[2].stand_still_at = 300;   // connected, and never any further
    p.start();
    CHECK(p.until([&] { return p.link(2).phase() == Phase::Ended; }, 2500));
    CHECK(p.link(2).end() == VsLink::End::HostLeft);
    CHECK_STR(p.link(2).end_reason(), std::string("your game stood still for too long"));
    p.d[2]->on = false;
    CHECK(p.until([&] { return p.ended(); }, 3000));
    p.same_result();
    CHECK_EQ(p.link(1).race().place(2), 3);
}

TEST(vs_link, a_goal_in_the_past_is_not_believed) {
    LoopbackNetwork::Conditions c;
    Party p(c, 18, {1, 1});
    Stranger s(p.net, 2);
    s.hello();
    p.steps(3);
    s.read();
    s.lobby(1, false);
    p.steps(5);
    p.scripts[0].goal = 300;
    p.ready(0);
    p.ready(1);
    s.lobby(1, true);
    p.until([&] { return p.link(1).phase() == Phase::Racing; }, 200);
    for (uint32_t i = 1; i < 500; ++i) {
        net::VsMessage m;
        m.type = VsMsg::Run;
        m.race = 1;
        net::VsSection x;
        x.player = 2;
        x.progress.started = true;
        x.progress.frames = i;
        if (i > 310) x.progress.goal = true, x.progress.goal_frame = 10;
        m.sections.push_back(x);
        s.send(m);
        p.step();
        s.read();
    }
    CHECK_EQ(p.link(0).race().winner(), 0);
    CHECK(p.link(0).progress(2).goal_frame >= 300);
}

TEST(vs_link, the_host_takes_a_device_out) {
    Party p(lossy(), 19, {1, 1, 1});
    p.until([&] { return p.link(2).players_here() == 3; });
    const uint8_t id = p.link(0).devices()[2].id;
    p.link(1).remove(id);   // not the host
    p.steps(30);
    CHECK_EQ(p.link(0).players_here(), 3);
    p.link(0).remove(id);
    CHECK(p.until([&] { return p.link(2).phase() == Phase::Ended; }, 600));
    p.steps(60);
    CHECK_EQ(p.link(1).players_here(), 2);
    bool said = false;
    for (const std::string& n : p.link(0).take_news()) said |= n == "C1 was taken out";
    CHECK(said);
}
