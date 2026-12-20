// See vs_link.h.
#include "net/vs_link.h"

#include "runtime/patches.h"

#include <algorithm>
#include <array>
#include <random>

namespace chaotix::net {

namespace {

const uint8_t kMagic[4] = {'C', 'X', 'V', 'S'};

struct Out {
    std::vector<uint8_t> b;
    void u8(uint8_t v) { b.push_back(v); }
    void u16(uint16_t v) { u8(uint8_t(v)); u8(uint8_t(v >> 8)); }
    void u32(uint32_t v) { u16(uint16_t(v)); u16(uint16_t(v >> 16)); }
    void u64(uint64_t v) { u32(uint32_t(v)); u32(uint32_t(v >> 32)); }
    void str(const std::string& s) {
        const size_t n = std::min<size_t>(s.size(), 0xFFFF);
        u16(uint16_t(n));
        b.insert(b.end(), s.begin(), s.begin() + long(n));
    }
};

struct In {
    const uint8_t* p;
    size_t n;
    bool ok = true;
    bool need(size_t k) {
        if (n < k) ok = false;
        return ok;
    }
    uint8_t u8() {
        if (!need(1)) return 0;
        --n;
        return *p++;
    }
    uint16_t u16() { const uint16_t lo = u8(); return uint16_t(lo | (u8() << 8)); }
    uint32_t u32() { const uint32_t lo = u16(); return lo | (uint32_t(u16()) << 16); }
    uint64_t u64() { const uint64_t lo = u32(); return lo | (uint64_t(u32()) << 32); }
    std::string str() {
        const size_t k = u16();
        if (!need(k)) return {};
        std::string s(reinterpret_cast<const char*>(p), k);
        p += k;
        n -= k;
        return s;
    }
};

void put_identity(Out& o, const Identity& id) {
    o.u16(kVsProtocolVersion);
    o.str(id.game_version);
    o.str(id.rom_sha1);
    o.str(id.data_sha1);
}

void get_identity(In& in, Identity& id) {
    id.protocol = in.u16();
    id.game_version = in.str();
    id.rom_sha1 = in.str();
    id.data_sha1 = in.str();
}

bool valid_team(const VsTeam& t) {
    return t.player < stage_select::kCharacterCount && t.combi < stage_select::kCharacterCount;
}
bool valid_stage(const stage_select::Request& s) {
    return vs_race::raceable(s) && s.attime / 2 < stage_select::kTimeCount && s.attime % 2 == 0;
}

void put_team(Out& o, const VsTeam& t) {
    o.u16(t.player);
    o.u16(t.combi);
}

void get_team(In& in, VsTeam& t) {
    t.player = in.u16();
    t.combi = in.u16();
}

void put_stage(Out& o, const stage_select::Request& s) {
    o.u16(s.place);
    o.u16(s.level);
    o.u16(s.attime);
}

void get_stage(In& in, stage_select::Request& s) {
    s.place = in.u16();
    s.level = in.u16();
    s.attime = in.u16();
}

void take_stage(stage_select::Request& to, const stage_select::Request& from) {
    to.place = from.place;
    to.level = from.level;
    to.attime = from.attime;
}

void put_rules(Out& o, const vs_race::Rules& r) {
    o.u8(uint8_t((r.pause ? 1 : 0) | (r.bosses ? 2 : 0) | (r.ringless_loses ? 4 : 0)));
    o.u8(uint8_t(r.end));
}

void get_rules(In& in, vs_race::Rules& r) {
    const uint8_t f = in.u8(), end = in.u8();
    if (f > 7 || end >= vs_race::kEndRules) {
        in.ok = false;
        return;
    }
    r.pause = f & 1;
    r.bosses = f & 2;
    r.ringless_loses = f & 4;
    r.end = vs_race::EndRule(end);
}

// Words from the other side that are shown: printable, and not too many.
std::string clean_words(const std::string& s, size_t most = 200) {
    std::string out;
    for (char c : s)
        if (c >= ' ' && c <= '~' && out.size() < most) out += c;
    return out;
}

void put_settings(Out& o, const ghost::SettingsChange& c) {
    const ghost::Settings& s = c.settings;
    o.u32(c.frame);
    o.u16(uint16_t(int16_t(s.wide_extra)));
    o.u16(uint16_t(int16_t(s.wide_extra_bottom)));
    o.u8(uint8_t((s.wide_enabled ? 1 : 0) | (s.wide_everywhere ? 2 : 0) | (s.wide_hud_edges ? 4 : 0) |
                 (s.six_button[0] ? 8 : 0) | (s.six_button[1] ? 16 : 0) | (s.bosses_off ? 32 : 0)));
    o.u64(s.music_replaced);
}

void get_settings(In& in, ghost::SettingsChange& c) {
    ghost::Settings& s = c.settings;
    c.frame = in.u32();
    s.wide_extra = int16_t(in.u16());
    s.wide_extra_bottom = int16_t(in.u16());
    const uint8_t f = in.u8();
    s.wide_enabled = f & 1;
    s.wide_everywhere = f & 2;
    s.wide_hud_edges = f & 4;
    s.six_button[0] = f & 8;
    s.six_button[1] = f & 16;
    s.bosses_off = f & 32;
    // They go into a game run here: only what a game can be given.
    if (s.wide_extra < 0 || s.wide_extra > patches::kMaxWideExtra || s.wide_extra_bottom < 0 ||
        s.wide_extra_bottom > patches::kMaxWideExtraBottom)
        in.ok = false;
    s.music_replaced = in.u64();
}

uint32_t crc32(const std::vector<uint8_t>& d) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = ~0u;
    for (uint8_t b : d) crc = table[(crc ^ b) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

uint32_t chunks_of(uint32_t size) { return uint32_t((size + kVsChunkSize - 1) / kVsChunkSize); }

void put_entry(Out& o, const VsEntry& e) {
    put_team(o, e.team);
    o.str(e.name);
}

void get_entry(In& in, VsEntry& e) {
    get_team(in, e.team);
    e.name = vs_race::clean_name(in.str());
    // It goes into games run here: only characters there are.
    if (!valid_team(e.team)) in.ok = false;
}

// As many as a race has places, at least `least`.
size_t get_count(In& in, size_t least) {
    const size_t n = in.u8();
    if (n < least || n > size_t(kVsMaxPlayers)) in.ok = false;
    return in.ok ? n : 0;
}

void put_progress(Out& o, const VsProgress& p) {
    o.u32(p.frames);
    o.u8(uint8_t((p.started ? 1 : 0) | (p.goal ? 2 : 0) | (p.timed ? 4 : 0) | (p.out ? 8 : 0) | (p.pausing ? 16 : 0) |
                 (p.left ? 32 : 0)));
    o.u8(uint8_t(p.loss));
    o.u32(p.loss_frame);
    o.u32(p.out_frame);
    o.u32(p.goal_frame);
    o.u32(uint32_t(p.time));
}

void get_progress(In& in, VsProgress& p) {
    p.frames = in.u32();
    const uint8_t f = in.u8();
    p.started = f & 1;
    p.goal = f & 2;
    p.timed = f & 4;
    p.out = f & 8;
    p.pausing = f & 16;
    p.left = f & 32;
    const uint8_t loss = in.u8();
    p.loss_frame = in.u32();
    p.out_frame = in.u32();
    p.goal_frame = in.u32();
    p.time = int32_t(in.u32());
    if (loss > uint8_t(vs_race::Race::Loss::NoRings) || p.frames > kVsMaxFrames || p.goal_frame > p.frames ||
        p.loss_frame > p.frames || p.out_frame > p.frames ||
        (p.timed && (p.time < 0 || p.time > int32_t(kVsMaxFrames)))) {
        in.ok = false;
        return;
    }
    p.loss = vs_race::Race::Loss(loss);
}

constexpr size_t kSettingsBytes = 4 + 2 + 2 + 1 + 8;
constexpr size_t kSectionBytes = 1 + 22 + 4 + 4 + 4 + 2 + 1;   // without pads and changes

} // namespace

std::vector<uint8_t> encode(const VsMessage& m) {
    Out o;
    for (uint8_t c : kMagic) o.u8(c);
    o.u8(uint8_t(m.type));
    o.u32(m.session);
    switch (m.type) {
    case VsMsg::Hello:
    case VsMsg::Welcome:
        put_identity(o, m.identity);
        // Version 1 has no room for more, and drops a HELLO that is not
        // exactly its own layout without a word: what is new goes behind the
        // last string, after a zero byte, so a host of version 1 can still
        // read which version this is and say so. (2 reads no further than the
        // version.) The team and stage are there for version 1 only.
        o.str(m.identity.must_match + std::string(1, '\0') + char(m.count));
        put_team(o, VsTeam{});
        put_stage(o, stage_select::Request{});
        break;
    case VsMsg::Lobby:
        o.u16(m.race);
        o.u16(m.offer);
        o.u8(m.you);
        o.u8(m.max_players);
        o.u8(m.race_on ? 1 : 0);
        put_stage(o, m.stage);
        put_rules(o, m.rules);
        o.u8(uint8_t(m.devices.size()));
        for (const VsDevice& d : m.devices) {
            o.u8(d.id);
            o.u8(uint8_t((d.ready ? 1 : 0) | (d.racing ? 2 : 0)));
            o.u8(uint8_t(d.players.size()));
            for (const VsEntry& e : d.players) put_entry(o, e);
        }
        o.u32(m.send_ms);
        o.u32(m.echo_ms);
        break;
    case VsMsg::Start:
        o.u16(m.race);
        o.u16(m.offer);
        o.u8(m.you);
        put_stage(o, m.stage);
        put_rules(o, m.rules);
        o.u8(uint8_t(m.racers.size()));
        for (const VsRacer& r : m.racers) {
            o.u8(r.device);
            put_entry(o, r.entry);
        }
        o.u32(m.send_ms);
        o.u32(m.echo_ms);
        break;
    case VsMsg::Reject:
    case VsMsg::Bye:
        o.str(m.reason);
        break;
    case VsMsg::Run:
        o.u16(m.race);
        o.u32(m.send_ms);
        o.u32(m.echo_ms);
        o.u8(uint8_t(m.acks.size()));
        for (const VsAck& a : m.acks) {
            o.u8(a.player);
            o.u32(a.pads);
        }
        o.u8(uint8_t(m.sections.size()));
        for (const VsSection& s : m.sections) {
            o.u8(s.player);
            put_progress(o, s.progress);
            o.u32(s.state_size);
            o.u32(s.state_crc);
            o.u32(s.first);
            const size_t np = std::min(s.pads.size(), kVsMaxPads);
            o.u16(uint16_t(np));
            for (size_t i = 0; i < np; ++i) o.u16(s.pads[i]);
            const size_t nc = std::min(s.changes.size(), kVsMaxChanges);
            o.u8(uint8_t(nc));
            for (size_t i = 0; i < nc; ++i) put_settings(o, s.changes[i]);
        }
        break;
    case VsMsg::StateRequest: {
        const size_t n = std::min(m.wanted.size(), kVsMaxWanted);
        o.u16(m.race);
        o.u8(m.player);
        o.u16(uint16_t(n));
        for (size_t i = 0; i < n; ++i) o.u32(m.wanted[i]);
        break;
    }
    case VsMsg::StateChunk: {
        o.u16(m.race);
        o.u8(m.player);
        o.u32(m.index);
        const size_t n = std::min(m.data.size(), kVsChunkSize);
        o.u16(uint16_t(n));
        o.b.insert(o.b.end(), m.data.begin(), m.data.begin() + long(n));
        break;
    }
    case VsMsg::Result:
        o.u16(m.race);
        o.u8(uint8_t(m.end));
        o.u8(uint8_t(m.winner));
        o.u8(uint8_t(m.result.size()));
        for (const vs_race::Race::Player& r : m.result) {
            VsProgress p;
            p.frames = r.frames;
            p.goal = r.goal;
            p.goal_frame = r.goal_frame;
            p.timed = r.timed;
            p.time = r.time;
            p.out = r.out;
            p.out_frame = r.out_frame;
            p.loss = r.loss;
            p.loss_frame = r.loss_frame;
            p.left = r.left;
            put_progress(o, p);
            o.u32(r.left_frame);
        }
        break;
    }
    return std::move(o.b);
}

bool decode(const uint8_t* data, size_t n, VsMessage& out) {
    In in{data, n};
    for (uint8_t c : kMagic)
        if (in.u8() != c) return false;
    const uint8_t type = in.u8();
    if (type < uint8_t(VsMsg::Hello) || type > uint8_t(VsMsg::Result)) return false;
    out = VsMessage{};
    out.type = VsMsg(type);
    out.session = in.u32();
    switch (out.type) {
    case VsMsg::Hello:
    case VsMsg::Welcome: {
        get_identity(in, out.identity);
        // Another version: what follows may be laid out otherwise, and only
        // which version it is matters.
        if (in.ok && out.identity.protocol != kVsProtocolVersion) return true;
        out.identity.must_match = in.str();
        const size_t z = out.identity.must_match.find('\0');
        if (z == std::string::npos || out.identity.must_match.size() != z + 2) return false;
        out.count = uint8_t(out.identity.must_match[z + 1]);
        out.identity.must_match.resize(z);
        VsTeam unused;
        get_team(in, unused);
        get_stage(in, out.stage);
        break;
    }
    case VsMsg::Lobby: {
        out.race = in.u16();
        out.offer = in.u16();
        out.you = in.u8();
        out.max_players = in.u8();
        out.race_on = in.u8() & 1;
        get_stage(in, out.stage);
        get_rules(in, out.rules);
        size_t players = 0;
        out.devices.resize(get_count(in, 1));
        for (VsDevice& d : out.devices) {
            d.id = in.u8();
            const uint8_t f = in.u8();
            d.ready = f & 1;
            d.racing = f & 2;
            d.players.resize(get_count(in, 1));
            for (VsEntry& e : d.players) get_entry(in, e);
            players += d.players.size();
        }
        if (players > size_t(kVsMaxPlayers)) return false;
        out.send_ms = in.u32();
        out.echo_ms = in.u32();
        break;
    }
    case VsMsg::Start:
        out.race = in.u16();
        out.offer = in.u16();
        out.you = in.u8();
        get_stage(in, out.stage);
        get_rules(in, out.rules);
        out.racers.resize(get_count(in, 2));
        for (VsRacer& r : out.racers) {
            r.device = in.u8();
            get_entry(in, r.entry);
        }
        out.send_ms = in.u32();
        out.echo_ms = in.u32();
        break;
    case VsMsg::Reject:
    case VsMsg::Bye:
        out.reason = clean_words(in.str());
        break;
    case VsMsg::Run:
        out.race = in.u16();
        out.send_ms = in.u32();
        out.echo_ms = in.u32();
        out.acks.resize(get_count(in, 0));
        for (VsAck& a : out.acks) {
            a.player = in.u8();
            a.pads = in.u32();
        }
        out.sections.resize(get_count(in, 0));
        for (VsSection& s : out.sections) {
            s.player = in.u8();
            get_progress(in, s.progress);
            s.state_size = in.u32();
            s.state_crc = in.u32();
            s.first = in.u32();
            const size_t np = in.u16();
            if (np > kVsMaxPads || !in.need(np * 2)) return false;
            s.pads.resize(np);
            for (size_t i = 0; i < np; ++i) s.pads[i] = in.u16();
            const size_t nc = in.u8();
            if (nc > kVsMaxChanges || !in.need(nc * kSettingsBytes)) return false;
            s.changes.resize(nc);
            for (size_t i = 0; i < nc; ++i) get_settings(in, s.changes[i]);
        }
        break;
    case VsMsg::StateRequest: {
        out.race = in.u16();
        out.player = in.u8();
        const size_t k = in.u16();
        if (k > kVsMaxWanted || !in.need(k * 4)) return false;
        out.wanted.resize(k);
        for (size_t i = 0; i < k; ++i) out.wanted[i] = in.u32();
        break;
    }
    case VsMsg::StateChunk: {
        out.race = in.u16();
        out.player = in.u8();
        out.index = in.u32();
        const size_t k = in.u16();
        if (k > kVsChunkSize || !in.need(k)) return false;
        out.data.assign(in.p, in.p + k);
        in.p += k;
        in.n -= k;
        break;
    }
    case VsMsg::Result: {
        out.race = in.u16();
        const uint8_t end = in.u8();
        out.winner = int8_t(in.u8());
        out.result.resize(get_count(in, 2));
        if (!in.ok || end >= vs_race::Race::kEnds || out.winner < -1 || out.winner >= int(out.result.size())) return false;
        out.end = vs_race::Race::End(end);
        for (vs_race::Race::Player& r : out.result) {
            VsProgress p;
            get_progress(in, p);
            r.frames = p.frames;
            r.goal = p.goal;
            r.goal_frame = p.goal_frame;
            r.timed = p.timed;
            r.time = p.time;
            r.out = p.out;
            r.out_frame = p.out_frame;
            r.loss = p.loss;
            r.loss_frame = p.loss_frame;
            r.left = p.left;
            r.left_frame = in.u32();
            if (r.left_frame > kVsMaxFrames) return false;
        }
        break;
    }
    }
    return in.ok && in.n == 0;
}

std::string vs_mismatch(const Identity& host, const Identity& client) {
    if (host.protocol == client.protocol) return mismatch(host, client);
    auto side = [](const Identity& id) {
        return "version " + clean_words(id.game_version, 24) + " (race protocol " + std::to_string(id.protocol) + ")";
    };
    return "different versions: the host has " + side(host) + ", the other player " + side(client) +
           "; use the same release";
}

const char* vs_phase_name(VsLink::Phase p) {
    switch (p) {
    case VsLink::Phase::Idle: return "idle";
    case VsLink::Phase::Connecting: return "connecting";
    case VsLink::Phase::Lobby: return "in the lobby";
    case VsLink::Phase::Racing: return "racing";
    case VsLink::Phase::Ended: return "ended";
    }
    return "";
}

// ---- the connections ---------------------------------------------------------

namespace {
std::vector<VsEntry> entries_of(const std::vector<VsEntry>& players) {
    std::vector<VsEntry> e = players;
    if (e.empty()) e.push_back({});
    if (e.size() > size_t(kVsMaxPlayers)) e.resize(size_t(kVsMaxPlayers));
    for (VsEntry& x : e) x.name = vs_race::clean_name(x.name);
    return e;
}

std::string called(const std::vector<VsEntry>& players) {
    std::string s;
    for (const VsEntry& e : players) s += (s.empty() ? "" : " and ") + (e.name.empty() ? std::string("a player") : e.name);
    return s;
}

std::string players_text(size_t n) { return std::to_string(n) + (n == 1 ? " player" : " players"); }
} // namespace

void VsLink::host(std::unique_ptr<Transport> transport, const Identity& mine, const stage_select::Request& stage,
                  const std::vector<VsEntry>& players, int max_players, const Options& o, uint32_t now_ms,
                  const vs_race::Rules& rules) {
    *this = VsLink{};
    transport_ = std::move(transport);
    opts_ = o;
    identity_ = mine;
    identity_.protocol = kVsProtocolVersion;
    host_ = true;
    stage_ = stage;
    rules_ = rules;
    mine_ = entries_of(players);
    max_players_ = std::clamp(max_players, std::max(2, int(mine_.size())), kVsMaxPlayers);
    std::random_device rd;
    for (uint64_t& k : secret_) k = (uint64_t(rd()) << 32) ^ rd();
    phase_ = Phase::Lobby;
    told_ = true;
    phase_since_ = last_update_ = now_ms;
    list_devices();
}

void VsLink::join(std::unique_ptr<Transport> transport, const Endpoint& host_at, const Identity& mine,
                  const std::vector<VsEntry>& players, const Options& o, uint32_t now_ms) {
    *this = VsLink{};
    transport_ = std::move(transport);
    opts_ = o;
    identity_ = mine;
    identity_.protocol = kVsProtocolVersion;
    mine_ = entries_of(players);
    Peer p;
    p.at = host_at;
    p.last_recv = now_ms;
    peers_.push_back(p);
    phase_ = Phase::Connecting;
    phase_since_ = last_update_ = now_ms;
    last_hello_ = now_ms - 1000;
}

std::string VsLink::peer() const {
    return transport_ && !host_ && !peers_.empty() ? transport_->describe(peers_[0].at) : std::string();
}

int VsLink::ping_ms() const {
    double most = 0;
    for (const Peer& p : peers_) most = std::max(most, p.rtt_ms);
    return int(most + 0.5);
}

VsLink::Peer* VsLink::find(const Endpoint& at) {
    for (Peer& p : peers_)
        if (p.at == at) return &p;
    return nullptr;
}

// The session number of the device at an address: SipHash-2-4 of the address
// with this link's secret, so only who receives there can know it and nothing
// has to be kept for a HELLO.
uint32_t VsLink::session_for(const Endpoint& at) const {
    uint64_t v0 = secret_[0] ^ 0x736f6d6570736575ull, v1 = secret_[1] ^ 0x646f72616e646f6dull;
    uint64_t v2 = secret_[0] ^ 0x6c7967656e657261ull, v3 = secret_[1] ^ 0x7465646279746573ull;
    auto rotl = [](uint64_t x, int b) { return x << b | x >> (64 - b); };
    auto mix = [&] {
        v0 += v1; v1 = rotl(v1, 13); v1 ^= v0; v0 = rotl(v0, 32);
        v2 += v3; v3 = rotl(v3, 16); v3 ^= v2;
        v0 += v3; v3 = rotl(v3, 21); v3 ^= v0;
        v2 += v1; v1 = rotl(v1, 17); v1 ^= v2; v2 = rotl(v2, 32);
    };
    uint8_t in[32] = {};
    std::copy(at.bytes.begin(), at.bytes.end(), in);
    in[31] = at.size;
    for (int w = 0; w < 4; ++w) {
        uint64_t k = 0;
        for (int b = 0; b < 8; ++b) k |= uint64_t(in[w * 8 + b]) << (8 * b);
        v3 ^= k;
        mix();
        mix();
        v0 ^= k;
    }
    v2 ^= 0xFF;
    for (int i = 0; i < 4; ++i) mix();
    const uint64_t h = v0 ^ v1 ^ v2 ^ v3;
    return uint32_t(h ^ h >> 32) | 1u;
}

void VsLink::transmit(const Endpoint& to, const VsMessage& m) {
    if (!transport_ || !to.valid()) return;
    const std::vector<uint8_t> b = encode(m);
    transport_->send(to, b.data(), b.size());
}

void VsLink::reject(const Endpoint& to, const std::string& why) {
    VsMessage r;
    r.type = VsMsg::Reject;
    r.reason = why;
    transmit(to, r);
}

void VsLink::bye(const Endpoint& to, uint32_t session, const std::string& why) {
    VsMessage m;
    m.type = VsMsg::Bye;
    m.session = session;
    m.reason = why;
    // Twice: a lost goodbye only costs the other a timeout, but why wait.
    transmit(to, m);
    transmit(to, m);
}

void VsLink::news(const std::string& what) {
    if (!news_.empty() && news_.back() == what) return;
    if (news_.size() >= 16) news_.erase(news_.begin());
    news_.push_back(what);
}

std::vector<std::string> VsLink::take_news() {
    std::vector<std::string> n;
    n.swap(news_);
    return n;
}

void VsLink::finish(End kind, const std::string& reason) {
    if (phase_ == Phase::Ended) return;
    phase_ = Phase::Ended;
    end_ = kind;
    end_reason_ = reason;
}

void VsLink::leave(uint32_t now_ms) {
    (void)now_ms;
    if (phase_ == Phase::Idle || phase_ == Phase::Ended) return;
    for (const Peer& p : peers_) bye(p.at, p.session, host_ ? "the host left" : "left the race");
    over_ = true;
    finish(End::Left, "you left the race");
}

int VsLink::players_here() const {
    size_t n = 0;
    for (const VsDevice& d : devices_) n += d.players.size();
    return int(n);
}

// Why this many more do not fit; empty if they do.
std::string VsLink::no_room(size_t players) const {
    size_t here = mine_.size();
    for (const Peer& p : peers_) here += p.players.size();
    const size_t most = size_t(max_players_);
    if (here + players <= most) return {};
    if (here >= most) return "the race is full (" + players_text(most) + ")";
    return "the race has room for " + std::to_string(most - here) + " more, and you bring " + players_text(players);
}

void VsLink::list_devices() {
    devices_.clear();
    devices_.push_back({0, is_ready(), phase_ == Phase::Racing, mine_});
    for (const Peer& p : peers_) devices_.push_back({p.id, p.ready && p.offer == offer_, p.racing, p.players});
}

void VsLink::admit(const Endpoint& from, const VsMessage& m, uint32_t now) {
    if (m.devices.size() != 1) return;
    const std::vector<VsEntry>& players = m.devices[0].players;
    if (const std::string why = no_room(players.size()); !why.empty()) {
        reject(from, why);
        news("refused " + called(players) + ": " + why);
        return;
    }
    Peer p;
    p.at = from;
    p.session = m.session;
    for (bool taken = true; taken;) {
        p.id = next_id_++;
        taken = p.id == 0;
        for (const Peer& o : peers_) taken |= o.id == p.id;
        for (const VsRacer& r : racers_) taken |= phase_ == Phase::Racing && r.device == p.id;
    }
    p.players = players;
    p.last_recv = now;
    p.last_lobby = now - 1000;
    news(called(players) + " joined" + (phase_ == Phase::Racing ? ", for the next race" : ""));
    peers_.push_back(std::move(p));
}

// A device is out: its players with it, and nobody else.
void VsLink::drop(size_t i, const std::string& what, const std::string& tell) {
    const Peer p = peers_[i];
    if (!tell.empty()) bye(p.at, p.session, tell);
    if (gone_.size() >= 16) gone_.erase(gone_.begin());
    gone_.push_back(p.at);
    peers_.erase(peers_.begin() + long(i));
    if (phase_ == Phase::Racing && p.racing)
        for (size_t q = 0; q < racers_.size(); ++q)
            if (racers_[q].device == p.id) {
                streams_[q].progress.left = true;
                streams_[q].progress.pausing = false;
            }
    news(called(p.players) + " " + what);
}

void VsLink::remove(uint8_t device) {
    if (!host_) return;
    for (size_t i = 0; i < peers_.size(); ++i)
        if (peers_[i].id == device) {
            drop(i, "was taken out", "the host took you out of the race");
            break;
        }
    list_devices();
}

// The host is gone, and the race with it. With two players that is the other
// player leaving: the one here has won and may go on to the goal.
void VsLink::host_gone(End kind, const std::string& reason) {
    const bool racing = phase_ == Phase::Racing;
    finish(kind, reason);
    if (!racing || over_) return;
    for (size_t p = 0; p < streams_.size(); ++p)
        if (!local(int(p))) {
            streams_[p].progress.pausing = false;
            if (racers_[p].device == 0) streams_[p].progress.left = true;
        }
    if (racers_.size() > 2) {
        judge(0);
        pause_.begin();
        called_off_ = over_ = true;
    }
}

// ---- the lobby ---------------------------------------------------------------

void VsLink::offer(const stage_select::Request& stage, const vs_race::Rules& rules) {
    if (!host_ || phase_ != Phase::Lobby || !valid_stage(stage)) return;
    if (stage.place == stage_.place && stage.level == stage_.level && stage.attime == stage_.attime && rules == rules_)
        return;
    take_stage(stage_, stage);
    rules_ = rules;
    ++offer_;
    ready_ = false;  // for what was offered before
    list_devices();
}

void VsLink::ready(bool on, const std::vector<VsEntry>& players) {
    if (phase_ != Phase::Lobby || players.size() != mine_.size()) return;
    for (const VsEntry& e : players)
        if (!valid_team(e.team)) return;
    ready_ = on;
    ready_offer_ = offer_;
    mine_ = entries_of(players);
    for (Peer& p : peers_) p.last_lobby -= 1000;   // said at once
    if (host_) list_devices();
}

bool VsLink::is_ready() const { return ready_ && (host_ || ready_offer_ == offer_); }

void VsLink::begin_race(uint32_t now) {
    std::vector<VsRacer> racers;
    for (const VsEntry& e : mine_) racers.push_back({e, 0});
    for (Peer& p : peers_)
        for (const VsEntry& e : p.players) racers.push_back({e, p.id});
    ++race_no_;
    set_race(racers, now);
    for (Peer& p : peers_) {
        p.racing = true;
        p.ready = false;
        p.owed = Peer::Owed::Start;
        p.last_lobby = now - 1000;
    }
    list_devices();
}

void VsLink::set_race(const std::vector<VsRacer>& racers, uint32_t now) {
    racers_ = racers;
    streams_.assign(racers.size(), Stream{});
    race_.begin(int(racers.size()));
    pause_.begin();
    over_ = called_off_ = false;
    decided_ms_ = 0;
    ready_ = false;
    race_elsewhere_ = false;
    phase_ = Phase::Racing;
    phase_since_ = now;
    for (Peer& p : peers_) {
        p.acks.assign(racers.size(), 0);
        p.last_recv = now;
        p.last_run = now - opts_.send_every_ms;
        p.last_request = now - 1000;
        p.next_wanted = 0;
    }
}

void VsLink::end_race() {
    over_ = true;
    pause_.begin();
    if (phase_ != Phase::Racing) return;   // (the host went: nobody to tell)
    phase_ = Phase::Lobby;
    ready_ = false;
    for (Peer& p : peers_) {
        if (p.racing) p.owed = Peer::Owed::Result;
        p.racing = p.ready = false;
        p.last_lobby -= 1000;
    }
    list_devices();
}

// ---- the race ----------------------------------------------------------------

void VsLink::set_start(int p, const std::vector<uint8_t>& state) {
    if (!local(p) || state.empty()) return;
    Stream& s = streams_[size_t(p)];
    if (s.whole) return;
    s.start = state;
    s.size = uint32_t(state.size());
    s.crc = crc32(state);
    s.got.assign(chunks_of(s.size), 1);
    s.got_count = uint32_t(s.got.size());
    s.whole = true;
}

void VsLink::push(int p, uint16_t pad, const ghost::Settings& settings) {
    if (!local(p)) return;
    Stream& s = streams_[size_t(p)];
    const uint32_t frame = uint32_t(s.pads.size());
    s.pads.push_back(pad);
    if (s.changes.empty() || s.changes.back().settings != settings) s.changes.push_back({frame, settings});
}

void VsLink::set_progress(int p, const VsProgress& g) {
    if (local(p)) streams_[size_t(p)].progress = g;
}

float VsLink::start_progress(int p) const {
    if (!valid(p)) return 0;
    const Stream& s = streams_[size_t(p)];
    if (s.whole) return 1.0f;
    return s.got.empty() ? 0.0f : float(s.got_count) / float(s.got.size());
}

void VsLink::take(int p, std::vector<uint32_t>& pads, std::vector<ghost::SettingsChange>& changes) {
    pads.clear();
    changes.clear();
    if (!valid(p)) return;
    Stream& s = streams_[size_t(p)];
    pads.assign(s.pads.begin() + long(s.taken_pads), s.pads.end());
    s.taken_pads = s.pads.size();
    changes.assign(s.changes.begin() + long(s.taken_changes), s.changes.end());
    s.taken_changes = s.changes.size();
}

bool VsLink::first_settings(int p, ghost::Settings& out) const {
    if (!valid(p)) return false;
    const Stream& s = streams_[size_t(p)];
    if (s.changes.empty() || s.changes.front().frame != 0) return false;
    out = s.changes.front().settings;
    return true;
}

// What is known of every player put before the referee.
void VsLink::judge(uint32_t elapsed) {
    for (size_t i = 0; i < streams_.size(); ++i) {
        const VsProgress& g = streams_[i].progress;
        const int p = int(i);
        if (g.started) {
            if (g.goal) race_.goal(p, g.goal_frame);
            if (g.timed) race_.time(p, g.time);
            if (g.out) race_.out(p, g.out_frame);
            if (g.loss != vs_race::Race::Loss::NoRings || rules_.ringless_loses) race_.lost(p, g.loss, g.loss_frame);
            race_.ran(p, g.frames);
        }
        if (g.left) race_.left(p);
        pause_.hold(p, g.pausing && !g.left, rules_);
    }
    if (!race_.decided()) decided_ms_ = 0;
    else if (!pause_.frozen()) decided_ms_ += elapsed;
    // The others wait for the host's word (RESULT), unless there is no host.
    if ((host_ || phase_ == Phase::Ended) && race_.finished(rules_, opts_.hurry && decided_ms_ > 1000 ? decided_ms_ + 10000 : decided_ms_))
        end_race();
}

// The host: nobody may keep the others waiting for ever.
void VsLink::watch(uint32_t elapsed) {
    if (pause_.frozen()) return;
    uint32_t first = UINT32_MAX;
    for (int p = 0; p < race_.players(); ++p)
        if (race_.player(p).goal) first = std::min(first, race_.player(p).goal_frame);
    for (size_t i = 0; i < streams_.size(); ++i) {
        Stream& s = streams_[i];
        if (racers_[i].device == 0 || s.progress.left) continue;
        if (race_.done(int(i))) {
            s.still_ms = s.behind_ms = 0;
            continue;
        }
        s.still_ms += elapsed;
        if (first != UINT32_MAX && race_.in_it(int(i)) && race_.player(int(i)).frames < first) s.behind_ms += elapsed;
        const bool still = s.still_ms > opts_.stall_ms, behind = s.behind_ms > opts_.behind_ms;
        if (!still && !behind) continue;
        for (size_t k = 0; k < peers_.size(); ++k)
            if (peers_[k].id == racers_[i].device) {
                drop(k, still ? "stood still for too long" : "was too far behind",
                     still ? "your game stood still for too long" : "your game was too far behind");
                list_devices();
                return;   // (another one in the next round)
            }
    }
}

// ---- sending -----------------------------------------------------------------

void VsLink::stamp(const Peer& peer, VsMessage& m, uint32_t now) const {
    m.session = peer.session;
    m.send_ms = now;
    m.echo_ms = peer.send_ms ? peer.send_ms + (now - peer.send_at) : 0;
}

// Notes when the message was sent; false if one sent later is here already.
bool VsLink::heard(Peer& peer, const VsMessage& m, uint32_t now) {
    if (peer.send_ms && int32_t(m.send_ms - peer.send_ms) < 0) return false;
    if (m.echo_ms && now >= m.echo_ms) {
        const double rtt = std::min(double(now - m.echo_ms), 10000.0);
        peer.rtt_ms = peer.rtt_ms == 0 ? rtt : peer.rtt_ms * 0.9 + rtt * 0.1;
    }
    peer.send_ms = m.send_ms;
    peer.send_at = now;
    return true;
}

void VsLink::send_lobby(Peer& peer, uint32_t now) {
    VsMessage m;
    m.type = VsMsg::Lobby;
    m.race = race_no_;
    m.offer = offer_;
    m.you = peer.id;
    m.max_players = uint8_t(max_players_);
    m.race_on = phase_ == Phase::Racing;
    m.stage = stage_;
    m.rules = rules_;
    if (host_) m.devices = devices_;
    else m.devices.push_back({me_, is_ready(), false, mine_});
    stamp(peer, m, now);
    transmit(peer.at, m);
    peer.last_lobby = now;
}

void VsLink::send_start(Peer& peer, uint32_t now) {
    VsMessage m;
    m.type = VsMsg::Start;
    m.race = race_no_;
    m.offer = offer_;
    m.you = peer.id;
    m.stage = stage_;
    m.rules = rules_;
    m.racers = racers_;
    stamp(peer, m, now);
    transmit(peer.at, m);
    peer.last_lobby = now;
}

void VsLink::send_result(Peer& peer, uint32_t now) {
    VsMessage m;
    m.type = VsMsg::Result;
    m.session = peer.session;
    m.race = race_no_;
    m.end = race_.end();
    m.winner = int8_t(race_.winner());
    for (int p = 0; p < race_.players(); ++p) m.result.push_back(race_.player(p));
    transmit(peer.at, m);
    peer.last_lobby = now;
}

bool VsLink::speaks_for(const Peer& peer, int p) const {
    return valid(p) && (host_ ? racers_[size_t(p)].device == peer.id : !local(p));
}

void VsLink::send_run(Peer& peer, uint32_t now) {
    VsMessage m;
    m.type = VsMsg::Run;
    m.race = race_no_;
    std::vector<size_t> about;
    for (size_t p = 0; p < streams_.size(); ++p) {
        if (speaks_for(peer, int(p))) m.acks.push_back({uint8_t(p), uint32_t(streams_[p].pads.size())});
        else about.push_back(p);
    }
    // What fits in a datagram, shared out evenly; a player with little to say
    // leaves the rest to the next.
    size_t room = kMaxDatagram - (4 + 1 + 4 + 2 + 4 + 4 + 1 + 1) - m.acks.size() * 5;
    for (size_t i = 0; i < about.size(); ++i) {
        const Stream& s = streams_[about[i]];
        const size_t mine = room / (about.size() - i) - kSectionBytes;
        VsSection c;
        c.player = uint8_t(about[i]);
        c.progress = s.progress;
        c.state_size = s.size;
        c.state_crc = s.crc;
        c.first = std::min<uint32_t>(peer.acks[about[i]], uint32_t(s.pads.size()));
        const size_t most_changes = std::min(kVsMaxChanges, std::max<size_t>(1, mine / 2 / kSettingsBytes));
        size_t end = std::min(s.pads.size(), size_t(c.first) + kVsMaxPads);
        // The change in force for the first pad, then every later one among
        // them: whatever the receiver missed before, it knows the settings for
        // each pad it takes. More changes than fit: the pads only that far.
        size_t k = size_t(std::upper_bound(s.changes.begin(), s.changes.end(), c.first,
                                           [](uint32_t f, const ghost::SettingsChange& x) { return f < x.frame; }) -
                          s.changes.begin());
        for (k = k ? k - 1 : 0; k < s.changes.size(); ++k) {
            if (s.changes[k].frame > c.first && s.changes[k].frame >= end) break;
            if (c.changes.size() == most_changes) {
                end = s.changes[k].frame;
                break;
            }
            c.changes.push_back(s.changes[k]);
        }
        end = std::min(end, size_t(c.first) + (mine - c.changes.size() * kSettingsBytes) / 2);
        c.pads.assign(s.pads.begin() + long(c.first), s.pads.begin() + long(end));
        while (c.changes.size() > 1 && c.changes.back().frame >= end) c.changes.pop_back();
        room -= kSectionBytes + c.pads.size() * 2 + c.changes.size() * kSettingsBytes;
        m.sections.push_back(std::move(c));
    }
    stamp(peer, m, now);
    transmit(peer.at, m);
    peer.last_run = now;
}

// The start states still missing from this peer, its players in turn.
void VsLink::request_chunks(Peer& peer, uint32_t now) {
    if (now - peer.last_request < 100) return;
    size_t left = kVsMaxWanted;
    const size_t n = streams_.size();
    for (size_t k = 0; k < n && left; ++k) {
        const size_t p = (peer.next_wanted + k) % n;
        const Stream& s = streams_[p];
        if (!speaks_for(peer, int(p)) || s.whole || !s.size || s.damaged > 3) continue;
        VsMessage m;
        m.type = VsMsg::StateRequest;
        m.session = peer.session;
        m.race = race_no_;
        m.player = uint8_t(p);
        for (uint32_t i = 0; i < s.got.size() && left; ++i)
            if (!s.got[i]) {
                m.wanted.push_back(i);
                --left;
            }
        transmit(peer.at, m);
        peer.last_request = now;
    }
    if (n) peer.next_wanted = (peer.next_wanted + 1) % n;
}

// ---- hearing -----------------------------------------------------------------

void VsLink::on_run(Peer& peer, const VsMessage& m, uint32_t now) {
    // What it says of its players, unless one sent later is here already (a
    // pause let go of must not come back).
    const bool late = !heard(peer, m, now);
    for (const VsAck& a : m.acks)
        if (valid(a.player) && !speaks_for(peer, a.player))
            peer.acks[a.player] =
                std::max(peer.acks[a.player], std::min<uint32_t>(a.pads, uint32_t(streams_[a.player].pads.size())));
    for (const VsSection& c : m.sections) {
        if (!speaks_for(peer, c.player)) continue;   // not theirs to speak of
        Stream& s = streams_[c.player];
        if (!late) {
            // What happened stays so, and nothing happens in a frame that was
            // already over without it.
            VsProgress g = c.progress;
            const VsProgress was = s.progress;
            const uint32_t before = was.frames;
            g.frames = std::max(g.frames, before);
            g.started |= was.started;
            g.goal_frame = was.goal ? was.goal_frame : std::max(g.goal_frame, before);
            g.out_frame = was.out ? was.out_frame : std::max(g.out_frame, before);
            g.goal |= was.goal;
            g.out |= was.out;
            if (was.timed) g.timed = true, g.time = was.time;
            if (was.loss != vs_race::Race::Loss::None) g.loss = was.loss, g.loss_frame = was.loss_frame;
            g.left = host_ ? was.left : g.left || was.left;
            if (g.left) g.pausing = false;
            if ((g.frames > before && !g.goal) || (g.started && !was.started) || (g.goal && !was.goal)) s.still_ms = 0;
            s.progress = g;
        }
        if (c.state_size && c.state_size <= kVsMaxStateSize && !s.size) {
            s.size = c.state_size;
            s.crc = c.state_crc;
            s.got.assign(chunks_of(s.size), 0);
            s.start.assign(s.size, 0);
            s.got_count = 0;
        }
        // Their pads: whatever extends what is here, the settings for them first.
        const uint32_t have = uint32_t(s.pads.size());
        const uint64_t end = uint64_t(c.first) + c.pads.size();
        const bool extends = c.first <= have && end > have && end <= kVsMaxFrames;
        if (extends || s.changes.empty())
            for (const ghost::SettingsChange& x : c.changes)
                if ((extends ? x.frame < end : x.frame == 0) && (s.changes.empty() || x.frame > s.changes.back().frame) &&
                    s.changes.size() < kVsMaxChangesKept)
                    s.changes.push_back(x);
        if (extends) s.pads.insert(s.pads.end(), c.pads.begin() + long(have - c.first), c.pads.end());
    }
}

void VsLink::on_request(Peer& peer, const VsMessage& m) {
    // (Its own players' it has.) What is still on the way here is sent on as
    // far as it has come.
    if (!valid(m.player) || speaks_for(peer, m.player)) return;
    int racing = 0;
    for (const Peer& p : peers_) racing += p.racing ? 1 : 0;
    const int most = host_ ? std::min(kVsChunkBudget / std::max(racing, 1), int(kVsMaxWanted)) : int(kVsMaxWanted);
    const Stream& s = streams_[m.player];
    for (uint32_t i : m.wanted) {
        if (peer.chunks >= most) return;
        if (i >= s.got.size() || !s.got[i]) continue;
        VsMessage c;
        c.type = VsMsg::StateChunk;
        c.session = peer.session;
        c.race = race_no_;
        c.player = m.player;
        c.index = i;
        const size_t at = size_t(i) * kVsChunkSize;
        c.data.assign(s.start.begin() + long(at), s.start.begin() + long(at + std::min(kVsChunkSize, s.start.size() - at)));
        transmit(peer.at, c);
        ++peer.chunks;
    }
}

void VsLink::on_chunk(Peer& peer, const VsMessage& m) {
    if (!speaks_for(peer, m.player)) return;
    Stream& s = streams_[m.player];
    if (s.whole || !s.size || m.index >= s.got.size() || s.got[m.index]) return;
    const size_t at = size_t(m.index) * kVsChunkSize;
    if (m.data.size() != std::min(kVsChunkSize, size_t(s.size) - at)) return;
    std::copy(m.data.begin(), m.data.end(), s.start.begin() + long(at));
    s.got[m.index] = 1;
    if (++s.got_count < s.got.size()) return;
    if (crc32(s.start) == s.crc) {
        s.whole = true;
        return;
    }
    // Damaged on the way (it should not be: UDP checks it): again, but not
    // for ever. Without it that player has no ghost here, nothing worse.
    std::fill(s.got.begin(), s.got.end(), uint8_t(0));
    s.got_count = 0;
    ++s.damaged;
}

void VsLink::handle_host(const Endpoint& from, const VsMessage& m, uint32_t now) {
    Peer* peer = find(from);
    if (!peer && ++strangers_ > kVsMaxStrangers) return;
    if (m.type == VsMsg::Hello) {
        std::string why = vs_mismatch(identity_, m.identity);
        if (why.empty() && (m.count < 1 || m.count > kVsMaxPlayers))
            why = "a device brings 1 to " + std::to_string(kVsMaxPlayers) + " players";
        if (why.empty() && !peer) why = no_room(m.count);
        if (!why.empty()) {
            reject(from, why);
            news("refused a player: " + why);
            return;
        }
        gone_.erase(std::remove(gone_.begin(), gone_.end(), from), gone_.end());
        VsMessage w;
        w.type = VsMsg::Welcome;
        w.session = session_for(from);
        w.identity = identity_;
        transmit(from, w);
        return;
    }
    if (!peer) {
        if (m.type != VsMsg::Lobby || m.session != session_for(from)) return;
        if (std::find(gone_.begin(), gone_.end(), from) != gone_.end()) return;
        admit(from, m, now);
        list_devices();
        return;
    }
    if (m.session != peer->session) return;
    switch (m.type) {
    case VsMsg::Lobby:
        peer->last_recv = now;
        if (!heard(*peer, m, now) || m.devices.size() != 1) return;
        if (peer->owed == Peer::Owed::Start || peer->racing) return;   // START is said again (update)
        peer->owed = Peer::Owed::Nothing;
        peer->offer = m.offer;
        peer->ready = m.devices[0].ready && m.race == race_no_;
        // (The number of players is what it was let in with.)
        if (m.devices[0].players.size() == peer->players.size()) peer->players = m.devices[0].players;
        list_devices();
        return;
    case VsMsg::Bye:
        drop(size_t(peer - peers_.data()), "left", {});
        list_devices();
        return;
    case VsMsg::Run:
    case VsMsg::StateRequest:
    case VsMsg::StateChunk:
        peer->last_recv = now;
        if (m.race != race_no_ || phase_ != Phase::Racing || !peer->racing) return;
        if (peer->owed == Peer::Owed::Start) peer->owed = Peer::Owed::Nothing;
        if (m.type == VsMsg::Run) on_run(*peer, m, now);
        else if (m.type == VsMsg::StateRequest) on_request(*peer, m);
        else on_chunk(*peer, m);
        return;
    default: return;
    }
}

void VsLink::handle_device(const VsMessage& m, uint32_t now) {
    Peer& host = peers_[0];
    if (m.type == VsMsg::Reject) {
        if (phase_ == Phase::Connecting || (phase_ == Phase::Lobby && !told_))
            finish(End::Rejected, m.reason.empty() ? "the host refused" : m.reason);
        return;
    }
    if (m.type == VsMsg::Welcome) {
        if (phase_ != Phase::Connecting) return;
        if (const std::string why = vs_mismatch(m.identity, identity_); !why.empty()) {
            finish(End::Rejected, why);
            return;
        }
        host.session = m.session;
        host.last_recv = now;
        host.last_lobby = now - 1000;
        phase_ = Phase::Lobby;
        phase_since_ = now;
        return;
    }
    if (m.session != host.session || phase_ == Phase::Connecting) return;
    host.last_recv = now;
    switch (m.type) {
    case VsMsg::Lobby: {
        if (!heard(host, m, now) || phase_ != Phase::Lobby) return;
        if (!valid_stage(m.stage) || m.max_players < 2 || m.max_players > kVsMaxPlayers) return;
        bool here = false;
        for (const VsDevice& d : m.devices) here |= d.id == m.you && d.id != 0;
        if (!here) return;
        told_ = true;
        me_ = m.you;
        offer_ = m.offer;
        race_no_ = m.race;
        max_players_ = m.max_players;
        race_elsewhere_ = m.race_on;
        take_stage(stage_, m.stage);
        rules_ = m.rules;
        devices_ = m.devices;
        return;
    }
    case VsMsg::Start: {
        if (phase_ != Phase::Lobby || !told_ || int16_t(m.race - race_no_) <= 0) return;
        size_t own = 0;
        for (const VsRacer& r : m.racers) own += r.device == m.you ? 1 : 0;
        if (!valid_stage(m.stage) || own != mine_.size() || own == m.racers.size()) {
            bye(host.at, host.session, "left the race");
            finish(End::Error, "the host asked for a race this game does not have");
            return;
        }
        heard(host, m, now);
        me_ = m.you;
        race_no_ = m.race;
        offer_ = m.offer;
        take_stage(stage_, m.stage);
        rules_ = m.rules;
        set_race(m.racers, now);
        return;
    }
    case VsMsg::Result:
        if (phase_ != Phase::Racing || m.race != race_no_ || m.result.size() != racers_.size()) return;
        race_.take(m.result, m.end, m.winner);
        over_ = true;
        pause_.begin();
        phase_ = Phase::Lobby;
        ready_ = false;
        host.last_lobby = now - 1000;
        return;
    case VsMsg::Bye:
        host_gone(End::HostLeft, m.reason.empty() ? "the host left" : m.reason);
        return;
    case VsMsg::Run:
    case VsMsg::StateRequest:
    case VsMsg::StateChunk:
        if (m.race != race_no_ || phase_ != Phase::Racing) return;
        if (m.type == VsMsg::Run) on_run(host, m, now);
        else if (m.type == VsMsg::StateRequest) on_request(host, m);
        else on_chunk(host, m);
        return;
    default: return;
    }
}

void VsLink::update(uint32_t now) {
    if (!transport_ || phase_ == Phase::Idle) return;
    const uint32_t elapsed = std::min<uint32_t>(now - last_update_, 250);
    last_update_ = now;
    if (phase_ == Phase::Ended) {
        // The host of a race of two went: the one here is judged here.
        if (!over_ && !racers_.empty()) judge(elapsed);
        return;
    }
    strangers_ = 0;
    const bool new_budget = now - budget_since_ >= 100;
    if (new_budget) budget_since_ = now;
    for (Peer& p : peers_) {
        p.messages = 0;
        if (new_budget) p.chunks = 0;
    }
    Endpoint from;
    std::vector<uint8_t> data;
    for (int n = 0; n < 4096 && transport_->receive(from, data); ++n) {
        // Who has had their turn is not even read.
        Peer* p = find(from);
        if (!p && (!host_ || strangers_ >= kVsMaxStrangers)) continue;
        if (p && host_ && ++p->messages > kVsMaxMessages) continue;
        VsMessage m;
        if (!decode(data.data(), data.size(), m)) {
            if (!p) ++strangers_;
            continue;
        }
        if (host_) handle_host(from, m, now);
        else handle_device(m, now);
        if (phase_ == Phase::Ended) return;
    }
    if (phase_ == Phase::Connecting) {
        if (now - phase_since_ > opts_.connect_timeout_ms) {
            finish(End::Lost, "no answer from " + peer());
            return;
        }
        if (now - last_hello_ >= 250) {
            VsMessage h;
            h.type = VsMsg::Hello;
            h.identity = identity_;
            h.count = uint8_t(mine_.size());
            transmit(peers_[0].at, h);
            last_hello_ = now;
        }
        return;
    }
    if (host_) {
        bool lost = false;
        for (size_t i = 0; i < peers_.size();) {
            if (now - peers_[i].last_recv > opts_.timeout_ms) {
                drop(i, "lost the connection", "the connection was lost");
                lost = true;
            } else {
                ++i;
            }
        }
        if (lost) list_devices();
        if (phase_ == Phase::Lobby) {
            bool all = is_ready() && !peers_.empty();
            for (const Peer& p : peers_) all &= p.ready && p.offer == offer_ && p.owed == Peer::Owed::Nothing;
            if (all) begin_race(now);
        }
    } else if (now - peers_[0].last_recv > opts_.timeout_ms) {
        host_gone(End::Lost, "lost the connection to the host");
        return;
    }
    if (phase_ == Phase::Racing) {
        judge(elapsed);
        if (host_ && phase_ == Phase::Racing) watch(elapsed);
    }
    for (Peer& p : peers_) {
        if (phase_ == Phase::Racing && (!host_ || (p.racing && p.owed != Peer::Owed::Start))) {
            if (now - p.last_run >= opts_.send_every_ms) send_run(p, now);
            request_chunks(p, now);
        } else if (now - p.last_lobby >= 100) {
            if (p.owed == Peer::Owed::Start) send_start(p, now);
            else if (p.owed == Peer::Owed::Result) send_result(p, now);
            else send_lobby(p, now);
        }
    }
}

} // namespace chaotix::net
