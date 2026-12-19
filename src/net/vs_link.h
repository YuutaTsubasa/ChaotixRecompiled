// VS RACE online (issue #203, docs/VS_RACE.md): the link between two
// players racing each other, each in their own game.
//
// Not netplay's lockstep (net/netplay.h): each side runs only its own game,
// at its own pace, and sends the other what a TIME ATTACK ghost is made of
// (frontend/ghost.h): the state its game was in when it took the stage, then
// its pads frame by frame and the host settings that change what the game
// does. The other side plays that as a ghost (ghost::Player::start_live), so
// it sees exactly where its opponent is, a network's delay behind.
//
// The connection is netplay's: the same UDP transport and ports, the same
// check that both run the same game (net::Identity), the host waiting on a
// port and the other joining its address. The host picks the stage and the
// rules; each picks their own team and name.
//
//   client                                host
//   HELLO (identity, team, name)  ->
//                                 <-      WELCOME (stage, rules, host's team and name) or REJECT
//   (both start their stage: race 1)
//   RUN  <->  RUN: frames run, pads not yet acknowledged and the settings in
//             force for them, the goal and the time, whether the sender holds
//             the pause, gave up or was hit with no rings, the start state's size
//   STATE_REQUEST (chunks)  <->  STATE_CHUNK (one chunk of the start state)
//   (the race over on a side: that side is between races, still connected)
//   LOBBY  <->  LOBBY: the host's stage and rules for the next race (its
//             offer, numbered: a change is a new offer), each side's team and
//             name, and whether it is ready for the offer it has seen
//                                 <-      START (race n + 1), once both are ready
//   BYE  <->  BYE
//
// Everything that matters is said again until it is answered, so a lost
// datagram costs only time. RUN and the state's messages carry the race's
// number: what is left on the way from the race before is not mixed into the
// next. Everything from the network is checked before it is used: an
// impossible stage, team, rule, time or margin is refused, names are cleaned
// (vs_race::clean_name), and nothing is stored without a limit.
//
// Platform-independent like the netplay session: datagrams through a
// Transport, time given by the caller in milliseconds.
#pragma once
#include "frontend/ghost.h"
#include "frontend/vs_race.h"
#include "net/protocol.h"
#include "net/transport.h"
#include "runtime/stage_select.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace chaotix::net {

// 1: 0.18.0 to 0.18.3. 2: the rules, names, pausing, giving up, and further
// races on the same connection. HELLO, REJECT and the start of WELCOME keep
// version 1's layout, so the two versions can tell each other apart and say so.
constexpr uint16_t kVsProtocolVersion = 2;
// Pads in one RUN message at most (each 2 bytes), and settings changes.
constexpr size_t kVsMaxPads = 240;
constexpr size_t kVsMaxChanges = 8;
constexpr size_t kVsChunkSize = 1024;
// The largest starting state taken from the other side (a save state is about
// 118 KB): a peer cannot make this side allocate more than this.
constexpr uint32_t kVsMaxStateSize = 4u << 20;
constexpr size_t kVsMaxWanted = 64;
// The longest race taken from the other side: an hour of frames (a level has
// a ten-minute limit, and a bonus ring adds a minute or so).
constexpr uint32_t kVsMaxFrames = 60 * 60 * 60;

struct VsTeam {
    uint16_t player = stage_select::kKnuckles;
    uint16_t combi = stage_select::kEspio;
    bool operator==(const VsTeam& o) const { return player == o.player && combi == o.combi; }
};

// What a RUN message says about its sender.
struct VsProgress {
    uint32_t frames = 0;        // frames run since its stage was taken
    bool started = false;       // its stage has been taken
    bool goal = false;
    uint32_t goal_frame = 0;
    bool timed = false;
    int32_t time = 0;
    bool out = false;           // its level ended without the goal
    uint32_t out_frame = 0;
    bool pausing = false;       // it holds the pause (vs_race::Pause)
    vs_race::Race::Loss loss = vs_race::Race::Loss::None;   // gave up, or hit with no rings
    uint32_t loss_frame = 0;
};

// The wire format, exposed for the tests.
enum class VsMsg : uint8_t { Hello = 1, Welcome, Reject, Run, StateRequest, StateChunk, Bye, Lobby, Start };
struct VsMessage {
    VsMsg type = VsMsg::Hello;
    uint32_t session = 0;
    Identity identity;                // HELLO, WELCOME
    VsTeam team;                      // HELLO, WELCOME, LOBBY, START: the sender's, ...
    std::string name;                 // ... and their name
    stage_select::Request stage;      // WELCOME, LOBBY and START, from the host: place, level, time of day, ...
    vs_race::Rules rules;             // ... and the rules
    uint16_t race = 1;                // RUN, STATE_*: the race meant; LOBBY: the last one; START: the next
    uint16_t offer = 0;               // LOBBY: the host's offer; from the client, the one it has seen
    bool ready = false;               // LOBBY: ready for that offer
    std::string reason;               // REJECT, BYE
    // RUN
    VsProgress progress;
    uint32_t state_size = 0, state_crc = 0;   // the sender's start state, 0 until known
    uint32_t ack = 0;                 // the receiver's pads the sender holds (every one before)
    uint32_t first = 0;               // the frame of pads[0]
    std::vector<uint16_t> pads;
    std::vector<ghost::SettingsChange> changes;  // in force for pads[0], and every later change among them
    uint32_t send_ms = 0, echo_ms = 0;
    // STATE_REQUEST: the chunks wanted; STATE_CHUNK: its number and bytes.
    std::vector<uint32_t> wanted;
    uint32_t index = 0;
    std::vector<uint8_t> data;
};
std::vector<uint8_t> encode(const VsMessage& m);
bool decode(const uint8_t* data, size_t n, VsMessage& out);
// Why two sides cannot race, in words for either; empty if they can.
std::string vs_mismatch(const Identity& host, const Identity& client);

class VsLink {
public:
    enum class Phase { Idle, Waiting, Connecting, Racing, Between, Ended };
    enum class End { None, Left, OtherLeft, Lost, Rejected, Error };
    struct Options {
        uint32_t timeout_ms = 5000;           // silence that ends a race
        uint32_t connect_timeout_ms = 15000;  // a host that never answers
        uint32_t send_every_ms = 15;          // RUN messages, at most this often
    };

    VsLink() = default;
    VsLink(const VsLink&) = delete;
    VsLink& operator=(const VsLink&) = delete;
    VsLink(VsLink&&) = default;
    VsLink& operator=(VsLink&&) = default;

    // The host: waits on `transport` for a player; the race is on `stage`
    // (place, level, time of day) with `team`, by `rules`.
    void host(std::unique_ptr<Transport> transport, const Identity& mine, const stage_select::Request& stage,
              const VsTeam& team, const Options& o, uint32_t now_ms, const vs_race::Rules& rules = {},
              const std::string& name = {});
    // The other player: joins the host at `host_at` with `team`.
    void join(std::unique_ptr<Transport> transport, const Endpoint& host_at, const Identity& mine, const VsTeam& team,
              const Options& o, uint32_t now_ms, const std::string& name = {});
    // Reads the network, answers, and sends this side's progress.
    void update(uint32_t now_ms);
    // Says goodbye and ends the link.
    void leave(uint32_t now_ms, const std::string& why = "the other player left the race");

    Phase phase() const { return phase_; }
    bool is_host() const { return host_; }
    End end() const { return end_; }
    const std::string& end_reason() const { return end_reason_; }
    const std::string& notice() const { return notice_; }
    std::string peer() const;
    int ping_ms() const { return int(rtt_ms_ + 0.5); }
    // Racing: the stage (host's choice), and each side's team.
    const stage_select::Request& stage() const { return stage_; }
    const VsTeam& team() const { return team_; }
    const VsTeam& their_team() const { return their_team_; }
    // The race's rules (the host's choice), the other player's name ("" if
    // they gave none), and which race this is (1 the first).
    const vs_race::Rules& rules() const { return rules_; }
    const std::string& their_name() const { return their_name_; }
    uint16_t race() const { return race_; }

    // This side's race is over (its result is shown): the link stays, between
    // races, going on telling the other side how this one ended until theirs
    // is over too.
    void race_over();
    // Between races. The host's stage and rules for the next one: a change is
    // a new offer, which the other side has to be ready for again. Nothing
    // happens for the client, nor for a stage that cannot be raced.
    void offer(const stage_select::Request& stage, const vs_race::Rules& rules);
    // This side is ready for the next race with `team` (or not after all).
    // The client's is for the offer it has seen. Once both are, it starts:
    // phase() is Racing again, with stage(), rules() and the teams of the new
    // race, and nothing of the old one.
    void ready(bool on, const VsTeam& team);
    bool is_ready() const;
    bool they_are_ready() const;
    // The other side's race is over too.
    bool they_are_between() const { return their_between_; }

    // This side, as its game goes: the start state once its stage is taken,
    // then a pad (and the settings in force) for every frame run, and how
    // it stands.
    void set_start(const std::vector<uint8_t>& state);
    void push(uint16_t pad, const ghost::Settings& settings);
    void set_progress(const VsProgress& p) { mine_ = p; }

    // The other side, as it arrives: its start state (whole once ready),
    // pads and settings changes not yet taken (take() hands them over and
    // forgets them), and its progress.
    bool their_start_ready() const { return their_ready_; }
    const std::vector<uint8_t>& their_start() const { return their_start_; }
    float their_start_progress() const;
    uint32_t their_frames_received() const { return uint32_t(their_pads_.size()); }
    void take(std::vector<uint32_t>& pads, std::vector<ghost::SettingsChange>& changes);
    const VsProgress& their_progress() const { return theirs_; }
    // The first settings they ran with (frame 0), once known.
    bool their_first_settings(ghost::Settings& out) const;

private:
    void handle(const Endpoint& from, const VsMessage& m, uint32_t now);
    void send(const VsMessage& m);
    void send_run(uint32_t now);
    void request_chunks(uint32_t now);
    void finish(End kind, const std::string& reason);
    void start_racing(uint32_t now);
    void reset_race();
    void send_lobby(uint32_t now, VsMsg type);
    void reject(const Endpoint& to, const std::string& why);
    void heard(uint32_t send_ms, uint32_t echo_ms, uint32_t now);

    std::unique_ptr<Transport> transport_;
    Options opts_;
    Phase phase_ = Phase::Idle;
    bool host_ = false;
    Endpoint peer_;
    Identity identity_;
    uint32_t session_ = 0;
    uint32_t phase_since_ = 0, last_recv_ = 0, last_send_ = 0, last_hello_ = 0, last_request_ = 0;
    End end_ = End::None;
    std::string end_reason_, notice_;
    stage_select::Request stage_;
    VsTeam team_, their_team_;
    vs_race::Rules rules_;
    std::string name_, their_name_;
    uint16_t race_ = 1;
    // Between races: the host's offer (the client: the one last seen), each
    // side's readiness and the offer it was for.
    uint16_t offer_ = 1, ready_offer_ = 0, their_offer_ = 0;
    bool ready_ = false, they_ready_ = false, their_between_ = false;
    uint32_t last_lobby_ = 0;
    // This side.
    std::vector<uint8_t> start_;
    uint32_t start_crc_ = 0;
    std::vector<uint16_t> pads_;
    std::vector<ghost::SettingsChange> changes_;
    VsProgress mine_;
    uint32_t their_ack_ = 0;     // our pads they hold
    // The other side.
    std::vector<uint8_t> their_start_;
    std::vector<uint8_t> got_;
    uint32_t their_size_ = 0, their_crc_ = 0, got_count_ = 0;
    bool their_ready_ = false;
    std::vector<uint16_t> their_pads_;
    std::vector<ghost::SettingsChange> their_changes_;
    size_t taken_pads_ = 0, taken_changes_ = 0;
    VsProgress theirs_;
    double rtt_ms_ = 0;
    uint32_t peer_send_ms_ = 0, peer_send_at_ = 0;
};

const char* vs_phase_name(VsLink::Phase p);

} // namespace chaotix::net
