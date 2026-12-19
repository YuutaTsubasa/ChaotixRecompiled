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
        // Version 1 has no room for a name, and drops a HELLO that is not
        // exactly its own layout without a word: the name goes behind the
        // last string, after a zero byte, so a host of version 1 can still
        // read which version this is and say so.
        o.str(m.identity.must_match + std::string(1, '\0') + m.name);
        put_team(o, m.team);
        put_stage(o, m.stage);
        if (m.type == VsMsg::Welcome) put_rules(o, m.rules);
        break;
    case VsMsg::Lobby:
    case VsMsg::Start:
        o.u16(m.race);
        o.u16(m.offer);
        o.u8(m.ready ? 1 : 0);
        put_team(o, m.team);
        put_stage(o, m.stage);
        put_rules(o, m.rules);
        o.str(m.name);
        o.u32(m.send_ms);
        o.u32(m.echo_ms);
        break;
    case VsMsg::Reject:
    case VsMsg::Bye:
        o.str(m.reason);
        break;
    case VsMsg::Run: {
        const VsProgress& p = m.progress;
        o.u16(m.race);
        o.u32(p.frames);
        o.u8(uint8_t((p.started ? 1 : 0) | (p.goal ? 2 : 0) | (p.timed ? 4 : 0) | (p.out ? 8 : 0) |
                     (p.pausing ? 16 : 0)));
        o.u8(uint8_t(p.loss));
        o.u32(p.loss_frame);
        o.u32(p.out_frame);
        o.u32(p.goal_frame);
        o.u32(uint32_t(p.time));
        o.u32(m.state_size);
        o.u32(m.state_crc);
        o.u32(m.ack);
        o.u32(m.first);
        const size_t np = std::min(m.pads.size(), kVsMaxPads);
        o.u16(uint16_t(np));
        for (size_t i = 0; i < np; ++i) o.u16(m.pads[i]);
        const size_t nc = std::min(m.changes.size(), kVsMaxChanges);
        o.u8(uint8_t(nc));
        for (size_t i = 0; i < nc; ++i) put_settings(o, m.changes[i]);
        o.u32(m.send_ms);
        o.u32(m.echo_ms);
        break;
    }
    case VsMsg::StateRequest: {
        const size_t n = std::min(m.wanted.size(), kVsMaxWanted);
        o.u16(m.race);
        o.u16(uint16_t(n));
        for (size_t i = 0; i < n; ++i) o.u32(m.wanted[i]);
        break;
    }
    case VsMsg::StateChunk: {
        o.u16(m.race);
        o.u32(m.index);
        const size_t n = std::min(m.data.size(), kVsChunkSize);
        o.u16(uint16_t(n));
        o.b.insert(o.b.end(), m.data.begin(), m.data.begin() + long(n));
        break;
    }
    }
    return std::move(o.b);
}

bool decode(const uint8_t* data, size_t n, VsMessage& out) {
    In in{data, n};
    for (uint8_t c : kMagic)
        if (in.u8() != c) return false;
    const uint8_t type = in.u8();
    if (type < uint8_t(VsMsg::Hello) || type > uint8_t(VsMsg::Start)) return false;
    out = VsMessage{};
    out.type = VsMsg(type);
    out.session = in.u32();
    switch (out.type) {
    case VsMsg::Hello:
    case VsMsg::Welcome:
        get_identity(in, out.identity);
        // Another version: what follows may be laid out otherwise, and only
        // which version it is matters.
        if (in.ok && out.identity.protocol != kVsProtocolVersion) return true;
        out.identity.must_match = in.str();
        if (const size_t z = out.identity.must_match.find('\0'); z != std::string::npos) {
            out.name = vs_race::clean_name(out.identity.must_match.substr(z + 1));
            out.identity.must_match.resize(z);
        }
        get_team(in, out.team);
        get_stage(in, out.stage);
        if (out.type == VsMsg::Welcome) get_rules(in, out.rules);
        break;
    case VsMsg::Lobby:
    case VsMsg::Start:
        out.race = in.u16();
        out.offer = in.u16();
        out.ready = in.u8() & 1;
        get_team(in, out.team);
        get_stage(in, out.stage);
        get_rules(in, out.rules);
        out.name = vs_race::clean_name(in.str());
        out.send_ms = in.u32();
        out.echo_ms = in.u32();
        break;
    case VsMsg::Reject:
    case VsMsg::Bye:
        out.reason = clean_words(in.str());
        break;
    case VsMsg::Run: {
        VsProgress& p = out.progress;
        out.race = in.u16();
        p.frames = in.u32();
        const uint8_t f = in.u8();
        p.started = f & 1;
        p.goal = f & 2;
        p.timed = f & 4;
        p.out = f & 8;
        p.pausing = f & 16;
        const uint8_t loss = in.u8();
        if (loss > uint8_t(vs_race::Race::Loss::NoRings)) return false;
        p.loss = vs_race::Race::Loss(loss);
        p.loss_frame = in.u32();
        p.out_frame = in.u32();
        p.goal_frame = in.u32();
        p.time = int32_t(in.u32());
        if (p.frames > kVsMaxFrames || p.goal_frame > p.frames || p.loss_frame > p.frames || p.out_frame > p.frames ||
            (p.timed && (p.time < 0 || p.time > int32_t(kVsMaxFrames))))
            return false;
        out.state_size = in.u32();
        out.state_crc = in.u32();
        out.ack = in.u32();
        out.first = in.u32();
        const size_t np = in.u16();
        if (np > kVsMaxPads || !in.need(np * 2)) return false;
        out.pads.resize(np);
        for (size_t i = 0; i < np; ++i) out.pads[i] = in.u16();
        const size_t nc = in.u8();
        if (nc > kVsMaxChanges) return false;
        out.changes.resize(nc);
        for (size_t i = 0; i < nc; ++i) get_settings(in, out.changes[i]);
        out.send_ms = in.u32();
        out.echo_ms = in.u32();
        break;
    }
    case VsMsg::StateRequest: {
        out.race = in.u16();
        const size_t k = in.u16();
        if (k > kVsMaxWanted) return false;
        out.wanted.resize(k);
        for (size_t i = 0; i < k; ++i) out.wanted[i] = in.u32();
        break;
    }
    case VsMsg::StateChunk: {
        out.race = in.u16();
        out.index = in.u32();
        const size_t k = in.u16();
        if (k > kVsChunkSize || !in.need(k)) return false;
        out.data.assign(in.p, in.p + k);
        in.p += k;
        in.n -= k;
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
    case VsLink::Phase::Waiting: return "waiting";
    case VsLink::Phase::Connecting: return "connecting";
    case VsLink::Phase::Racing: return "racing";
    case VsLink::Phase::Between: return "between races";
    case VsLink::Phase::Ended: return "ended";
    }
    return "";
}

void VsLink::host(std::unique_ptr<Transport> transport, const Identity& mine, const stage_select::Request& stage,
                  const VsTeam& team, const Options& o, uint32_t now_ms, const vs_race::Rules& rules,
                  const std::string& name) {
    *this = VsLink{};
    transport_ = std::move(transport);
    opts_ = o;
    identity_ = mine;
    identity_.protocol = kVsProtocolVersion;
    host_ = true;
    stage_ = stage;
    rules_ = rules;
    name_ = vs_race::clean_name(name);
    team_ = team;
    std::random_device rd;
    session_ = (uint32_t(rd()) ^ now_ms) | 1u;
    phase_ = Phase::Waiting;
    phase_since_ = now_ms;
}

void VsLink::join(std::unique_ptr<Transport> transport, const Endpoint& host_at, const Identity& mine,
                  const VsTeam& team, const Options& o, uint32_t now_ms, const std::string& name) {
    *this = VsLink{};
    name_ = vs_race::clean_name(name);
    transport_ = std::move(transport);
    opts_ = o;
    identity_ = mine;
    identity_.protocol = kVsProtocolVersion;
    host_ = false;
    peer_ = host_at;
    team_ = team;
    phase_ = Phase::Connecting;
    phase_since_ = now_ms;
    last_hello_ = now_ms - 1000;
}

std::string VsLink::peer() const { return transport_ && peer_.valid() ? transport_->describe(peer_) : std::string(); }

void VsLink::send(const VsMessage& m) {
    if (!transport_ || !peer_.valid()) return;
    const std::vector<uint8_t> b = encode(m);
    transport_->send(peer_, b.data(), b.size());
}

void VsLink::finish(End kind, const std::string& reason) {
    if (phase_ == Phase::Ended) return;
    phase_ = Phase::Ended;
    end_ = kind;
    end_reason_ = reason;
}

void VsLink::leave(uint32_t now_ms, const std::string& why) {
    (void)now_ms;
    if (phase_ == Phase::Racing || phase_ == Phase::Between || phase_ == Phase::Connecting) {
        VsMessage m;
        m.type = VsMsg::Bye;
        m.session = session_;
        m.reason = why;
        // Twice: a lost goodbye only costs the other a timeout, but why wait.
        send(m);
        send(m);
    }
    finish(End::Left, "you left the race");
}

void VsLink::reject(const Endpoint& to, const std::string& why) {
    VsMessage r;
    r.type = VsMsg::Reject;
    r.reason = why;
    const std::vector<uint8_t> b = encode(r);
    transport_->send(to, b.data(), b.size());
}

void VsLink::reset_race() {
    start_.clear();
    start_crc_ = 0;
    pads_.clear();
    changes_.clear();
    mine_ = VsProgress{};
    their_ack_ = 0;
    their_start_.clear();
    got_.clear();
    their_size_ = their_crc_ = got_count_ = 0;
    their_ready_ = false;
    their_pads_.clear();
    their_changes_.clear();
    taken_pads_ = taken_changes_ = 0;
    theirs_ = VsProgress{};
    ready_ = they_ready_ = their_between_ = false;
}

void VsLink::race_over() {
    if (phase_ != Phase::Racing) return;
    phase_ = Phase::Between;
    mine_.pausing = false;
    ready_ = false;
    last_lobby_ = last_send_ - 1000;
}

void VsLink::offer(const stage_select::Request& stage, const vs_race::Rules& rules) {
    if (!host_ || phase_ != Phase::Between || !valid_stage(stage)) return;
    if (stage.place == stage_.place && stage.level == stage_.level && stage.attime == stage_.attime && rules == rules_)
        return;
    take_stage(stage_, stage);
    rules_ = rules;
    ++offer_;
    ready_ = false;  // for what was offered before
}

void VsLink::ready(bool on, const VsTeam& team) {
    if (phase_ != Phase::Between || !valid_team(team)) return;
    ready_ = on;
    ready_offer_ = offer_;
    if (on) team_ = team;
    last_lobby_ -= 1000;   // said at once
}

bool VsLink::is_ready() const { return ready_ && (host_ || ready_offer_ == offer_); }

bool VsLink::they_are_ready() const { return their_between_ && they_ready_ && (!host_ || their_offer_ == offer_); }

void VsLink::send_lobby(uint32_t now, VsMsg type) {
    VsMessage m;
    m.type = type;
    m.session = session_;
    m.race = race_;
    m.offer = offer_;
    m.ready = is_ready();
    m.team = team_;
    m.name = name_;
    m.stage = stage_;
    m.rules = rules_;
    m.send_ms = now;
    m.echo_ms = peer_send_ms_ ? peer_send_ms_ + (now - peer_send_at_) : 0;
    send(m);
    last_lobby_ = now;
}

void VsLink::heard(uint32_t send_ms, uint32_t echo_ms, uint32_t now) {
    if (echo_ms && now >= echo_ms) {
        const double rtt = double(now - echo_ms);
        rtt_ms_ = rtt_ms_ == 0 ? rtt : rtt_ms_ * 0.9 + rtt * 0.1;
    }
    peer_send_ms_ = send_ms;
    peer_send_at_ = now;
}

void VsLink::start_racing(uint32_t now) {
    phase_ = Phase::Racing;
    phase_since_ = now;
    last_recv_ = now;
    last_send_ = now - opts_.send_every_ms;
}

void VsLink::set_start(const std::vector<uint8_t>& state) {
    if (!start_.empty()) return;
    start_ = state;
    start_crc_ = crc32(start_);
}

void VsLink::push(uint16_t pad, const ghost::Settings& settings) {
    const uint32_t frame = uint32_t(pads_.size());
    pads_.push_back(pad);
    if (changes_.empty() || changes_.back().settings != settings) changes_.push_back({frame, settings});
}

float VsLink::their_start_progress() const {
    if (their_ready_) return 1.0f;
    const uint32_t n = chunks_of(their_size_);
    return n ? float(got_count_) / float(n) : 0.0f;
}

void VsLink::take(std::vector<uint32_t>& pads, std::vector<ghost::SettingsChange>& changes) {
    pads.clear();
    changes.clear();
    for (size_t i = taken_pads_; i < their_pads_.size(); ++i) pads.push_back(their_pads_[i]);
    taken_pads_ = their_pads_.size();
    for (size_t i = taken_changes_; i < their_changes_.size(); ++i) changes.push_back(their_changes_[i]);
    taken_changes_ = their_changes_.size();
}

bool VsLink::their_first_settings(ghost::Settings& out) const {
    if (their_changes_.empty() || their_changes_.front().frame != 0) return false;
    out = their_changes_.front().settings;
    return true;
}

void VsLink::send_run(uint32_t now) {
    VsMessage m;
    m.type = VsMsg::Run;
    m.session = session_;
    m.race = race_;
    m.progress = mine_;
    if (!start_.empty()) {
        m.state_size = uint32_t(start_.size());
        m.state_crc = start_crc_;
    }
    m.ack = uint32_t(their_pads_.size());
    m.first = std::min<uint32_t>(their_ack_, uint32_t(pads_.size()));
    const size_t end = std::min(pads_.size(), size_t(m.first) + kVsMaxPads);
    m.pads.assign(pads_.begin() + long(m.first), pads_.begin() + long(end));
    // The change in force for the first pad, then every later one among
    // them: whatever the receiver missed before, it knows the settings for
    // each pad it takes.
    for (size_t i = 0; i < changes_.size() && m.changes.size() < kVsMaxChanges; ++i) {
        const bool in_force = changes_[i].frame <= m.first &&
                              (i + 1 == changes_.size() || changes_[i + 1].frame > m.first);
        const bool among = changes_[i].frame > m.first && changes_[i].frame < end;
        if (in_force || among) m.changes.push_back(changes_[i]);
        // More changes than fit: send the pads only that far.
        if (m.changes.size() == kVsMaxChanges && i + 1 < changes_.size() && changes_[i + 1].frame < end)
            m.pads.resize(changes_[i + 1].frame - m.first);
    }
    m.send_ms = now;
    m.echo_ms = peer_send_ms_ ? peer_send_ms_ + (now - peer_send_at_) : 0;
    send(m);
    last_send_ = now;
}

void VsLink::request_chunks(uint32_t now) {
    if (their_ready_ || !their_size_ || now - last_request_ < 100) return;
    last_request_ = now;
    VsMessage m;
    m.type = VsMsg::StateRequest;
    m.session = session_;
    m.race = race_;
    const uint32_t n = chunks_of(their_size_);
    for (uint32_t i = 0; i < n && m.wanted.size() < kVsMaxWanted; ++i)
        if (!got_[i]) m.wanted.push_back(i);
    send(m);
}

void VsLink::handle(const Endpoint& from, const VsMessage& m, uint32_t now) {
    if (m.type == VsMsg::Hello) {
        if (!host_) return;
        if (phase_ == Phase::Waiting) {
            std::string why = vs_mismatch(identity_, m.identity);
            if (why.empty() && !valid_team(m.team)) why = "the other player's characters are not in the game";
            if (!why.empty()) {
                reject(from, why);
                notice_ = "refused a player: " + why;
                return;
            }
            peer_ = from;
            their_team_ = m.team;
            their_name_ = m.name;
            start_racing(now);
        } else if (from != peer_) {
            reject(from, "a race is already on");
            return;
        } else if (phase_ != Phase::Racing || race_ != 1) {
            return;  // a HELLO long on the way
        }
        // (Again) welcome: the stage and the host's team.
        VsMessage w;
        w.type = VsMsg::Welcome;
        w.session = session_;
        w.identity = identity_;
        w.team = team_;
        w.name = name_;
        w.stage = stage_;
        w.rules = rules_;
        send(w);
        last_recv_ = now;
        return;
    }
    if (from != peer_) return;
    switch (m.type) {
    case VsMsg::Welcome:
        if (host_ || phase_ != Phase::Connecting) return;
        if (m.identity.protocol != kVsProtocolVersion) {
            finish(End::Rejected, vs_mismatch(m.identity, identity_));
            return;
        }
        if (!valid_team(m.team) || !valid_stage(m.stage)) {
            finish(End::Rejected, "the host asked for a race this game does not have");
            return;
        }
        session_ = m.session;
        their_team_ = m.team;
        their_name_ = m.name;
        take_stage(stage_, m.stage);
        rules_ = m.rules;
        start_racing(now);
        return;
    case VsMsg::Reject:
        if (!host_ && phase_ == Phase::Connecting) finish(End::Rejected, m.reason);
        return;
    default: break;
    }
    if (m.session != session_ || (phase_ != Phase::Racing && phase_ != Phase::Between)) return;
    last_recv_ = now;
    switch (m.type) {
    case VsMsg::Lobby:
        if (host_ && phase_ == Phase::Racing && m.race == uint16_t(race_ - 1)) {
            send_lobby(now, VsMsg::Start);  // they have not heard that it began
            return;
        }
        if (m.race != race_ || !valid_team(m.team)) return;
        // (Sent before one already here: what it says is out of date.)
        if (their_between_ && int32_t(m.send_ms - peer_send_ms_) < 0) return;
        their_between_ = true;
        // This side's race goes on as it is until it is over here too; what
        // is offered is said again then.
        if (phase_ == Phase::Between) {
            if (!host_ && valid_stage(m.stage)) {
                offer_ = m.offer;
                take_stage(stage_, m.stage);
                rules_ = m.rules;
            }
            their_team_ = m.team;
            their_name_ = m.name;
            they_ready_ = m.ready;
            their_offer_ = m.offer;
        }
        heard(m.send_ms, m.echo_ms, now);
        return;
    case VsMsg::Start:
        if (host_ || phase_ != Phase::Between || m.race != uint16_t(race_ + 1) || !valid_team(m.team) || !valid_stage(m.stage))
            return;
        reset_race();
        race_ = m.race;
        offer_ = m.offer;
        their_team_ = m.team;
        their_name_ = m.name;
        take_stage(stage_, m.stage);
        rules_ = m.rules;
        heard(m.send_ms, m.echo_ms, now);
        start_racing(now);
        return;
    case VsMsg::Run: {
        if (m.race != race_) return;
        // What it says of its sender, unless one sent later is here already
        // (a pause let go of must not come back).
        const bool late = peer_send_ms_ && int32_t(m.send_ms - peer_send_ms_) < 0;
        if (!late) theirs_ = m.progress;
        if (m.state_size && m.state_size <= kVsMaxStateSize && !their_size_) {
            their_size_ = m.state_size;
            their_crc_ = m.state_crc;
            got_.assign(chunks_of(their_size_), 0);
            their_start_.assign(their_size_, 0);
            got_count_ = 0;
            last_request_ = now - 1000;
        }
        // Their pads: whatever extends what is here.
        const uint32_t have = uint32_t(their_pads_.size());
        if (have < kVsMaxFrames && m.first <= have && m.first + m.pads.size() > have) {
            // The settings first, for the frames about to be added.
            for (const ghost::SettingsChange& c : m.changes)
                if (c.frame <= m.first + m.pads.size() &&
                    (their_changes_.empty() || c.frame > their_changes_.back().frame))
                    their_changes_.push_back(c);
            their_pads_.insert(their_pads_.end(), m.pads.begin() + long(have - m.first), m.pads.end());
        } else if (their_changes_.empty() && !m.changes.empty() && m.changes.front().frame == 0) {
            their_changes_.push_back(m.changes.front());
        }
        their_ack_ = std::max(their_ack_, std::min<uint32_t>(m.ack, uint32_t(pads_.size())));
        if (!late) heard(m.send_ms, m.echo_ms, now);
        return;
    }
    case VsMsg::StateRequest: {
        if (start_.empty() || m.race != race_) return;
        const uint32_t n = chunks_of(uint32_t(start_.size()));
        for (uint32_t i : m.wanted) {
            if (i >= n) continue;
            VsMessage c;
            c.type = VsMsg::StateChunk;
            c.session = session_;
            c.race = race_;
            c.index = i;
            const size_t at = size_t(i) * kVsChunkSize;
            const size_t len = std::min(kVsChunkSize, start_.size() - at);
            c.data.assign(start_.begin() + long(at), start_.begin() + long(at + len));
            send(c);
        }
        return;
    }
    case VsMsg::StateChunk: {
        if (m.race != race_ || their_ready_ || !their_size_ || m.index >= got_.size() || got_[m.index]) return;
        const size_t at = size_t(m.index) * kVsChunkSize;
        const size_t len = std::min(kVsChunkSize, size_t(their_size_) - at);
        if (m.data.size() != len) return;
        std::copy(m.data.begin(), m.data.end(), their_start_.begin() + long(at));
        got_[m.index] = 1;
        if (++got_count_ == got_.size()) {
            if (crc32(their_start_) == their_crc_) {
                their_ready_ = true;
            } else {
                // Damaged on the way (it should not be: UDP checks it): again.
                std::fill(got_.begin(), got_.end(), 0);
                got_count_ = 0;
            }
        }
        return;
    }
    case VsMsg::Bye:
        finish(End::OtherLeft, m.reason.empty() ? "the other player left the race" : m.reason);
        return;
    default: return;
    }
}

void VsLink::update(uint32_t now_ms) {
    if (!transport_ || phase_ == Phase::Idle || phase_ == Phase::Ended) return;
    Endpoint from;
    std::vector<uint8_t> data;
    while (transport_->receive(from, data)) {
        VsMessage m;
        if (!decode(data.data(), data.size(), m)) continue;
        handle(from, m, now_ms);
        if (phase_ == Phase::Ended) return;
    }
    switch (phase_) {
    case Phase::Connecting:
        if (now_ms - phase_since_ > opts_.connect_timeout_ms) {
            finish(End::Lost, "no answer from " + peer());
            return;
        }
        if (now_ms - last_hello_ >= 250) {
            VsMessage h;
            h.type = VsMsg::Hello;
            h.identity = identity_;
            h.team = team_;
            h.name = name_;
            send(h);
            last_hello_ = now_ms;
        }
        break;
    case Phase::Racing:
    case Phase::Between:
        if (now_ms - last_recv_ > opts_.timeout_ms) {
            finish(End::Lost, "lost the connection to the other player");
            return;
        }
        if (phase_ == Phase::Between) {
            if (host_ && is_ready() && they_are_ready()) {
                // The next race: told again whenever the other side still
                // speaks from between them.
                reset_race();
                ++race_;
                start_racing(now_ms);
                send_lobby(now_ms, VsMsg::Start);
                return;
            }
            if (now_ms - last_lobby_ >= 100) send_lobby(now_ms, VsMsg::Lobby);
            // How this side's race ended, until theirs is over too.
            if (their_between_) return;
        }
        if (now_ms - last_send_ >= opts_.send_every_ms) send_run(now_ms);
        request_chunks(now_ms);
        break;
    default: break;
    }
}

} // namespace chaotix::net
