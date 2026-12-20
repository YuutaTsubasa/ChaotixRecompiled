// VS RACE online (issue #203, docs/VS_RACE.md): the link between the devices
// of a race, each running only the games of its own players.
//
// Not netplay's lockstep (net/netplay.h): each device runs its own games at
// its own pace, and sends what a TIME ATTACK ghost is made of
// (frontend/ghost.h) for each: the state the game was in when it took the
// stage, then its pads frame by frame and the host settings that change what
// the game does. The others play that as a ghost (ghost::Player::start_live),
// so they see exactly where everyone is, a network's delay behind.
//
// The devices form a star. One is the host: it waits on a port, and the others
// join its address, one connection each, so only the host has to be reachable.
// What a device sends of its players goes to the host, which holds it for its
// own ghosts and passes it on to the others. The host picks the stage, the
// rules and for how many players; each device brings 1 to kVsMaxPlayers
// players, with the teams and names they choose. The transport, the ports and
// the check that all run the same game (net::Identity) are netplay's.
//
//   another device                        host
//   HELLO (identity, how many players) ->
//                                 <-      WELCOME or REJECT (other game, other version, full)
//   LOBBY  <->  LOBBY: a device's players and whether it is ready for the
//             host's offer it has seen; the host's stage and rules (its offer,
//             numbered: a change is a new offer) and who is there
//                                 <-      START (race n, its players by number), once all are ready
//   RUN  <->  RUN: for each player the receiver does not run itself: frames
//             run, pads not yet acknowledged and the settings in force for
//             them, the goal and the time, whether they hold the pause, gave
//             up, were hit with no rings or are gone, the start state's size
//   STATE_REQUEST (player, chunks)  <->  STATE_CHUNK (one chunk of a start state)
//                                 <-      RESULT (race n as the host judged it): back in the lobby
//   BYE  <->  BYE
//
// The host is the referee: every device follows the race with vs_race::Race
// from what it hears, and the host's facts, in RESULT, are how it ended, so
// the ranking is the same on all. A device that leaves or falls silent takes
// its own players out and nobody else; without the host there is no race.
// A device that comes during a race waits in the lobby for the next one.
//
// Everything that matters is said again until it is answered, so a lost
// datagram costs only time. Everything from the network is checked before it
// is used: an impossible stage, team, rule, time or margin is refused, names
// are cleaned (vs_race::clean_name), a device is heard only about its own
// players, and nothing is stored or passed on without a limit (the constants
// below). A HELLO costs the host one answer about as long, and nothing is kept
// for it: only a device that answers with the session number from its WELCOME
// (made from its address with a secret) is let in and sent anything more.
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

// 1: 0.18.0 to 0.18.3. 2: 0.19.0, two players, with the rules, names, pausing,
// giving up, and further races on the same connection. 3: up to kVsMaxPlayers
// on several devices, through a lobby. HELLO, REJECT and the start of WELCOME
// keep version 1's layout, so the versions can tell each other apart and say so.
constexpr uint16_t kVsProtocolVersion = 3;
// Pads for one player in one RUN message at most (each 2 bytes), and settings
// changes.
constexpr size_t kVsMaxPads = 240;
constexpr size_t kVsMaxChanges = 8;
constexpr size_t kVsChunkSize = 1024;
// The largest starting state taken from another device (a save state is about
// 145 KB): nobody can make this side set aside more than this for a player.
constexpr uint32_t kVsMaxStateSize = 1u << 20;
// Chunks asked for at a time (every 100 ms), for all players together, and the
// chunks the host sends in 100 ms, to all devices together.
constexpr size_t kVsMaxWanted = 64;
constexpr int kVsChunkBudget = 96;
// The longest race taken from another device: an hour of frames (a level has
// a ten-minute limit, and a bonus ring adds a minute or so); and the most
// settings changes in one.
constexpr uint32_t kVsMaxFrames = 60 * 60 * 60;
constexpr size_t kVsMaxChangesKept = 1u << 16;
// Messages from one device, and from addresses that are none, looked at in one
// update(); the rest are dropped, so one cannot keep the host from the others.
constexpr int kVsMaxMessages = 64;
constexpr int kVsMaxStrangers = 16;

struct VsTeam {
    uint16_t player = stage_select::kKnuckles;
    uint16_t combi = stage_select::kEspio;
    bool operator==(const VsTeam& o) const { return player == o.player && combi == o.combi; }
    bool operator!=(const VsTeam& o) const { return !(*this == o); }
};

// A player as their device brings them, and a player of a race.
struct VsEntry {
    VsTeam team;
    std::string name;   // "" if they gave none
    bool operator==(const VsEntry& o) const { return team == o.team && name == o.name; }
};
struct VsRacer {
    VsEntry entry;
    uint8_t device = 0;   // 0: the host's
};
// A device in the lobby.
struct VsDevice {
    uint8_t id = 0;       // 0: the host
    bool ready = false;
    bool racing = false;  // still in the race that is on
    std::vector<VsEntry> players;
};

// What a RUN message says about a player.
struct VsProgress {
    uint32_t frames = 0;        // frames run since their stage was taken
    bool started = false;       // their stage has been taken
    bool goal = false;
    uint32_t goal_frame = 0;
    bool timed = false;
    int32_t time = 0;
    bool out = false;           // their level ended without the goal
    uint32_t out_frame = 0;
    bool pausing = false;       // they hold the pause (vs_race::Pause)
    vs_race::Race::Loss loss = vs_race::Race::Loss::None;   // gave up, or hit with no rings
    uint32_t loss_frame = 0;
    bool left = false;          // gone (only the host says so)
};

// The wire format, exposed for the tests.
enum class VsMsg : uint8_t { Hello = 1, Welcome, Reject, Run, StateRequest, StateChunk, Bye, Lobby, Start, Result };
struct VsSection {              // RUN: one player
    uint8_t player = 0;
    VsProgress progress;
    uint32_t state_size = 0, state_crc = 0;   // their start state, 0 until known
    uint32_t first = 0;                       // the frame of pads[0]
    std::vector<uint16_t> pads;
    std::vector<ghost::SettingsChange> changes;  // in force for pads[0], and every later change among them
};
struct VsAck {
    uint8_t player = 0;
    uint32_t pads = 0;          // the sender holds this many (every one before)
};
struct VsMessage {
    VsMsg type = VsMsg::Hello;
    uint32_t session = 0;
    Identity identity;                // HELLO, WELCOME
    uint8_t count = 1;                // HELLO: how many players the device brings
    uint8_t you = 0;                  // LOBBY, START from the host: the receiver's device
    uint8_t max_players = 0;          // LOBBY from the host: the race's places
    bool race_on = false;             // LOBBY from the host: a race is being run
    stage_select::Request stage;      // LOBBY, START from the host: place, level, time of day, ...
    vs_race::Rules rules;             // ... and the rules
    uint16_t race = 0;                // the race meant; LOBBY: the last one (0: none yet)
    uint16_t offer = 0;               // LOBBY: the host's offer; from a device, the one it has seen
    std::vector<VsDevice> devices;    // LOBBY: from a device itself alone, from the host all
    std::vector<VsRacer> racers;      // START: the race's players, by number
    std::string reason;               // REJECT, BYE
    uint32_t send_ms = 0, echo_ms = 0;   // LOBBY, START, RUN
    std::vector<VsAck> acks;          // RUN
    std::vector<VsSection> sections;
    // STATE_REQUEST: the player, and the chunks wanted; STATE_CHUNK: its number and bytes.
    uint8_t player = 0;
    std::vector<uint32_t> wanted;
    uint32_t index = 0;
    std::vector<uint8_t> data;
    // RESULT: how it stands with each player, and the decision.
    std::vector<vs_race::Race::Player> result;
    vs_race::Race::End end = vs_race::Race::End::Racing;
    int8_t winner = -1;
};
std::vector<uint8_t> encode(const VsMessage& m);
bool decode(const uint8_t* data, size_t n, VsMessage& out);
// Why two devices cannot race, in words for either; empty if they can.
std::string vs_mismatch(const Identity& host, const Identity& client);

class VsLink {
public:
    // Lobby: before the first race and between races. Racing: a race is on
    // here. Ended: the link is gone (end() says how).
    enum class Phase { Idle, Connecting, Lobby, Racing, Ended };
    enum class End { None, Left, HostLeft, Lost, Rejected, Error };
    struct Options {
        uint32_t timeout_ms = 5000;           // silence that takes a device out
        uint32_t connect_timeout_ms = 15000;  // a host that never answers
        uint32_t send_every_ms = 15;          // RUN messages, at most this often
        // The host takes a device out whose player's game stands still this
        // long (nobody pausing), or is not where the first one finished this
        // long after they did: the others must not wait for ever.
        uint32_t stall_ms = 20000;
        uint32_t behind_ms = 120000;
        bool hurry = false;                   // tests: ten seconds less until a decided race ends, from one second on
    };

    VsLink() = default;
    VsLink(const VsLink&) = delete;
    VsLink& operator=(const VsLink&) = delete;
    VsLink(VsLink&&) = default;
    VsLink& operator=(VsLink&&) = default;

    // The host: waits on `transport` for others, for a race of up to
    // `max_players` on `stage` (place, level, time of day) by `rules`, with
    // its own `players`.
    void host(std::unique_ptr<Transport> transport, const Identity& mine, const stage_select::Request& stage,
              const std::vector<VsEntry>& players, int max_players, const Options& o, uint32_t now_ms,
              const vs_race::Rules& rules = {});
    // Another device: joins the host at `host_at` with its `players`.
    void join(std::unique_ptr<Transport> transport, const Endpoint& host_at, const Identity& mine,
              const std::vector<VsEntry>& players, const Options& o, uint32_t now_ms);
    // Reads the network, answers, sends these players' progress, and judges.
    void update(uint32_t now_ms);
    // Says goodbye and ends the link.
    void leave(uint32_t now_ms);

    Phase phase() const { return phase_; }
    bool is_host() const { return host_; }
    End end() const { return end_; }
    const std::string& end_reason() const { return end_reason_; }
    // What happened with the others (joined, left, refused), oldest first;
    // forgotten once taken.
    std::vector<std::string> take_news();
    std::string peer() const;   // the host's address (not on the host)
    int ping_ms() const;        // to the host; on the host to the slowest device

    // ---- the lobby ----
    const stage_select::Request& stage() const { return stage_; }
    const vs_race::Rules& rules() const { return rules_; }
    int max_players() const { return max_players_; }
    // Everyone connected, the host first (this device too; empty until the
    // host has told).
    const std::vector<VsDevice>& devices() const { return devices_; }
    uint8_t me() const { return me_; }
    int players_here() const;   // in the lobby, all devices together
    // A race this device is not in is being run: it waits for the next.
    bool waiting_for_race() const { return phase_ == Phase::Lobby && race_elsewhere_; }
    // The host's stage and rules for the next race: a change is a new offer,
    // which everyone has to be ready for again. Nothing happens for another
    // device, nor for a stage that cannot be raced.
    void offer(const stage_select::Request& stage, const vs_race::Rules& rules);
    // This device is ready for the next race with these teams and names (or
    // not after all; the number of players stays). Once all devices are, and
    // there is another than the host, the race starts: phase() is Racing, with
    // racers(), stage() and rules() of it, and nothing of the last one.
    void ready(bool on, const std::vector<VsEntry>& players);
    bool is_ready() const;
    // The host takes a device out (in a race as if it had left).
    void remove(uint8_t device);

    // ---- the race ----
    uint16_t race_number() const { return race_no_; }   // 1 the first
    const std::vector<VsRacer>& racers() const { return racers_; }
    bool local(int p) const { return valid(p) && racers_[size_t(p)].device == me_; }
    // The race as this device knows it, final once over() (phase() is then
    // Lobby again, or Ended).
    const vs_race::Race& race() const { return race_; }
    bool over() const { return over_; }
    // It ended because the host went (more than two players): nobody's race.
    bool called_off() const { return called_off_; }
    // Every game stands still: someone holds the pause (paused_by() says who).
    bool frozen() const { return pause_.frozen(); }
    int paused_by() const { return pause_.by(); }

    // This device's players, by number, as their games go: the start state
    // once the stage is taken, then a pad (and the settings in force) for
    // every frame run, and how it stands.
    void set_start(int p, const std::vector<uint8_t>& state);
    void push(int p, uint16_t pad, const ghost::Settings& settings);
    void set_progress(int p, const VsProgress& g);

    // The others, as it arrives: the start state (whole once ready), pads and
    // settings changes not yet taken (take() hands them over), and progress.
    bool start_ready(int p) const { return valid(p) && streams_[size_t(p)].whole; }
    const std::vector<uint8_t>& start(int p) const { return streams_[size_t(p)].start; }
    float start_progress(int p) const;
    uint32_t frames_received(int p) const { return valid(p) ? uint32_t(streams_[size_t(p)].pads.size()) : 0; }
    void take(int p, std::vector<uint32_t>& pads, std::vector<ghost::SettingsChange>& changes);
    const VsProgress& progress(int p) const { return streams_[size_t(p)].progress; }
    // The first settings they ran with (frame 0), once known.
    bool first_settings(int p, ghost::Settings& out) const;

private:
    // One player's game as it is passed around.
    struct Stream {
        VsProgress progress;
        std::vector<uint8_t> start, got;
        uint32_t size = 0, crc = 0, got_count = 0;
        bool whole = false;
        int damaged = 0;
        std::vector<uint16_t> pads;
        std::vector<ghost::SettingsChange> changes;
        size_t taken_pads = 0, taken_changes = 0;
        uint32_t still_ms = 0, behind_ms = 0;   // the host's watch (Options::stall_ms)
    };
    // The other end of a connection: the host's has one for each device, the
    // others' only the host.
    struct Peer {
        Endpoint at;
        uint32_t session = 0;
        uint8_t id = 0;
        std::vector<VsEntry> players;
        bool ready = false;
        uint16_t offer = 0;
        bool racing = false;        // in the race being run
        // The host: said again until the device shows that it has heard it.
        enum class Owed { Nothing, Start, Result } owed = Owed::Nothing;
        uint32_t last_recv = 0, last_run = 0, last_lobby = 0, last_request = 0;
        std::vector<uint32_t> acks; // by player: pads of theirs it holds
        double rtt_ms = 0;
        uint32_t send_ms = 0, send_at = 0;   // theirs, for the echo
        int chunks = 0, messages = 0;        // within the budgets
        size_t next_wanted = 0;              // whose chunks are asked for first
    };

    bool valid(int p) const { return p >= 0 && size_t(p) < streams_.size(); }
    Peer* find(const Endpoint& at);
    uint32_t session_for(const Endpoint& at) const;
    void transmit(const Endpoint& to, const VsMessage& m);
    void reject(const Endpoint& to, const std::string& why);
    void bye(const Endpoint& to, uint32_t session, const std::string& why);
    void news(const std::string& what);
    void finish(End kind, const std::string& reason);
    void host_gone(End kind, const std::string& reason);
    void handle_host(const Endpoint& from, const VsMessage& m, uint32_t now);
    void handle_device(const VsMessage& m, uint32_t now);
    void on_run(Peer& peer, const VsMessage& m, uint32_t now);
    void on_request(Peer& peer, const VsMessage& m);
    void on_chunk(Peer& peer, const VsMessage& m);
    bool speaks_for(const Peer& peer, int p) const;
    std::string no_room(size_t players) const;
    void admit(const Endpoint& from, const VsMessage& m, uint32_t now);
    void drop(size_t peer, const std::string& what, const std::string& tell);
    void list_devices();
    void begin_race(uint32_t now);
    void set_race(const std::vector<VsRacer>& racers, uint32_t now);
    void end_race();
    void judge(uint32_t elapsed_ms);
    void watch(uint32_t elapsed_ms);
    void send_lobby(Peer& peer, uint32_t now);
    void send_start(Peer& peer, uint32_t now);
    void send_result(Peer& peer, uint32_t now);
    void send_run(Peer& peer, uint32_t now);
    void request_chunks(Peer& peer, uint32_t now);
    void stamp(const Peer& peer, VsMessage& m, uint32_t now) const;
    static bool heard(Peer& peer, const VsMessage& m, uint32_t now);

    std::unique_ptr<Transport> transport_;
    Options opts_;
    Phase phase_ = Phase::Idle;
    bool host_ = false;
    Identity identity_;
    uint64_t secret_[2] = {0, 0};
    std::vector<Peer> peers_;
    std::vector<Endpoint> gone_;      // who left or was taken out: their last words are not a joining
    uint8_t next_id_ = 1;
    uint32_t phase_since_ = 0, last_update_ = 0, last_hello_ = 0;
    uint32_t budget_since_ = 0;
    int strangers_ = 0;
    End end_ = End::None;
    std::string end_reason_;
    std::vector<std::string> news_;
    // The lobby.
    stage_select::Request stage_;
    vs_race::Rules rules_;
    int max_players_ = kVsMaxPlayers;
    std::vector<VsDevice> devices_;
    std::vector<VsEntry> mine_;
    uint8_t me_ = 0;
    bool told_ = false;               // the host has answered from the lobby
    uint16_t offer_ = 1, ready_offer_ = 0;
    bool ready_ = false, race_elsewhere_ = false;
    // The race.
    uint16_t race_no_ = 0;
    std::vector<VsRacer> racers_;
    std::vector<Stream> streams_;
    vs_race::Race race_;
    vs_race::Pause pause_;
    bool over_ = false, called_off_ = false;
    uint32_t decided_ms_ = 0;
};

const char* vs_phase_name(VsLink::Phase p);

} // namespace chaotix::net
