// chaotix_headless's VS RACE modes (issue #203, docs/VS_RACE.md): two to
// kVsMaxPlayers players' games racing each other, with no window, and checked.
//
//   --vs-race FRAME:PLACE:LEVEL:TIME:P1:P1PARTNER:P2:P2PARTNER[:P3:...]
//       all games from power-on; at FRAME each is asked for the stage with
//       its own team, the way the app's VS RACE starts one. As many players
//       as teams.
//   --vs-ghost1 FILE / --vs-ghost2 FILE / ...
//       a player's game from a TIME ATTACK ghost's start, played with the
//       ghost's pads (and settings): a recorded run, so a race can be run to
//       the goal. Either player may come from one or the other way.
//   --vs-press P:FRAME:BUTTONS[:DURATION]   a press for player P (from 1),
//       FRAME counted from the player's start (the stage taken); added to
//       the ghost's pads or played alone.
//   --vs-fuzz P:SEED            pseudo-random play for player P from its start.
//   --vs-delay P:N[:FROM]       player P's pads come N frames late: nothing
//       for N frames, then the ghost's (or scripted) pads from the first (or
//       from pad FROM: a run played again from where its clock started,
//       after a trip into the bonus stage, say).
//   --vs-poke P:FRAME:ADDR:VALUE   a byte of player P's 68K work RAM (hex
//       ADDR and VALUE) written before that frame of its race (counted from
//       its start): a bonus ring put on the player, say (issue #203; as
//       tests/CMakeLists.txt's bonus_stage_from_a_level does with --poke).
//       Each player's trips into the bonus stage and back are printed, and
//       how often anything was drawn for or over a player while it was there.
//
// Local (default): all games in this process, one frame each per frame, as the
// app's split screen runs them. Each draws the others as ghosts.
//   --vs-together               each game on a thread of its own, as in the app
//                               (online: each of a device's games)
//   --vs-layout stacked|side    the composed picture (default stacked)
//   --vs-shot FRAME:PNG         the split screen after that race frame
//   --vs-log N                  where both are every N frames
//
// Online:
//   --vs-loopback MS:MS:PCT     every player in this process, each device with
//       only its own players' games and the others' as ghosts from what the
//       link carried, over the simulated network (net/loopback.h), simulated
//       time. Every ghost frame drawn is checked against that player's game.
//   --vs-devices 2+1+1          who is on which device there (each on their own
//                               without it)
//   --vs-host PORT / --vs-join ADDRESS   one device, over real UDP, real time.
//   --vs-here N                 with N players (1 without)
//   --vs-first P                the options for player P and on are theirs (the
//                               host's 1, the others' 2 without); their numbers
//                               in the race go by the order of joining
//   --vs-wait N                 ready once N players are in the lobby (one more
//                               than are here without)
//   --vs-timeout S              give up after S seconds (default 120)
//   --vs-leave P:FRAME          player P's device leaves at that frame (says goodbye)
//   --vs-cut P:FRAME            it goes silent at that frame (a cable cut)
//   --vs-threaded               the ghosts on threads of their own, as in the app
//
// The rules and what the players do about them (docs/VS_RACE.md), each with
// an optional race number (2/300: frame 300 of the second race; 1 without):
//   --vs-rules pause=0,end=first|both|after,bosses=0,rings=1
//   --vs-name P:NAME            drawn over their characters (--vs-shot)
//   --vs-hold P:FRAME:N         player P holds the race's pause from that
//       frame of theirs, for N frames' time
//   --vs-surrender P:FRAME[:N]  player P gives up at that frame (N frames'
//       time into a pause that holds the race there)
//   --vs-races N                N races one after the other, on the same
//       connection online
//   --vs-next PLACE:LEVEL:TIME[:RULES]  the host's stage (and rules) for the
//       races after the first
//   --vs-leave-between P / --vs-cut-between P   player P's device, after the
//       first race, waiting for the next one
//   --vs-cut P:FRAME:N          goes silent N frames' time after that frame
//       came (so in the middle of a pause)
//
// Common: --rom, --frames (race frames at most, default 6000), --wide N,
// --vs-after N (on one screen: frames to go on after the result, default 300), --interp.
#include "frontend/vs_race_headless.h"

#include "frontend/ghost.h"
#include "frontend/vs_crew.h"
#include "frontend/vs_race.h"
#include "game/recomp_dispatch.h"
#include "input/input.h"
#include "net/loopback.h"
#include "net/machine_game.h"
#include "net/udp_socket.h"
#include "net/vs_link.h"
#include "renderer/game_font.h"
#include "renderer/image_io.h"
#include "runtime/patches.h"
#include "runtime/save_state.h"
#include "runtime/sprite_record.h"
#include "runtime/system.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace chaotix {

namespace {

std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> out;
    size_t at = 0;
    for (;;) {
        const size_t n = s.find(c, at);
        out.push_back(s.substr(at, n == std::string::npos ? std::string::npos : n - at));
        if (n == std::string::npos) break;
        at = n + 1;
    }
    return out;
}

struct Press {
    uint32_t race = 1, frame = 0, duration = 4;
    uint16_t buttons = 0;
};

struct Poke {
    uint32_t race = 1, frame = 0;
    uint16_t addr = 0;
    uint8_t value = 0;
};

struct PlayerOptions {
    vs_race::Team team;
    std::string ghost_path;
    std::vector<Press> presses;
    std::vector<Poke> pokes;
    uint32_t fuzz = 0;     // 0: none
    uint32_t delay = 0, delay_from = 0;
    // --vs-pause P:FRAME:N: the game's own pause, Start at FRAME and again
    // N frames later, the pads after it the ones that would have come at
    // FRAME (the run goes on where it was, N frames later).
    int64_t pause_at = -1;
    uint32_t pause_len = 0;
    int64_t leave_at = -1, cut_at = -1;
    uint32_t cut_after = 0;
    // The race's own pause and giving up, by race.
    struct Hold {
        uint32_t race = 1, frame = 0, ticks = 0;
        bool done = false;
        uint32_t left = 0;
    };
    std::vector<Hold> holds;
    struct GiveUp {
        uint32_t race = 1, frame = 0, ticks = 0;
    };
    std::vector<GiveUp> surrenders;
    bool leave_between = false, cut_between = false;
    std::string name;
};

struct Options {
    std::string rom;
    uint32_t frames = 6000;
    uint32_t after = 300;
    bool stage_set = false;
    uint64_t stage_frame = 300;
    stage_select::Request stage;
    PlayerOptions p[kVsMaxPlayers];
    int teams = 0;                 // --vs-race's
    int here = 1, first = 0, wait = 0;
    std::vector<int> devices;
    bool together = false;
    vs_race::Layout layout = vs_race::Layout::Stacked;
    std::map<uint32_t, std::string> shots;
    uint32_t log_every = 0;
    bool loopback = false;
    double latency = 0, jitter = 0, loss = 0;
    int host_port = -1;
    std::string join;
    bool threaded = false;
    int wide = 0;
    bool interp = false;
    double timeout_s = 120;
    vs_race::Rules rules, next_rules;
    stage_select::Request next_stage;
    bool next_set = false;
    uint32_t races = 1;
};

// "2/300" is frame 300 of the second race, "300" of the first.
uint32_t race_frame(const std::string& s, uint32_t& race) {
    const size_t slash = s.find('/');
    race = slash == std::string::npos ? 1 : uint32_t(std::atoi(s.substr(0, slash).c_str()));
    return uint32_t(std::strtoul(s.c_str() + (slash == std::string::npos ? 0 : slash + 1), nullptr, 10));
}

bool parse_rules(const std::string& s, vs_race::Rules& r) {
    for (const std::string& kv : split(s, ',')) {
        const size_t eq = kv.find('=');
        const std::string k = kv.substr(0, eq), v = eq == std::string::npos ? "" : kv.substr(eq + 1);
        if (k == "pause") r.pause = v == "1";
        else if (k == "bosses") r.bosses = v == "1";
        else if (k == "rings") r.ringless_loses = v == "1";
        else if (k == "end") r.end = v == "first"  ? vs_race::EndRule::FirstFinishes
                                   : v == "both" ? vs_race::EndRule::BothFinish
                                                 : vs_race::EndRule::AfterFirst;
        else if (!k.empty()) return false;
    }
    return true;
}

// Pseudo-random play (as netplay's): held directions, tapped buttons, never
// Start or Mode.
class FuzzPad {
public:
    explicit FuzzPad(uint32_t seed) : s_(seed * 2654435761u + 12345u) {}
    uint16_t next() {
        static const uint16_t dirs[] = {PAD_RIGHT, PAD_RIGHT, PAD_RIGHT, PAD_LEFT, PAD_DOWN, PAD_UP, 0, PAD_RIGHT | PAD_DOWN};
        static const uint16_t acts[] = {PAD_A, PAD_B, PAD_C, PAD_C, 0, 0, PAD_C, PAD_B, 0};
        if (dir_left_ <= 0) {
            dir_ = dirs[rnd() % 8];
            dir_left_ = int(20 + rnd() % 90);
        }
        if (act_left_ <= 0 && gap_left_ <= 0) {
            act_ = acts[rnd() % 9];
            act_left_ = int(1 + rnd() % 25);
            gap_left_ = int(10 + rnd() % 30);
        }
        const uint16_t pad = uint16_t(dir_ | (act_left_ > 0 ? act_ : 0));
        --dir_left_;
        if (act_left_ > 0) --act_left_;
        else --gap_left_;
        return pad;
    }

private:
    uint32_t rnd() {
        s_ = s_ * 1664525u + 1013904223u;
        return s_ >> 8;
    }
    uint32_t s_;
    uint16_t dir_ = 0, act_ = 0;
    int dir_left_ = 0, act_left_ = 0, gap_left_ = 0;
};

// What the ghost of a frame looks like, to compare a ghost played from what
// the link carried with the game it came from.
struct Look {
    bool visible = false;
    int x = 0, y = 0, w = 0, h = 0, cam_x = 0, cam_y = 0;
    uint64_t px = 0;
    static Look of(const ghost::Frame& f) {
        Look l;
        l.visible = f.visible;
        if (!f.visible) return l;
        l.x = f.x, l.y = f.y, l.w = f.w, l.h = f.h, l.cam_x = f.cam_x, l.cam_y = f.cam_y;
        uint64_t h = 1469598103934665603ull;
        for (uint32_t p : f.px) h = (h ^ p) * 1099511628211ull;
        l.px = h;
        return l;
    }
    bool operator==(const Look& o) const {
        return visible == o.visible && (!visible || (x == o.x && y == o.y && w == o.w && h == o.h &&
                                                     cam_x == o.cam_x && cam_y == o.cam_y && px == o.px));
    }
};

// One player and their game.
struct Side {
    int index = 0;                     // in the race, from 0
    std::string name;                  // "player 1"
    PlayerOptions opt;
    std::unique_ptr<Machine> m;
    stage_select::Request request;
    vs_race::Follower follow;
    vs_race::Characters chars;
    bool from_ghost = false;
    ghost::Ghost g;
    size_t next_setting = 0;
    FuzzPad fuzz{1};
    int kick = -1;
    uint32_t race = 1;                 // which race this side is in
    vs_race::Rules rules;
    std::vector<uint8_t> at_title;     // its game before the first race
    uint32_t at_frame_ticks = 0;       // frames' time since the last frame ran
    uint64_t frozen_ticks = 0;         // and how many it stood still in all
    uint32_t surrendered_at = 0;
    bool surrendered = false;
    uint32_t cut_ticks = 0;
    uint16_t pad = 0;                  // of the frame being run
    bool started_before = false;
    // Timing.
    double ms = 0, ms_total = 0, ms_worst = 0;
    uint64_t timed_frames = 0;
    // Its picture with the others drawn over it, and how that went.
    std::vector<uint32_t> pic;
    uint64_t ghost_frames = 0, ghost_pixels = 0, ghost_at_own = 0;
    std::vector<uint8_t> start;
    std::vector<Look> looks;           // its own characters by race frame (what its ghosts should show)
    // The bonus stage: trips into it, and anything drawn while there (its
    // characters captured for the others, or others drawn over its picture),
    // which must be nothing; and how often it was drawn in another's picture
    // once it was back (the race went on for it, and so do its ghosts).
    bool was_away = false;
    uint32_t trips = 0, back = 0;
    uint64_t away_captured = 0, away_drawn_over = 0, drawn_after_trip = 0;
};

bool make_machine(const Options& o, Side& s) {
    s.m = std::make_unique<Machine>();
    std::string err;
    if (!s.m->load_rom(o.rom, &err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return false;
    }
    s.m->reset();
    install_recompiled_code(*s.m, !o.interp);
    s.m->sprites = std::make_shared<SpriteRecorder>();
    s.m->wide_enabled = o.wide > 0;
    s.m->wide_extra = o.wide;
    return true;
}

bool load_ghost_side(Side& s) {
    std::vector<uint8_t> bytes;
    std::string why;
    if (!savestate::read_file(s.opt.ghost_path, bytes) || !ghost::decode(bytes, s.g, &why)) {
        std::fprintf(stderr, "vs: %s: %s\n", s.opt.ghost_path.c_str(), why.empty() ? "cannot read it" : why.c_str());
        return false;
    }
    if (!savestate::load(*s.m, s.g.start, &why)) {
        std::fprintf(stderr, "vs: %s: %s\n", s.opt.ghost_path.c_str(), why.c_str());
        return false;
    }
    s.from_ghost = true;
    s.request = s.g.request;
    s.opt.team.player = s.g.request.player;
    s.opt.team.combi = s.g.request.combi;
    return true;
}

// Whether player s holds the pause now (--vs-hold), asked once a frame's time.
bool holding(Side& s) {
    bool on = false;
    for (PlayerOptions::Hold& h : s.opt.holds) {
        if (h.race != s.race || h.done || !s.follow.started() || s.follow.frames() < h.frame) continue;
        if (h.left == 0) h.left = h.ticks;
        on = true;
        if (--h.left == 0) h.done = true;
    }
    return on;
}

// And whether they give up now (--vs-surrender).
void maybe_surrender(Side& s) {
    if (s.surrendered || !s.follow.started() || s.follow.goal()) return;
    for (const PlayerOptions::GiveUp& g : s.opt.surrenders)
        if (g.race == s.race && s.follow.frames() >= g.frame && s.at_frame_ticks >= g.ticks) {
            s.surrendered = true;
            s.surrendered_at = s.follow.frames();
            std::printf("vs: %s surrenders at race frame %u of race %u\n", s.name.c_str(), s.surrendered_at, s.race);
        }
}

// How this side lost without the goal, if it did.
vs_race::Race::Loss loss_of(const Side& s, uint32_t& frame) {
    const bool hit = s.rules.ringless_loses && s.follow.ringless();
    if (hit && (!s.surrendered || s.follow.ringless_frame() <= s.surrendered_at)) {
        frame = s.follow.ringless_frame();
        return vs_race::Race::Loss::NoRings;
    }
    frame = s.surrendered ? s.surrendered_at : 0;
    return s.surrendered ? vs_race::Race::Loss::Surrender : vs_race::Race::Loss::None;
}

// As the app: by the end rule, its ten seconds being --vs-after.
bool race_done(const vs_race::Race& race, const vs_race::Rules& rules, double since_ms, uint32_t after) {
    const bool waited = rules.end == vs_race::EndRule::AfterFirst && since_ms > double(after) * 1000 / 60;
    return race.finished(rules, uint64_t(waited ? std::max(since_ms, 10001.0) : std::min(since_ms, 9999.0)));
}

// The pads of the frame about to run.
uint16_t pads_for(Side& s) {
    if (!s.follow.started()) {
        // On the way to the stage: Start tapped until it is taken (as the
        // app does, and netplay's headless run).
        uint16_t b = 0;
        if (s.kick >= 0) {
            if (!s.m->stage_pending) s.kick = -1;
            else {
                if (s.kick % 24 < 6) b |= PAD_START;
                ++s.kick;
            }
        }
        return b;
    }
    uint32_t f = s.follow.frames();
    if (s.opt.pause_at >= 0 && f >= uint32_t(s.opt.pause_at)) {
        const uint32_t into = f - uint32_t(s.opt.pause_at);
        if (into < s.opt.pause_len) return (into < 2 || into + 2 >= s.opt.pause_len) ? PAD_START : 0;
        f -= s.opt.pause_len;
    }
    if (f < s.opt.delay) return 0;
    const uint32_t i = f - s.opt.delay + s.opt.delay_from;
    uint16_t b = 0;
    if (s.from_ghost) {
        while (s.next_setting < s.g.settings.size() && s.g.settings[s.next_setting].frame <= i)
            s.g.settings[s.next_setting++].settings.apply(*s.m);
        if (i < s.g.inputs.size()) b |= uint16_t(s.g.inputs[i]);
    }
    if (s.opt.fuzz) b |= s.fuzz.next();
    for (const Press& p : s.opt.presses)
        if (p.race == s.race && i >= p.frame && i < p.frame + p.duration) b |= p.buttons;
    return b;
}

// One frame of a game here: what goes in, the frame itself (each on a thread
// of its own with `crew`), and what came of it.
void before_frame(Side& s, net::VsLink* link) {
    s.pad = pads_for(s);
    s.m->input.pad[0] = s.pad;
    s.m->input.pad[1] = 0;
    s.started_before = s.follow.started();
    s.m->bosses_off = s.follow.active() && !s.rules.bosses;
    s.at_frame_ticks = 0;
    if (!s.started_before) return;
    if (link) link->push(s.index, s.pad, ghost::Settings::of(*s.m));
    // Before race frame frames() + 1 runs.
    for (const Poke& k : s.opt.pokes)
        if (k.race == s.race && k.frame == s.follow.frames() + 1) s.m->wram[k.addr] = k.value;
}

void the_frame(Side& s) {
    const auto t0 = std::chrono::steady_clock::now();
    s.m->run_frame();
    s.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void after_frame(Side& s) {
    s.m->audio_out.clear();
    s.m->music_events.clear();
    if (s.started_before) {
        s.ms_total += s.ms;
        s.ms_worst = std::max(s.ms_worst, s.ms);
        ++s.timed_frames;
    }
    s.follow.after_frame(*s.m);
    s.chars.after_frame(*s.m, s.follow.in_play());
    // What a picture shows is the capture from the frame before: drawn for
    // the others while there is a capture made in the bonus stage.
    if (s.was_away && s.follow.away() && s.chars.shown().visible) ++s.away_captured;
    if (s.follow.away() != s.was_away) {
        s.was_away = s.follow.away();
        if (s.was_away) ++s.trips;
        else ++s.back;
        std::printf("vs: %s: %s at race frame %u\n", s.name.c_str(),
                    s.was_away ? "into the bonus stage" : "back in the level from the bonus stage", s.follow.frames());
    }
    if (!s.follow.started()) return;
    if (!s.started_before) s.start = savestate::save(*s.m, {}, 0, 0);
    // Once a frame: the count stands still when its level is over.
    if (s.looks.size() < size_t(s.follow.frames()) + 1) {
        s.looks.resize(size_t(s.follow.frames()) + 1);
        s.looks[s.follow.frames()] = Look::of(s.chars.shown());
    }
}

// Returns the time they all took together.
double run_frames(const std::vector<Side*>& sides, vs_race::Crew& crew, net::VsLink* link) {
    for (Side* s : sides) before_frame(*s, link);
    const auto t0 = std::chrono::steady_clock::now();
    if (crew.size()) {
        for (size_t i = 1; i < sides.size(); ++i) crew.run(int(i) - 1, [s = sides[i]] { the_frame(*s); });
        the_frame(*sides[0]);
        crew.wait();
    } else {
        for (Side* s : sides) the_frame(*s);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    for (Side* s : sides) after_frame(*s);
    return ms;
}

net::VsProgress progress_of(const Side& s) {
    net::VsProgress p;
    const vs_race::Follower& f = s.follow;
    p.started = f.started();
    p.frames = f.frames();
    p.goal = f.goal();
    p.goal_frame = f.goal_frame();
    p.timed = f.timed();
    p.time = f.time();
    p.out = f.out();
    p.out_frame = f.out_frame();
    p.loss = loss_of(s, p.loss_frame);
    return p;
}

void tell(vs_race::Race& race, const Side& s) {
    const net::VsProgress p = progress_of(s);
    if (!p.started) return;
    if (p.goal) race.goal(s.index, p.goal_frame);
    if (p.timed) race.time(s.index, p.time);
    if (p.out) race.out(s.index, p.out_frame);
    race.lost(s.index, p.loss, p.loss_frame);
    race.ran(s.index, p.frames);
}

// How the race stands, in one line: "PLAYER 2 WINS (DID NOT FINISH, 0'34"66)",
// with more than two players everyone's place as well.
std::string outcome(const vs_race::Race& race) {
    std::string s = race.headline() + " (";
    for (int p = 0; p < race.players(); ++p) s += (p ? ", " : "") + race.time_text(p);
    s += ")";
    if (race.players() > 2) {
        s += ", places";
        for (int p = 0; p < race.players(); ++p) s += " " + std::to_string(race.place(p));
    }
    return s;
}

// `sides` are the players whose games are here.
void report(const vs_race::Race& race, const std::vector<Side*>& sides) {
    for (const Side* s : sides)
        if (s->trips)
            std::printf("vs: %s: %u trip(s) into the bonus stage, %u back; drawn for the other while there on %llu "
                        "frames, the other drawn over it there on %llu; the other drew it on %llu frames after\n",
                        s->name.c_str(), s->trips, s->back, (unsigned long long)s->away_captured,
                        (unsigned long long)s->away_drawn_over, (unsigned long long)s->drawn_after_trip);
    for (const Side* s : sides) {
        const vs_race::Race::Player& pl = race.player(s->index);
        std::printf("vs: %s (%s): %s%s, %s\n", s->name.c_str(), vs_race::team_name(s->opt.team).c_str(),
                    pl.goal ? ("goal at frame " + std::to_string(pl.goal_frame)).c_str() : "no goal",
                    pl.left ? ", left" : pl.out ? ", out" : "", race.time_text(s->index).c_str());
    }
    if (race.players() > 2)
        for (const vs_race::Race::Standing& st : race.ranking())
            std::printf("vs: ranking: %s player %d, %s\n", vs_race::place_name(st.place).c_str(), st.player + 1,
                        race.time_text(st.player).c_str());
    std::printf("vs: result: %s\n", race.headline().c_str());
    std::fflush(stdout);
}

bool parse_player(const std::string& s, int& p) {
    p = std::atoi(s.c_str()) - 1;
    return p >= 0 && p < kVsMaxPlayers;
}

// ---- local ------------------------------------------------------------------

void write_shot(const Options& o, const std::vector<Side*>& sides, const std::string& path) {
    std::vector<const uint32_t*> pics;
    std::vector<int> w, h;
    for (const Side* s : sides) {
        pics.push_back(s->pic.data());
        w.push_back(s->m->fb_width);
        h.push_back(s->m->fb_height);
    }
    std::vector<uint32_t> out;
    int ow = 0, oh = 0;
    if (sides.size() == 2) vs_race::join(o.layout, pics.data(), w.data(), h.data(), 4, out, ow, oh);
    else vs_race::join(pics, w, h, 4, out, ow, oh);
    const bool ok = write_png(path, out.data(), ow, oh, ow);
    std::printf("vs: split screen %dx%d (%s) -> %s%s\n", ow, oh,
                sides.size() == 2 ? vs_race::layout_name(o.layout) : "2 X 2", path.c_str(), ok ? "" : " (could not write it)");
}

// Everyone's names into player `me`'s picture, as the app has them.
void draw_names(Side& me, const std::vector<Side*>& sides) {
    bool named = false;
    for (const Side* s : sides) named |= !s->opt.name.empty();
    if (!named) return;
    static GameFont font;
    if (font.empty()) build_game_font(me.m->rom.data, font, nullptr);
    int cx = 0, cy = 0;
    me.chars.camera(cx, cy);
    ghost::Placed taken[kVsMaxPlayers];
    size_t n = 0;
    auto draw = [&](const Side& s) {
        taken[n] = vs_race::draw_name(me.pic.data(), me.m->fb_width, me.m->fb_height, me.m->fb_extra, s.chars.shown(), cx,
                                      cy, s.opt.name, font, taken, n);
        ++n;
    };
    draw(me);
    for (const Side* s : sides)
        if (s != &me) draw(*s);
}

int run_local(const Options& o, const std::vector<Side*>& sides) {
    // (One race: a rematch on one screen is the same thing started again.)
    const int n = int(sides.size());
    vs_race::Race race;
    race.begin(n);
    vs_race::Pause pause;
    vs_race::Crew crew;
    if (o.together) crew.start(n - 1);
    for (Side* s : sides) s->rules = o.rules;
    // All start together: from power-on to the request (the same game), or
    // from their ghosts' starts.
    for (Side* s : sides) {
        if (!s->from_ghost) continue;
        s->follow.begin(s->request);
        s->follow.after_frame(*s->m);   // the start state is the end of the frame the stage was taken on
        s->chars.after_frame(*s->m, false);
    }
    Side& a = *sides[0];
    auto least = [&] {
        uint32_t f = UINT32_MAX;
        for (const Side* s : sides) f = std::min(f, s->follow.frames());
        return f;
    };
    uint64_t frame = 0;
    uint64_t decided_at = 0;
    double all_total = 0, all_worst = 0;
    uint64_t all_frames = 0, all_slow = 0;
    for (;;) {
        for (Side* s : sides) {
            if (!s->from_ghost && o.stage_set && frame == o.stage_frame) {
                s->m->stage_request = s->request;
                s->m->stage_pending = true;
                s->kick = 0;
                s->follow.begin(s->request);
            }
        }
        for (int p = 0; p < n; ++p) {
            pause.hold(p, holding(*sides[size_t(p)]), o.rules);
            maybe_surrender(*sides[size_t(p)]);
        }
        if (pause.frozen()) {
            // No game runs; only time goes by.
            if (!a.frozen_ticks || a.at_frame_ticks == 0)
                std::printf("vs: paused by player %d at race frame %u\n", pause.by() + 1, a.follow.frames());
            for (Side* s : sides) ++s->frozen_ticks, ++s->at_frame_ticks;
            for (Side* s : sides) tell(race, *s);
            if (race.decided() && !decided_at) {
                decided_at = frame;
                std::printf("vs: decided at race frame %u: %s\n", a.follow.frames(), race.headline().c_str());
                break;
            }
            continue;
        }
        const double ms = run_frames(sides, crew, nullptr);
        if (least() > 0) {
            all_total += ms;
            all_worst = std::max(all_worst, ms);
            ++all_frames;
            if (ms > 1000.0 / 60.0) ++all_slow;
        }
        ++frame;
        for (Side* s : sides) tell(race, *s);
        // Each picture with the others drawn into it.
        for (Side* sp : sides) {
            Side& me = *sp;
            if (!me.follow.in_play()) {
                // As the app: the others are drawn while this player's level
                // is in play (vs_picture), not over the bonus stage.
                me.pic.assign(me.m->framebuffer, me.m->framebuffer + size_t(kScreenWidth) * size_t(kScreenHeight));
                continue;
            }
            std::vector<uint32_t> scratch;
            std::vector<const ghost::Frame*> others;
            // Where its own characters are: a ghost in the same place is one
            // that is exactly where the other player is level with it (as a
            // race of same runs has it, every frame).
            const ghost::Placed own = vs_race::compose(*me.m, me.chars, me.chars.shown(), scratch);
            for (Side* other : sides) {
                if (other == sp) continue;
                others.push_back(&other->chars.shown());
                const ghost::Placed at = vs_race::compose(*me.m, me.chars, other->chars.shown(), scratch);
                if (!at.pixels) continue;
                if (me.follow.away()) ++me.away_drawn_over;
                if (other->back) ++other->drawn_after_trip;
                ++me.ghost_frames;
                me.ghost_pixels += uint64_t(at.pixels);
                if (own.pixels && own.x == at.x && own.y == at.y && own.w == at.w && own.h == at.h) ++me.ghost_at_own;
            }
            vs_race::compose(*me.m, me.chars, others, me.pic);
            draw_names(me, sides);
        }
        const uint32_t rf = least();
        if (o.log_every && a.follow.started() && rf % o.log_every == 0) {
            std::printf("vs: frame %u:", rf);
            for (const Side* s : sides)
                std::printf("%s %s at %d,%d%s", s == &a ? "" : ",", s->name.c_str(), patches::camera_x(*s->m),
                            patches::camera_y(*s->m), s == &a ? " (camera)" : "");
            std::printf("\n");
        }
        for (auto it = o.shots.begin(); it != o.shots.end(); ++it)
            if (a.follow.started() && rf == it->first && a.follow.frames() == rf) write_shot(o, sides, it->second);
        if (race.decided() && !decided_at) {
            decided_at = frame;
            std::printf("vs: decided at race frame %u: %s\n", rf, race.headline().c_str());
        }
        if (decided_at && race_done(race, o.rules, double(frame - decided_at) * 1000 / 60, o.after)) break;
        if (rf >= o.frames && (a.follow.started() || frame > o.stage_frame + o.frames)) break;
    }
    const char* all = n == 2 ? "both games" : "all games";
    report(race, sides);
    if (a.frozen_ticks) std::printf("vs: %s stood still for %llu frames\n", all, (unsigned long long)a.frozen_ticks);
    uint32_t last = 0;
    for (const Side* s : sides) last = std::max(last, s->follow.frames());
    std::printf("vs: ended at frame %u\n", last);
    for (Side* s : sides)
        std::printf("vs: %s's picture: the other player%s drawn on %llu frames (%llu pixels), at its own place on %llu "
                    "of them\n",
                    s->name.c_str(), n == 2 ? "" : "s", (unsigned long long)s->ghost_frames,
                    (unsigned long long)s->ghost_pixels, (unsigned long long)s->ghost_at_own);
    for (Side* s : sides)
        std::printf("vs: %s's game: %.3f ms a frame on average, %.3f worst (%llu frames)\n", s->name.c_str(),
                    s->timed_frames ? s->ms_total / double(s->timed_frames) : 0.0, s->ms_worst,
                    (unsigned long long)s->timed_frames);
    std::printf("vs: %s: %.3f ms a frame on average, %.3f worst, over a frame's time on %llu (%llu frames, %s, %s)\n", all,
                all_frames ? all_total / double(all_frames) : 0.0, all_worst, (unsigned long long)all_slow,
                (unsigned long long)all_frames, o.interp ? "interpreters" : "the recompiled code",
                o.together ? "each on a thread" : "in turn");
    // --vs-shot 0:PNG: the split screen as the run ended.
    if (auto it = o.shots.find(0); it != o.shots.end()) write_shot(o, sides, it->second);
    return 0;
}

// ---- online -----------------------------------------------------------------

net::Identity identity_of(Machine& m) {
    net::MachineGame g(m);
    return g.identity();
}

// A device of an online race: the link, its own players' games, and everyone
// else's as ghosts.
struct Device {
    std::string name;                 // "player 1", "players 1 and 2"
    std::vector<Side*> sides;
    net::VsLink link;
    vs_race::Crew crew;
    struct Other {
        ghost::Player ghost;
        bool started = false, refused = false;
        uint64_t checked = 0, wrong = 0, held = 0, lag_max = 0, frames = 0, fed = 0;
    };
    Other others[kVsMaxPlayers];
    bool silent = false, left = false;
    uint16_t race = 0;                // the one begun here
    bool racing = false;              // and not yet put away
    uint32_t over = 0;                // how many are
    bool told = false;                // decided, and said so
    std::string results;
    double ms_total = 0, ms_worst = 0;
    uint64_t passes = 0, slow = 0;

    bool gone() const { return silent || left; }
};

void name_device(Device& d) {
    d.name = d.sides.size() > 1 ? "players" : "player";
    for (size_t i = 0; i < d.sides.size(); ++i)
        d.name += (i == 0 ? " " : i + 1 == d.sides.size() ? " and " : ", ") + std::to_string(d.sides[i]->index + 1);
}

// Player p as device `d` speaks of them.
std::string whose(const Device& d, int p) {
    return d.link.racers().size() == 2 ? "the other player" : "player " + std::to_string(p + 1);
}

std::vector<net::VsEntry> entries(const Device& d) {
    std::vector<net::VsEntry> out;
    for (const Side* s : d.sides)
        out.push_back({net::VsTeam{uint16_t(s->opt.team.player), uint16_t(s->opt.team.combi)}, s->opt.name});
    return out;
}

// The race is on: to the stage (or from the ghosts' starts).
void begin_race(Device& d) {
    const net::VsLink& l = d.link;
    d.race = l.race_number();
    d.racing = true;
    d.told = false;
    size_t k = 0;
    std::string against;
    for (int p = 0; p < int(l.racers().size()); ++p) {
        if (l.local(p) && k < d.sides.size()) d.sides[k++]->index = p;
        else against += (against.empty() ? "" : ", ") + l.racers()[size_t(p)].entry.name;
    }
    for (Side* s : d.sides) s->name = "player " + std::to_string(s->index + 1);
    name_device(d);
    const vs_race::Rules& r = l.rules();
    std::printf("vs: %s: race %u on place %u level %u, rules %s%s%s%s, against \"%s\"\n", d.name.c_str(), unsigned(d.race),
                unsigned(l.stage().place), unsigned(l.stage().level), vs_race::end_rule_key(r.end),
                r.pause ? "" : ", no pausing", r.bosses ? "" : ", no bosses", r.ringless_loses ? ", lost without rings" : "",
                against.c_str());
    for (Side* sp : d.sides) {
        Side& s = *sp;
        s.request = vs_race::request(l.stage(), s.opt.team);
        s.race = d.race;
        s.rules = r;
        if (s.from_ghost) {
            s.request = s.g.request;
            s.follow.begin(s.request);
            s.follow.after_frame(*s.m);
            s.chars.after_frame(*s.m, false);
            s.start = savestate::save(*s.m, {}, 0, 0);
        } else {
            s.m->stage_request = s.request;
            s.m->stage_pending = true;
            s.kick = 0;
            s.follow.begin(s.request);
        }
    }
}

// The others' games as they come, after a frame's time.
void follow_link(const Options& o, Device& d) {
    const uint32_t frames = d.sides[0]->follow.frames();
    for (int p = 0; p < int(d.link.racers().size()); ++p) {
        if (d.link.local(p)) continue;
        Device::Other& other = d.others[p];
        ghost::Settings first;
        if (!other.started && !other.refused && d.link.start_ready(p) && d.link.first_settings(p, first)) {
            ghost::Ghost g;
            g.start = d.link.start(p);
            const net::VsTeam t = d.link.racers()[size_t(p)].entry.team;
            // (The stage the games here are in: a recorded run is in its own,
            // whatever the race is on.)
            g.request = vs_race::request(d.sides[0]->request, vs_race::Team{t.player, t.combi});
            g.settings.push_back({0, first});
            // The player's --vs-poke: their game is the one poked.
            for (const Poke& k : o.p[p].pokes)
                if (k.race == d.race) g.pokes.push_back({k.frame, k.addr, k.value});
            std::string why;
            if (other.ghost.start_live(d.sides[0]->m->rom, std::move(g), o.threaded, &why)) {
                other.started = true;
                // In step with this device's frames: as many asked as run.
                for (uint32_t i = 0; i < frames; ++i) other.ghost.advance();
                std::printf("vs: %s: %s's start state arrived (%zu bytes) at frame %u\n", d.name.c_str(),
                            whose(d, p).c_str(), d.link.start(p).size(), frames);
            } else {
                other.refused = true;
                std::printf("vs: %s: %s's start state does not load: %s\n", d.name.c_str(), whose(d, p).c_str(), why.c_str());
            }
        }
        if (other.started) {
            std::vector<uint32_t> pads;
            std::vector<ghost::SettingsChange> changes;
            d.link.take(p, pads, changes);
            if (!pads.empty() || !changes.empty()) other.ghost.feed(pads, changes);
            other.fed += pads.size();
        }
    }
}

// The others' ghosts as this device sees them now, checked against their own
// games where those are in this process (`all`: everyone by number).
void check_ghosts(Device& d, const std::vector<Side*>& all) {
    const uint32_t now_frame = d.sides[0]->follow.frames();
    for (int p = 0; p < int(d.link.racers().size()); ++p) {
        Device::Other& other = d.others[p];
        if (!other.started) continue;
        Side* owner = size_t(p) < all.size() ? all[size_t(p)] : nullptr;
        // (A side whose race is put away has no frames to compare with.)
        if (owner && (owner->race != d.race || owner->looks.empty())) continue;
        ghost::Frame f;
        other.ghost.latest(f, 0);
        const uint64_t lag = now_frame > f.index ? now_frame - f.index : 0;
        other.lag_max = std::max(other.lag_max, lag);
        if (lag) ++other.held;
        if (owner && f.index > 0 && f.index < owner->looks.size()) {
            ++other.checked;
            // Past the end of its run the ghost keeps its last frame's number
            // and shows nothing, as the game itself has nothing to draw by then.
            const Look expected = other.ghost.status().frames > f.index ? Look{} : owner->looks[f.index];
            if (!(Look::of(f) == expected)) {
                if (other.wrong < 5)
                    std::printf("vs: %s: the ghost's frame %llu differs from %s's game\n", d.name.c_str(),
                                (unsigned long long)f.index, whose(d, p).c_str());
                ++other.wrong;
            }
        }
        // As the app: drawn over a player's level while it is in play (not
        // over the bonus stage).
        if (!f.visible) continue;
        for (Side* s : d.sides) {
            if (!s->follow.in_play()) continue;
            if (!vs_race::compose(*s->m, s->chars, f, s->pic).pixels) continue;
            ++other.frames;
            if (owner && owner->back) ++owner->drawn_after_trip;
        }
    }
}

// This device's race is over: its games go back to where they were before the
// first, the link still up.
bool put_away(const Options& o, Device& d) {
    for (Device::Other& other : d.others) {
        other.ghost.stop();
        other.started = other.refused = false;
    }
    d.racing = false;
    for (Side* s : d.sides) {
        s->start.clear();
        s->looks.clear();
        s->follow.cancel();
        s->chars.reset();
        s->surrendered = false;
        s->at_frame_ticks = 0;
        s->kick = -1;
        s->next_setting = 0;
        s->was_away = false;
        std::string why;
        if (!savestate::load(*s->m, s->at_title, &why)) {
            std::printf("vs: %s: %s\n", s->name.c_str(), why.c_str());
            return false;
        }
    }
    if (d.link.is_host() && o.next_set) d.link.offer(o.next_stage, o.next_rules);
    return true;
}

// In the lobby, once a frame's time: ready when `wait` players are there
// (between races: at once), unless this device goes now.
void in_lobby(Device& d, int wait, uint32_t now) {
    if (d.over)
        for (const Side* s : d.sides) {
            if (s->opt.leave_between) {
                std::printf("vs: %s leaves between races\n", d.name.c_str());
                d.link.leave(now);
                d.left = true;
                return;
            }
            if (s->opt.cut_between) {
                std::printf("vs: %s goes silent between races\n", d.name.c_str());
                d.silent = true;
                return;
            }
        }
    if (!d.link.is_ready() && !d.link.waiting_for_race() && (d.over || d.link.players_here() >= wait))
        d.link.ready(true, entries(d));
}

// A frame's time of one device: its games, its link. False on an error.
bool device_tick(const Options& o, Device& d, int wait, uint32_t now) {
    if (d.gone()) return true;
    using Phase = net::VsLink::Phase;
    if (d.link.phase() == Phase::Racing && d.link.race_number() != d.race) begin_race(d);
    if (d.racing) {
        // Anybody's pause holds these games too.
        bool mine[kVsMaxPlayers] = {};
        int by = -1;
        for (Side* s : d.sides)
            if (holding(*s) && s->rules.pause) {
                mine[s->index] = true;
                if (by < 0) by = s->index;
            }
        const bool here = by >= 0;
        if (!here && d.link.rules().pause && d.link.phase() == Phase::Racing)
            for (int p = 0; p < int(d.link.racers().size()) && by < 0; ++p)
                if (!d.link.local(p) && d.link.progress(p).pausing && !d.link.progress(p).left) by = p;
        if (by >= 0) {
            if (d.sides[0]->at_frame_ticks == 0)
                std::printf("vs: %s: paused by %s at race frame %u\n", d.name.c_str(),
                            here ? "this side"
                            : d.link.racers().size() == 2 ? "the other side" : whose(d, by).c_str(),
                            d.sides[0]->follow.frames());
            for (Side* s : d.sides) ++s->frozen_ticks, ++s->at_frame_ticks;
        } else {
            const bool started = d.sides[0]->follow.started();
            const double ms = run_frames(d.sides, d.crew, &d.link);
            if (started) {
                d.ms_total += ms;
                d.ms_worst = std::max(d.ms_worst, ms);
                ++d.passes;
                if (ms > 1000.0 / 60.0) ++d.slow;
                for (Device::Other& other : d.others)
                    if (other.started) other.ghost.advance();
            }
        }
        for (Side* s : d.sides) {
            maybe_surrender(*s);
            if (!s->start.empty()) d.link.set_start(s->index, s->start);
            net::VsProgress g = progress_of(*s);
            g.pausing = mine[s->index];
            d.link.set_progress(s->index, g);
        }
        follow_link(o, d);
    }
    d.link.update(now);
    for (const std::string& n : d.link.take_news()) std::printf("vs: %s: link: %s\n", d.name.c_str(), n.c_str());
    if (!d.racing) {
        if (d.link.phase() == Phase::Lobby) in_lobby(d, wait, now);
        return true;
    }
    const vs_race::Race& race = d.link.race();
    if (race.decided() && !d.told) {
        d.told = true;
        std::printf("vs: %s: decided at %.1f s: %s\n", d.name.c_str(), double(now) / 1000.0, race.headline().c_str());
    }
    if (d.link.over()) {
        ++d.over;
        const std::string how = d.link.called_off() ? "CALLED OFF, THE HOST LEFT" : outcome(race);
        d.results += "race " + std::to_string(d.race) + ": " + how + "; ";
        std::printf("vs: %s: race %u over at frame %u: %s\n", d.name.c_str(), unsigned(d.race),
                    d.sides[0]->follow.frames(), how.c_str());
        std::fflush(stdout);
        if (d.over < o.races) return put_away(o, d);
        d.racing = false;
        return true;
    }
    for (Side* s : d.sides) {
        if (!s->follow.started()) continue;
        const int64_t f = int64_t(s->follow.frames());
        if (s->opt.leave_at >= 0 && f >= s->opt.leave_at && d.link.phase() == Phase::Racing) {
            std::printf("vs: %s leaves the race at frame %lld\n", d.name.c_str(), (long long)f);
            d.link.leave(now);
            d.left = true;
            break;
        }
        if (s->opt.cut_at >= 0 && f >= s->opt.cut_at && s->cut_ticks++ >= s->opt.cut_after) {
            std::printf("vs: %s goes silent at frame %lld\n", d.name.c_str(), (long long)f);
            d.silent = true;
            break;
        }
    }
    return true;
}

void report_online(Device& d) {
    for (int p = 0; p < int(d.link.racers().size()); ++p) {
        if (d.link.local(p)) continue;
        const Device::Other& other = d.others[p];
        std::printf("vs: %s: link %s%s%s, ping %d ms; %s's ghost: %s, %llu frames fed, drawn on %llu "
                    "frames, behind on %llu of them (at most %llu frames)%s\n",
                    d.name.c_str(), net::vs_phase_name(d.link.phase()), d.link.end_reason().empty() ? "" : " - ",
                    d.link.end_reason().c_str(), d.link.ping_ms(), whose(d, p).c_str(),
                    other.fed ? "played" : "never started", (unsigned long long)other.fed, (unsigned long long)other.frames,
                    (unsigned long long)other.held, (unsigned long long)other.lag_max,
                    other.checked ? (", " + std::to_string(other.checked) + " frames checked against the other's game, " +
                                     std::to_string(other.wrong) + " different")
                                        .c_str()
                                  : "");
    }
    if (d.passes)
        std::printf("vs: %s: %zu game(s) here, %.3f ms a frame on average together, %.3f worst, over a frame's time on %llu "
                    "of %llu\n",
                    d.name.c_str(), d.sides.size(), d.ms_total / double(d.passes), d.ms_worst, (unsigned long long)d.slow,
                    (unsigned long long)d.passes);
}

int run_loopback(const Options& o, const std::vector<Side*>& all) {
    // The players in their devices, each with a referee of its own, as so
    // many programs have: they must come to the same result.
    std::vector<int> split_up = o.devices;
    if (split_up.empty()) split_up.assign(all.size(), 1);
    const size_t n = split_up.size();
    std::vector<std::unique_ptr<Device>> devices;
    size_t at = 0;
    for (int players : split_up) {
        devices.push_back(std::make_unique<Device>());
        for (int i = 0; i < players; ++i) devices.back()->sides.push_back(all[at++]);
        name_device(*devices.back());
        if (o.together) devices.back()->crew.start(players - 1);
    }
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = o.latency;
    c.jitter_ms = o.jitter;
    c.loss = o.loss / 100.0;
    net::LoopbackNetwork network(c, 1);
    // All run on to the title (or are at their ghosts' starts) first.
    vs_race::Crew none;
    if (!all[0]->from_ghost)
        for (uint64_t f = 0; f < o.stage_frame; ++f) run_frames(all, none, nullptr);
    for (Side* s : all) s->at_title = savestate::save(*s->m, {}, 0, 0);
    const stage_select::Request stage = all[0]->from_ghost ? all[0]->g.request : o.stage;
    const net::VsLink::Options lo;
    devices[0]->link.host(network.make(0), identity_of(*all[0]->m), stage, entries(*devices[0]), int(all.size()), lo, 1, o.rules);
    size_t joined = 1;   // one after the other, so that the numbers are the order here
    double now = 1;
    std::vector<double> next(n);
    for (size_t k = 0; k < n; ++k) next[k] = 1 + 1000.0 / 60.0 * double(k) / double(n);
    const auto wall0 = std::chrono::steady_clock::now();
    auto finished = [&](const Device& d) {
        return d.gone() || d.over >= o.races || (d.link.phase() == net::VsLink::Phase::Ended && !d.racing);
    };
    while (now < o.timeout_s * 1000.0 * 20) {
        network.set_now(now);
        if (joined < n && devices[joined - 1]->link.phase() == net::VsLink::Phase::Lobby) {
            Device& d = *devices[joined];
            d.link.join(network.make(int(joined)), net::LoopbackNetwork::endpoint(0), identity_of(*d.sides[0]->m), entries(d),
                        lo, uint32_t(now));
            ++joined;
        }
        for (size_t k = 0; k < joined; ++k) {
            Device& d = *devices[k];
            if (now < next[k]) continue;
            while (next[k] <= now) next[k] += 1000.0 / 60.0;
            if (!device_tick(o, d, int(all.size()), uint32_t(now))) return 1;
            if (d.racing && !d.gone()) check_ghosts(d, all);
        }
        bool done = true, frames = true;
        for (const auto& d : devices) done &= finished(*d);
        for (const Side* s : all) frames &= s->follow.started() && s->follow.frames() >= o.frames;
        if (done || frames) break;
        now += 1.0;
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
    std::printf("vs: loopback %.0f ms +- %.0f ms, %.0f%% lost (%llu of %llu datagrams), %.1f s simulated in %.1f s\n",
                o.latency, o.jitter, o.loss, (unsigned long long)network.lost(), (unsigned long long)network.sent(),
                now / 1000.0, wall);
    Device* teller = devices[0].get();
    for (const auto& d : devices)
        if (d->over > teller->over || (teller->gone() && !d->gone() && d->over == teller->over)) teller = d.get();
    report(teller->link.race(), all);
    bool agree = true;
    std::string differ;
    for (const auto& d : devices) {
        // Who went on the way has what they were there for.
        const std::string theirs = d->gone() ? teller->results.substr(0, d->results.size()) : teller->results;
        if (d->results == theirs) continue;
        agree = false;
        differ += " " + d->name + " HAS " + d->results;
    }
    std::printf("vs: each side's results: %s%s\n", teller->results.c_str(),
                agree ? (n == 2 ? "the same on both" : "the same on all") : ("BUT" + differ).c_str());
    for (const Side* s : all)
        if (s->frozen_ticks)
            std::printf("vs: %s's game stood still for %llu frames' time\n", s->name.c_str(), (unsigned long long)s->frozen_ticks);
    bool wrong = false;
    for (const auto& d : devices) {
        report_online(*d);
        for (Device::Other& other : d->others) {
            other.ghost.stop();
            wrong |= other.wrong != 0;
        }
    }
    std::printf("vs: online ghosts %s\n", wrong ? "DIFFER from the games they came from"
                                                : "match the games they came from, frame for frame");
    return wrong || !agree ? 1 : 0;
}

int run_udp(const Options& o, const std::vector<Side*>& sides) {
    const bool host_side = o.host_port >= 0;
    auto socket = std::make_unique<net::UdpSocket>();
    std::string why;
    net::Endpoint host_at;
    if (!host_side && !net::UdpSocket::resolve(o.join, net::kDefaultPort, host_at, &why)) {
        std::fprintf(stderr, "vs: %s\n", why.c_str());
        return 1;
    }
    if (!socket->open(host_side ? uint16_t(o.host_port) : 0, &why, host_side ? nullptr : &host_at)) {
        std::fprintf(stderr, "vs: %s\n", why.c_str());
        return 1;
    }
    std::printf("vs: %s on UDP port %u\n", host_side ? "hosting" : ("joining " + o.join + " from").c_str(),
                unsigned(socket->local_port()));
    std::fflush(stdout);
    Device d;
    d.sides = sides;
    name_device(d);
    if (o.together) d.crew.start(int(sides.size()) - 1);
    vs_race::Crew none;
    if (!sides[0]->from_ghost)
        for (uint64_t f = 0; f < o.stage_frame; ++f) run_frames(sides, none, nullptr);
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    auto now_ms = [&] { return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count()) + 1; };
    for (Side* s : sides) s->at_title = savestate::save(*s->m, {}, 0, 0);
    const net::Identity id = identity_of(*sides[0]->m);
    const stage_select::Request stage = sides[0]->from_ghost ? sides[0]->g.request : o.stage;
    const int wait = o.wait ? o.wait : int(sides.size()) + 1;
    if (host_side) d.link.host(std::move(socket), id, stage, entries(d), kVsMaxPlayers, net::VsLink::Options{}, now_ms(), o.rules);
    else d.link.join(std::move(socket), host_at, id, entries(d), net::VsLink::Options{}, now_ms());
    double next = double(now_ms());
    const std::vector<Side*> nobody;
    int seen = 0;
    while (double(now_ms()) < o.timeout_s * 1000.0) {
        const uint32_t now = now_ms();
        if (double(now) < next) {
            d.link.update(now);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        next += 1000.0 / 60.0;
        if (!device_tick(o, d, wait, now)) return 1;
        if (d.racing) check_ghosts(d, nobody);
        if (d.link.phase() == net::VsLink::Phase::Lobby && d.link.players_here() != seen) {
            seen = d.link.players_here();
            std::printf("vs: %s: lobby: %zu device(s), %d player(s)\n", d.name.c_str(), d.link.devices().size(), seen);
            std::fflush(stdout);
        }
        if (d.gone() || d.over >= o.races) break;
        if (!d.racing && d.link.phase() == net::VsLink::Phase::Ended) break;
        if (sides[0]->follow.frames() >= o.frames) break;
    }
    // A moment for the others to hear how it ended, then goodbye: the host
    // stays until they have gone.
    for (const uint32_t until = now_ms() + (host_side ? 3000 : 300);
         !d.gone() && now_ms() < until && d.link.phase() == net::VsLink::Phase::Lobby &&
         (!host_side || d.link.devices().size() > 1);) {
        d.link.update(now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const std::string ended = d.link.end_reason();
    if (!d.silent && d.link.phase() != net::VsLink::Phase::Ended) d.link.leave(now_ms());
    if (!d.over && !ended.empty()) std::printf("vs: %s: link ended - %s\n", d.name.c_str(), ended.c_str());
    if (!d.link.racers().empty()) report(d.link.race(), sides);
    std::printf("vs: this side's results: %s\n", d.results.c_str());
    report_online(d);
    for (Device::Other& other : d.others) other.ghost.stop();
    return d.over || d.left ? 0 : 1;
}

} // namespace

bool is_vs_headless(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (!std::strncmp(argv[i], "--vs-", 5)) return true;
    return false;
}

int vs_headless_main(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--rom") o.rom = next();
        else if (a == "--frames") o.frames = uint32_t(std::strtoul(next().c_str(), nullptr, 10));
        else if (a == "--wide") o.wide = std::atoi(next().c_str());
        else if (a == "--interp") o.interp = true;
        else if (a == "--vs-after") o.after = uint32_t(std::strtoul(next().c_str(), nullptr, 10));
        else if (a == "--vs-race") {
            const auto p = split(next(), ':');
            o.teams = (int(p.size()) - 4) / 2;
            if (p.size() % 2 || o.teams < 1 || o.teams > kVsMaxPlayers) { std::fprintf(stderr, "bad --vs-race\n"); return 2; }
            o.stage_frame = std::strtoull(p[0].c_str(), nullptr, 10);
            o.stage.place = uint16_t(std::atoi(p[1].c_str()));
            o.stage.level = uint16_t(std::atoi(p[2].c_str()));
            o.stage.attime = uint16_t(std::atoi(p[3].c_str()));
            for (int t = 0; t < o.teams; ++t)
                o.p[t].team = {std::atoi(p[size_t(4 + 2 * t)].c_str()), std::atoi(p[size_t(5 + 2 * t)].c_str())};
            o.stage_set = true;
        } else if (int who = 0; a.rfind("--vs-ghost", 0) == 0 && parse_player(a.substr(10), who)) o.p[who].ghost_path = next();
        else if (a == "--vs-together") o.together = true;
        else if (a == "--vs-here") o.here = std::clamp(std::atoi(next().c_str()), 1, kVsMaxPlayers);
        else if (a == "--vs-first") o.first = std::clamp(std::atoi(next().c_str()), 1, kVsMaxPlayers);
        else if (a == "--vs-wait") o.wait = std::clamp(std::atoi(next().c_str()), 2, kVsMaxPlayers);
        else if (a == "--vs-devices") {
            for (const auto& n : split(next(), '+')) o.devices.push_back(std::max(1, std::atoi(n.c_str())));
        }
        else if (a == "--vs-press") {
            const auto p = split(next(), ':');
            int who = 0;
            if (p.size() < 3 || !parse_player(p[0], who)) { std::fprintf(stderr, "bad --vs-press\n"); return 2; }
            Press pr;
            pr.frame = race_frame(p[1], pr.race);
            for (const auto& btn : split(p[2], '+')) pr.buttons |= pad_button_from_name(btn.c_str());
            if (p.size() > 3) pr.duration = uint32_t(std::strtoul(p[3].c_str(), nullptr, 10));
            o.p[who].presses.push_back(pr);
        } else if (a == "--vs-poke") {
            const auto p = split(next(), ':');
            int who = 0;
            if (p.size() < 4 || !parse_player(p[0], who)) { std::fprintf(stderr, "bad --vs-poke\n"); return 2; }
            Poke k;
            k.frame = race_frame(p[1], k.race);
            k.addr = uint16_t(std::strtoul(p[2].c_str(), nullptr, 16));
            k.value = uint8_t(std::strtoul(p[3].c_str(), nullptr, 16));
            o.p[who].pokes.push_back(k);
        } else if (a == "--vs-pause") {
            const auto p = split(next(), ':');
            int who = 0;
            if (p.size() < 3 || !parse_player(p[0], who)) { std::fprintf(stderr, "bad --vs-pause\n"); return 2; }
            o.p[who].pause_at = std::atoll(p[1].c_str());
            o.p[who].pause_len = uint32_t(std::strtoul(p[2].c_str(), nullptr, 10));
        } else if (a == "--vs-fuzz" || a == "--vs-delay" || a == "--vs-leave" || a == "--vs-cut") {
            const auto p = split(next(), ':');
            int who = 0;
            if (p.size() < 2 || !parse_player(p[0], who)) { std::fprintf(stderr, "bad %s\n", a.c_str()); return 2; }
            const long long v = std::atoll(p[1].c_str());
            if (a == "--vs-fuzz") o.p[who].fuzz = uint32_t(v);
            else if (a == "--vs-delay") {
                o.p[who].delay = uint32_t(v);
                if (p.size() > 2) o.p[who].delay_from = uint32_t(std::strtoul(p[2].c_str(), nullptr, 10));
            }
            else if (a == "--vs-leave") o.p[who].leave_at = v;
            else {
                o.p[who].cut_at = v;
                if (p.size() > 2) o.p[who].cut_after = uint32_t(std::atoi(p[2].c_str()));
            }
        } else if (a == "--vs-rules") {
            if (!parse_rules(next(), o.rules)) { std::fprintf(stderr, "bad --vs-rules\n"); return 2; }
            if (!o.next_set) o.next_rules = o.rules;
        } else if (a == "--vs-next") {
            const auto p = split(next(), ':');
            if (p.size() < 3) { std::fprintf(stderr, "bad --vs-next\n"); return 2; }
            o.next_stage.place = uint16_t(std::atoi(p[0].c_str()));
            o.next_stage.level = uint16_t(std::atoi(p[1].c_str()));
            o.next_stage.attime = uint16_t(std::atoi(p[2].c_str()));
            if (p.size() > 3 && !parse_rules(p[3], o.next_rules)) { std::fprintf(stderr, "bad --vs-next\n"); return 2; }
            o.next_set = true;
        } else if (a == "--vs-races") o.races = std::max(1u, uint32_t(std::atoi(next().c_str())));
        else if (a == "--vs-name") {
            const std::string v = next();
            int who = 0;
            if (v.size() < 2 || v[1] != ':' || !parse_player(v.substr(0, 1), who)) { std::fprintf(stderr, "bad --vs-name\n"); return 2; }
            o.p[who].name = vs_race::clean_name(v.substr(2));
        } else if (a == "--vs-hold" || a == "--vs-surrender") {
            const auto p = split(next(), ':');
            int who = 0;
            if (p.size() < (a == "--vs-hold" ? 3u : 2u) || !parse_player(p[0], who)) { std::fprintf(stderr, "bad %s\n", a.c_str()); return 2; }
            uint32_t race = 1;
            const uint32_t frame = race_frame(p[1], race), ticks = p.size() > 2 ? uint32_t(std::atoi(p[2].c_str())) : 0;
            if (a == "--vs-hold") {
                PlayerOptions::Hold h;
                h.race = race, h.frame = frame, h.ticks = std::max(1u, ticks);
                o.p[who].holds.push_back(h);
            } else {
                o.p[who].surrenders.push_back({race, frame, ticks});
            }
        } else if (a == "--vs-leave-between" || a == "--vs-cut-between") {
            int who = 0;
            if (!parse_player(next(), who)) { std::fprintf(stderr, "bad %s\n", a.c_str()); return 2; }
            (a == "--vs-leave-between" ? o.p[who].leave_between : o.p[who].cut_between) = true;
        } else if (a == "--vs-layout") o.layout = vs_race::parse_layout(next(), vs_race::Layout::Stacked);
        else if (a == "--vs-shot") {
            const auto p = split(next(), ':');
            if (p.size() < 2) { std::fprintf(stderr, "bad --vs-shot\n"); return 2; }
            std::string path = p[1];
            for (size_t k = 2; k < p.size(); ++k) path += ":" + p[k];   // C:\...
            o.shots[uint32_t(std::strtoul(p[0].c_str(), nullptr, 10))] = path;
        } else if (a == "--vs-log") o.log_every = uint32_t(std::strtoul(next().c_str(), nullptr, 10));
        else if (a == "--vs-loopback") {
            const auto p = split(next(), ':');
            o.loopback = true;
            o.latency = p.size() > 0 ? std::atof(p[0].c_str()) : 0;
            o.jitter = p.size() > 1 ? std::atof(p[1].c_str()) : 0;
            o.loss = p.size() > 2 ? std::atof(p[2].c_str()) : 0;
        } else if (a == "--vs-host") o.host_port = std::atoi(next().c_str());
        else if (a == "--vs-join") o.join = next();
        else if (a == "--vs-threaded") o.threaded = true;
        else if (a == "--vs-timeout") o.timeout_s = std::atof(next().c_str());
        else { std::fprintf(stderr, "unknown argument %s\n", a.c_str()); return 2; }
    }
    if (o.rom.empty()) { std::fprintf(stderr, "vs: --rom is needed\n"); return 2; }
    const bool udp = o.host_port >= 0 || !o.join.empty();
    // In a UDP run this process has one device's players.
    int players = o.teams;
    for (int p = 0; p < kVsMaxPlayers; ++p)
        if (!o.p[p].ghost_path.empty()) players = std::max(players, p + 1);
    players = std::max(players, 2);
    const int first = !udp ? 0 : o.first ? o.first - 1 : o.host_port >= 0 ? 0 : 1;
    const int count = udp ? std::min(o.here, kVsMaxPlayers - first) : players;
    std::vector<std::unique_ptr<Side>> own;
    std::vector<Side*> sides;
    for (int p = first; p < first + count; ++p) {
        own.push_back(std::make_unique<Side>());
        Side& s = *own.back();
        sides.push_back(&s);
        s.index = p;
        s.name = "player " + std::to_string(p + 1);
        s.opt = o.p[p];
        s.fuzz = FuzzPad(p == 0 ? s.opt.fuzz : s.opt.fuzz * 7919u + uint32_t(p));
        if (!make_machine(o, s)) return 1;
        s.request = vs_race::request(o.stage, s.opt.team);
        if (!s.opt.ghost_path.empty() && !load_ghost_side(s)) return 1;
        if (s.opt.ghost_path.empty() && !(o.stage_set && p < std::max(o.teams, 1))) {
            std::fprintf(stderr, "vs: %s needs --vs-race or --vs-ghost%d\n", s.name.c_str(), p + 1);
            return 2;
        }
    }
    if (o.stage_set && !vs_race::raceable(o.stage)) {
        std::fprintf(stderr, "vs: place %u level %u cannot be raced\n", unsigned(o.stage.place), unsigned(o.stage.level));
        return 2;
    }
    if (udp) return run_udp(o, sides);
    if (o.loopback) {
        int in_all = 0;
        for (int n : o.devices) in_all += n;
        if (!o.devices.empty() && (in_all != players || o.devices.size() < 2)) {
            std::fprintf(stderr, "vs: --vs-devices is not two devices or more with %d players\n", players);
            return 2;
        }
        return run_loopback(o, sides);
    }
    return run_local(o, sides);
}

} // namespace chaotix
