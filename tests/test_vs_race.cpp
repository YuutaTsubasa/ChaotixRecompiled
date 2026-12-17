// VS RACE (issue #203) without the ROM: the referee (frontend/vs_race.h) --
// start, finish, winner, tie, leaving, a level ended without the goal -- the
// split screen's layout, and the link that carries a player's start and pads
// to the other side (net/vs_link.h), over the in-process network with
// latency, jitter and loss. The ROM tests in CMakeLists.txt (vs_race_*) race
// the real game, locally, over the in-process network and over UDP.
#include "frontend/vs_race.h"
#include "net/loopback.h"
#include "net/vs_link.h"
#include "runtime/system.h"
#include "test_framework.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace chaotix;
using vs_race::Race;

namespace {

std::string end_name(Race::End e) {
    switch (e) {
    case Race::End::Racing: return "racing";
    case Race::End::Goal: return "goal";
    case Race::End::Tie: return "tie";
    case Race::End::OtherLeft: return "other left";
    case Race::End::OtherOut: return "other out";
    case Race::End::NoWinner: return "no winner";
    }
    return "?";
}

} // namespace

TEST(vs_race, a_race_starts_undecided) {
    Race r;
    r.begin();
    CHECK(!r.decided());
    CHECK(!r.over());
    CHECK_EQ(r.winner(), -1);
    CHECK_STR(r.headline(), std::string("RACING"));
    r.ran(0, 500);
    r.ran(1, 480);
    CHECK(!r.decided());
    CHECK_STR(r.time_text(0), std::string("--'--\"--"));
}

TEST(vs_race, the_first_to_the_goal_wins_once_the_other_is_past_that_frame) {
    Race r;
    r.begin();
    r.ran(1, 1990);
    r.goal(0, 2000);  // player 1 at the goal on frame 2000...
    r.ran(0, 2000);
    // ...but player 2's frame 2000 is not known yet: it might be a tie.
    CHECK(!r.decided());
    r.ran(1, 1999);
    CHECK(!r.decided());
    r.ran(1, 2000);   // player 2 ran frame 2000 without the goal
    CHECK(r.decided());
    CHECK_STR(end_name(r.end()), std::string("goal"));
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(r.headline(), std::string("PLAYER 1 WINS"));
    CHECK_STR(r.time_text(0), std::string("GOAL"));   // until the clock settles
    CHECK(!r.over());
    r.time(0, 2086);
    CHECK_STR(r.time_text(0), std::string("0'34\"66"));  // as the game shows it
    // Player 2 gets there later: still player 1's race, and now it is over.
    r.goal(1, 2100);
    r.time(1, 2186);
    CHECK_EQ(r.winner(), 0);
    CHECK(r.over());
}

TEST(vs_race, the_second_player_can_win) {
    Race r;
    r.begin();
    r.goal(1, 1500);
    r.ran(1, 1500);
    r.goal(0, 1501);
    CHECK(r.decided());
    CHECK_EQ(r.winner(), 1);
    const char* names[2] = {"KNUCKLES", "MIGHTY"};
    CHECK_STR(r.headline(names), std::string("MIGHTY WINS"));
}

TEST(vs_race, the_same_frame_is_a_dead_heat) {
    Race r;
    r.begin();
    r.goal(0, 2522);
    r.goal(1, 2522);
    CHECK(r.decided());
    CHECK_STR(end_name(r.end()), std::string("tie"));
    CHECK_EQ(r.winner(), -1);
    CHECK_STR(r.headline(), std::string("A DEAD HEAT"));
    // The level clocks may still differ by a frame or so: the race is the
    // frames since each took its stage, not the clock.
    r.time(0, 2086);
    r.time(1, 2085);
    CHECK_STR(end_name(r.end()), std::string("tie"));
    CHECK(r.over());
}

TEST(vs_race, a_decided_race_stays_decided) {
    Race r;
    r.begin();
    r.goal(0, 100);
    r.ran(1, 100);
    CHECK_EQ(r.winner(), 0);
    r.left(0);       // leaving after winning takes nothing away
    r.goal(1, 50);   // nor does a late report
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(end_name(r.end()), std::string("goal"));
}

TEST(vs_race, a_player_who_leaves_loses) {
    Race r;
    r.begin();
    r.ran(0, 700);
    r.ran(1, 690);
    r.left(1);   // disconnected, or LEAVE THE RACE
    CHECK(r.decided());
    CHECK_STR(end_name(r.end()), std::string("other left"));
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(r.headline(), std::string("PLAYER 1 WINS - PLAYER 2 LEFT"));
    CHECK_STR(r.time_text(1), std::string("LEFT"));
    CHECK(!r.over());  // player 1 may still be on the way
    r.goal(0, 1800);
    r.time(0, 1700);
    CHECK(r.over());
}

TEST(vs_race, at_the_goal_before_the_other_left) {
    Race r;
    r.begin();
    r.goal(1, 900);
    r.ran(0, 800);
    CHECK(!r.decided());
    r.left(0);  // gone before frame 900: they could not have beaten it
    CHECK_STR(end_name(r.end()), std::string("goal"));
    CHECK_EQ(r.winner(), 1);
}

TEST(vs_race, a_level_ended_without_the_goal_loses) {
    Race r;
    r.begin();
    r.out(0);   // the ten-minute limit, say
    CHECK_STR(end_name(r.end()), std::string("other out"));
    CHECK_EQ(r.winner(), 1);
    CHECK_STR(r.headline(), std::string("PLAYER 2 WINS - PLAYER 1 DID NOT FINISH"));
    CHECK_STR(r.time_text(0), std::string("DID NOT FINISH"));
}

TEST(vs_race, both_gone_is_no_winner) {
    Race r;
    r.begin();
    r.out(0);
    // Player 1 is out first: player 2 wins at once (they are still on).
    CHECK_EQ(r.winner(), 1);
    Race s;
    s.begin();
    s.left(0);
    s.left(1);
    // Both at once (reported in one go, as when the link to the only other
    // side is cut after this side left): no winner rather than the second.
    CHECK(s.decided());
    CHECK(s.end() == Race::End::OtherLeft || s.end() == Race::End::NoWinner);
    Race t;
    t.begin();
    t.ran(0, 10);
    t.ran(1, 10);
    t.out(0);
    t.out(1);
    CHECK_EQ(t.winner(), 1);  // the first out lost
}

TEST(vs_race, a_winner_still_on_the_way_is_waited_for_so_their_time_shows) {
    // Issue #203: the other left (or ran out of level, as a bonus ring once
    // made them), so the race was decided with the winner still on the way;
    // it was put away ten seconds later, the winner's time blank.
    Race r;
    r.begin();
    r.ran(0, 900);
    r.left(1);
    CHECK(r.decided());
    CHECK_EQ(r.winner(), 0);
    CHECK(!r.done(0));
    CHECK(r.done(1));
    CHECK(!r.winner_done());   // not yet: on to the goal
    CHECK_STR(r.time_text(0), std::string("--'--\"--"));
    r.goal(0, 2522);
    CHECK(!r.winner_done());   // at the goal, its time settling
    CHECK_STR(r.time_text(0), std::string("GOAL"));
    r.time(0, 2086);
    CHECK(r.winner_done());
    CHECK(r.over());
    CHECK_STR(r.time_text(0), std::string("0'34\"66"));

    // Won at the goal: the winner is done once timed, the loser's game is
    // not waited for (it has ten seconds to show its time).
    Race g;
    g.begin();
    g.goal(1, 2000);
    g.ran(0, 2000);
    CHECK(g.decided());
    CHECK(!g.winner_done());
    g.time(1, 1900);
    CHECK(g.winner_done());
    CHECK(!g.over());
    // No winner: nothing to wait for.
    Race n;
    n.begin();
    n.left(0);
    n.left(1);
    if (n.winner() < 0) CHECK(n.winner_done());
}

namespace {
void wr16(Machine& m, uint32_t off, unsigned v) {
    m.wram[off] = uint8_t(v >> 8);
    m.wram[off + 1] = uint8_t(v);
}
void wr32(Machine& m, uint32_t off, uint32_t v) {
    wr16(m, off, v >> 16);
    wr16(m, off + 2, v & 0xFFFF);
}
} // namespace

TEST(vs_race, a_bonus_ring_is_part_of_the_race) {
    // Issue #203: a bonus ring took the player out of the race, a loss. The
    // bonus stage keeps the level's game mode and zone (but for a moment of
    // WORLD ENTRANCE 3 as it loads); the level engine's routine says where
    // the player is (time_attack::kSceneRoutine).
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request st;
    st.place = 0;
    st.level = 1;
    vs_race::Follower f;
    f.begin(st);
    m.stage_pending = false;
    wr16(m, 0xDFF2, 0);
    wr16(m, 0xDFF4, 1);
    wr32(m, time_attack::kSceneRoutine, 0x884D58);
    uint32_t counter = 500;
    auto frame = [&](unsigned since) {
        ++counter;
        wr32(m, stage_select::kFrameCounter, counter);
        wr16(m, stage_select::kSinceStart, since);
        f.after_frame(m);
    };
    f.after_frame(m);   // the frame the stage was taken on
    CHECK(f.started());
    for (unsigned i = 1; i <= 10; ++i) frame(i);
    CHECK(f.in_play());
    CHECK_EQ(f.frames(), 10u);
    // Into the bonus stage.
    wr32(m, time_attack::kSceneRoutine, time_attack::kBonusRoutine);
    for (unsigned i = 1; i <= 600; ++i) {
        const bool loading = i >= 30 && i < 60;
        wr16(m, 0xDFF2, loading ? stage_select::kLobbyPlace : 0);
        wr16(m, 0xDFF4, loading ? 3 : 1);
        frame(i % 7);
        CHECK(f.away());
        CHECK(!f.in_play());   // not drawn for the other: not the level's picture
        CHECK(!f.out());
    }
    CHECK_EQ(f.frames(), 610u);   // the race went on, frame by frame
    // Back in the level: drawn again, still racing.
    wr32(m, time_attack::kSceneRoutine, 0x884D58);
    frame(1);
    CHECK(!f.away());
    CHECK(f.in_play());
    CHECK(!f.out());
    CHECK_EQ(f.frames(), 611u);
}

TEST(vs_race, begin_starts_again) {
    Race r;
    r.begin();
    r.goal(0, 5);
    r.goal(1, 6);
    CHECK(r.decided());
    r.begin();
    CHECK(!r.decided());
    CHECK(!r.player(0).goal);
}

TEST(vs_race, only_stages_with_a_clock_are_raced) {
    stage_select::Request st;
    st.place = 0;  // BOTANIC BASE
    st.level = 1;
    CHECK(vs_race::raceable(st));
    st.place = 6;  // INTRODUCTION keeps no clock
    st.level = 0;
    CHECK(!vs_race::raceable(st));
    st.place = 0;
    st.level = 9;  // not a level
    CHECK(!vs_race::raceable(st));
}

TEST(vs_race, a_request_is_the_stage_with_the_team_and_no_save) {
    stage_select::Request st;
    st.place = 3;
    st.level = 2;
    st.attime = 4;
    const stage_select::Request r = vs_race::request(st, vs_race::Team{0, 3});
    CHECK_EQ(r.place, 3);
    CHECK_EQ(r.level, 2);
    CHECK_EQ(r.attime, 4);
    CHECK_EQ(r.player, 0);
    CHECK_EQ(r.combi, 3);
    CHECK(!r.two_players);
    CHECK_STR(vs_race::team_name(vs_race::Team{stage_select::kKnuckles, stage_select::kEspio}),
              std::string("KNUCKLES & ESPIO"));
}

// ---- the split screen --------------------------------------------------------

TEST(vs_race, a_wide_window_is_split_one_over_the_other) {
    vs_race::Rect r[2];
    // 16:9 with widescreen's wider pictures: one over the other is the
    // larger, and the wide view ahead is what a race is run by.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1920, 1080, 2.0f, 4, r) == vs_race::Layout::Stacked);
    CHECK_EQ(int(r[0].w), 1920);
    CHECK_EQ(int(r[0].h), 538);
    CHECK_EQ(int(r[1].y), 542);
    CHECK_EQ(int(r[1].h), 538);
    // Each half of a 16:9 window stacked is 32:9-ish: widescreen's margins
    // follow that (capped by the game's own limit).
    CHECK(vs_race::half_aspect(vs_race::Layout::Auto, 1920, 1080, 2.0f, 4) > 3.5f);
    // 4:3 pictures (widescreen off) are clearly larger side by side there.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1920, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::SideBySide);
    // Nearly the same either way: one over the other.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1600, 1080, 2.0f, 4, r) == vs_race::Layout::Stacked);
}

TEST(vs_race, a_tall_window_is_split_side_by_side_only_when_clearly_larger) {
    vs_race::Rect r[2];
    // A portrait phone: side by side would be two slivers; stacked is the
    // larger by far.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1080, 1920, 4.0f / 3.0f, 4, r) == vs_race::Layout::Stacked);
    // A very wide window (32:9): side by side is much larger.
    CHECK(vs_race::split(vs_race::Layout::Auto, 3840, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::SideBySide);
    CHECK_EQ(int(r[0].w), 1918);
    CHECK_EQ(int(r[1].x), 1922);
    // Chosen, it is used whatever the window.
    CHECK(vs_race::split(vs_race::Layout::SideBySide, 1920, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::SideBySide);
    CHECK(vs_race::split(vs_race::Layout::Stacked, 3840, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::Stacked);
}

TEST(vs_race, layout_names_round_trip) {
    for (int i = 0; i < 3; ++i) {
        const vs_race::Layout l = vs_race::Layout(i);
        CHECK(vs_race::parse_layout(vs_race::layout_key(l), vs_race::Layout::Auto) == l);
    }
    CHECK(vs_race::parse_layout("nonsense", vs_race::Layout::SideBySide) == vs_race::Layout::SideBySide);
    CHECK_STR(std::string(vs_race::layout_name(vs_race::Layout::Stacked)), std::string("TOP / BOTTOM"));
}

TEST(vs_race, the_split_screen_picture_joins_both) {
    std::vector<uint32_t> a(size_t(kScreenWidth) * kScreenHeight, 0x111111u);
    std::vector<uint32_t> b(size_t(kScreenWidth) * kScreenHeight, 0x222222u);
    const uint32_t* pics[2] = {a.data(), b.data()};
    const int w[2] = {320, 320}, h[2] = {224, 224};
    std::vector<uint32_t> out;
    int ow = 0, oh = 0;
    vs_race::join(vs_race::Layout::Stacked, pics, w, h, 4, out, ow, oh);
    CHECK_EQ(ow, 320);
    CHECK_EQ(oh, 224 * 2 + 4);
    CHECK_EQ(out[0] & 0xFFFFFFu, 0x111111u);
    CHECK_EQ(out[size_t(oh - 1) * size_t(ow)] & 0xFFFFFFu, 0x222222u);
    vs_race::join(vs_race::Layout::SideBySide, pics, w, h, 4, out, ow, oh);
    CHECK_EQ(ow, 320 * 2 + 4);
    CHECK_EQ(oh, 224);
    CHECK_EQ(out[size_t(ow - 1)] & 0xFFFFFFu, 0x222222u);
}

// ---- the link -----------------------------------------------------------------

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

struct Pair {
    net::LoopbackNetwork net;
    net::VsLink host, guest;
    uint32_t now = 1;
    Pair(const net::LoopbackNetwork::Conditions& c, uint32_t seed, const std::string& guest_rom = "rom") : net(c, seed) {
        stage_select::Request st;
        st.place = 2;
        st.level = 1;
        st.attime = 2;
        host.host(net.make(0), identity(), st, net::VsTeam{2, 7}, net::VsLink::Options{}, now);
        guest.join(net.make(1), net::LoopbackNetwork::endpoint(0), identity(guest_rom), net::VsTeam{0, 3},
                   net::VsLink::Options{}, now);
    }
    void step(uint32_t ms = 16) {
        now += ms;
        net.set_now(double(now));
        host.update(now);
        guest.update(now);
    }
};

} // namespace

TEST(vs_link, messages_round_trip) {
    net::VsMessage m;
    m.type = net::VsMsg::Run;
    m.session = 0x12345678u;
    m.progress.started = true;
    m.progress.frames = 4000;
    m.progress.goal = true;
    m.progress.goal_frame = 3999;
    m.progress.timed = true;
    m.progress.time = 2086;
    m.state_size = 143663;
    m.state_crc = 0xDEADBEEFu;
    m.ack = 77;
    m.first = 1000;
    for (int i = 0; i < 240; ++i) m.pads.push_back(uint16_t(i * 37));
    m.changes.push_back({1000, settings(53)});
    m.changes.push_back({1100, settings(0)});
    m.send_ms = 5;
    m.echo_ms = 6;
    const std::vector<uint8_t> bytes = net::encode(m);
    net::VsMessage d;
    CHECK(net::decode(bytes.data(), bytes.size(), d));
    CHECK(d.type == net::VsMsg::Run);
    CHECK_EQ(d.session, 0x12345678u);
    CHECK(d.progress.started && d.progress.goal && d.progress.timed && !d.progress.out);
    CHECK_EQ(d.progress.frames, 4000u);
    CHECK_EQ(d.progress.goal_frame, 3999u);
    CHECK_EQ(d.progress.time, 2086);
    CHECK_EQ(d.state_size, 143663u);
    CHECK_EQ(d.state_crc, 0xDEADBEEFu);
    CHECK_EQ(d.ack, 77u);
    CHECK_EQ(d.first, 1000u);
    CHECK(d.pads == m.pads);
    CHECK_EQ(d.changes.size(), size_t(2));
    CHECK_EQ(d.changes[0].frame, 1000u);
    CHECK(d.changes[0].settings == settings(53));
    CHECK(d.changes[1].settings == settings(0));
    // A broken one is refused, not half read.
    for (size_t n = 0; n < bytes.size(); n += 7) CHECK(!net::decode(bytes.data(), n, d));
    std::vector<uint8_t> bad = bytes;
    bad[0] ^= 0xFF;  // not "CXVS"
    CHECK(!net::decode(bad.data(), bad.size(), d));

    net::VsMessage w;
    w.type = net::VsMsg::Welcome;
    w.identity = identity("abc");
    w.team = net::VsTeam{0, 3};
    w.stage.place = 4;
    w.stage.level = 2;
    w.stage.attime = 6;
    const std::vector<uint8_t> wb = net::encode(w);
    CHECK(net::decode(wb.data(), wb.size(), d));
    CHECK(d.type == net::VsMsg::Welcome);
    CHECK_STR(d.identity.rom_sha1, std::string("abc"));
    CHECK_EQ(d.team.combi, 3);
    CHECK_EQ(d.stage.place, 4);
    CHECK_EQ(d.stage.attime, 6);
}

TEST(vs_link, a_race_carries_the_start_and_every_pad_in_order) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 60;
    c.jitter_ms = 25;
    c.loss = 0.1;
    Pair p(c, 7);
    for (int i = 0; i < 200 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.host.phase() == net::VsLink::Phase::Racing);
    CHECK(p.guest.phase() == net::VsLink::Phase::Racing);
    // The host's stage, each side's team.
    CHECK_EQ(p.guest.stage().place, 2);
    CHECK_EQ(p.guest.stage().attime, 2);
    CHECK_EQ(p.guest.their_team().player, 2);
    CHECK_EQ(p.host.their_team().player, 0);
    CHECK_EQ(p.host.their_team().combi, 3);

    // Each side's start (about a real one's size), then 600 frames of pads,
    // a settings change in the middle.
    const std::vector<uint8_t> host_start = fake_state(143663, 1), guest_start = fake_state(117480, 2);
    p.host.set_start(host_start);
    p.guest.set_start(guest_start);
    std::vector<uint32_t> got_pads;
    std::vector<ghost::SettingsChange> got_changes;
    for (uint32_t f = 0; f < 600; ++f) {
        p.host.push(uint16_t(f * 7 + 1), settings(f < 300 ? 53 : 80));
        net::VsProgress pr;
        pr.started = true;
        pr.frames = f + 1;
        p.host.set_progress(pr);
        p.step();
        std::vector<uint32_t> pads;
        std::vector<ghost::SettingsChange> ch;
        p.guest.take(pads, ch);
        got_pads.insert(got_pads.end(), pads.begin(), pads.end());
        got_changes.insert(got_changes.end(), ch.begin(), ch.end());
    }
    for (int i = 0; i < 300; ++i) {  // the rest, after the last frame
        p.step();
        std::vector<uint32_t> pads;
        std::vector<ghost::SettingsChange> ch;
        p.guest.take(pads, ch);
        got_pads.insert(got_pads.end(), pads.begin(), pads.end());
        got_changes.insert(got_changes.end(), ch.begin(), ch.end());
    }
    CHECK(p.guest.their_start_ready());
    CHECK(p.guest.their_start() == host_start);
    CHECK(p.host.their_start_ready());
    CHECK(p.host.their_start() == guest_start);
    CHECK_EQ(got_pads.size(), size_t(600));
    bool in_order = true;
    for (size_t f = 0; f < got_pads.size(); ++f) in_order &= got_pads[f] == uint32_t(uint16_t(f * 7 + 1));
    CHECK(in_order);
    ghost::Settings first;
    CHECK(p.guest.their_first_settings(first));
    CHECK(first == settings(53));
    // The change, at the frame it was made.
    bool changed_at_300 = false;
    for (const ghost::SettingsChange& ch : got_changes) changed_at_300 |= ch.frame == 300 && ch.settings == settings(80);
    CHECK(changed_at_300);
    CHECK_EQ(p.guest.their_progress().frames, 600u);
    CHECK(p.net.lost() > 0);  // it got there through the losses
    CHECK(p.host.ping_ms() >= 100 && p.host.ping_ms() < 250);
}

TEST(vs_link, a_start_larger_than_any_save_state_is_not_taken) {
    // A peer cannot make this side set aside more than kVsMaxStateSize.
    net::LoopbackNetwork::Conditions c;
    Pair p(c, 3);
    for (int i = 0; i < 200 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.guest.phase() == net::VsLink::Phase::Racing);
    p.host.set_start(fake_state(net::kVsMaxStateSize + 1, 1));
    for (int i = 0; i < 200; ++i) p.step();
    CHECK(!p.guest.their_start_ready());
    CHECK(p.guest.their_start().empty() || p.guest.their_start().size() <= net::kVsMaxStateSize);
}

TEST(vs_link, a_player_who_leaves_is_heard_at_once) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 20;
    Pair p(c, 3);
    for (int i = 0; i < 100 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.guest.phase() == net::VsLink::Phase::Racing);
    p.guest.leave(p.now);
    CHECK(p.guest.end() == net::VsLink::End::Left);
    for (int i = 0; i < 10; ++i) p.step();
    CHECK(p.host.phase() == net::VsLink::Phase::Ended);
    CHECK(p.host.end() == net::VsLink::End::OtherLeft);
}

TEST(vs_link, silence_ends_the_race) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 20;
    Pair p(c, 5);
    for (int i = 0; i < 100 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.host.phase() == net::VsLink::Phase::Racing);
    // The guest is gone without a word (its cable pulled): only the host
    // runs from here.
    for (int i = 0; i < 400; ++i) {
        p.now += 16;
        p.net.set_now(double(p.now));
        p.host.update(p.now);
    }
    CHECK(p.host.phase() == net::VsLink::Phase::Ended);
    CHECK(p.host.end() == net::VsLink::End::Lost);
}

TEST(vs_link, another_rom_is_turned_away) {
    net::LoopbackNetwork::Conditions c;
    Pair p(c, 9, "another rom");
    for (int i = 0; i < 100 && p.guest.phase() == net::VsLink::Phase::Connecting; ++i) p.step();
    CHECK(p.guest.phase() == net::VsLink::Phase::Ended);
    CHECK(p.guest.end() == net::VsLink::End::Rejected);
    CHECK(!p.guest.end_reason().empty());
    CHECK(p.host.phase() == net::VsLink::Phase::Waiting);  // still there for the right player
}

TEST(vs_link, a_host_that_never_answers) {
    net::LoopbackNetwork::Conditions c;
    net::LoopbackNetwork net(c, 1);
    net::VsLink guest;
    guest.join(net.make(1), net::LoopbackNetwork::endpoint(0), identity(), net::VsTeam{}, net::VsLink::Options{}, 1);
    for (uint32_t now = 1; now < 20000; now += 16) {
        net.set_now(double(now));
        guest.update(now);
    }
    CHECK(guest.phase() == net::VsLink::Phase::Ended);
    CHECK(guest.end() == net::VsLink::End::Lost);
}
