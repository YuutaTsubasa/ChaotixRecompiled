// chaotix_headless's VS RACE modes (issue #203, docs/VS_RACE.md): two
// players' games racing each other, with no window, and checked.
//
//   --vs-race FRAME:PLACE:LEVEL:TIME:P1:P1PARTNER:P2:P2PARTNER
//       both games from power-on; at FRAME each is asked for the stage with
//       its own team, the way the app's VS RACE starts one.
//   --vs-ghost1 FILE / --vs-ghost2 FILE
//       a player's game from a TIME ATTACK ghost's start, played with the
//       ghost's pads (and settings): a recorded run, so a race can be run to
//       the goal. Either player may come from one or the other way.
//   --vs-press P:FRAME:BUTTONS[:DURATION]   a press for player P (1 or 2),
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
// Local (default): both games in this process, one frame each per frame,
// as the app's split screen runs them (the recompiled code bound to each in
// turn). Each draws the other as a ghost.
//   --vs-layout stacked|side    the composed picture (default stacked)
//   --vs-shot FRAME:PNG         the split screen after that race frame
//   --vs-log N                  where both are every N frames
//
// Online:
//   --vs-loopback MS:MS:PCT     both players in this process, each with only
//       their own game and the other's as a ghost from what the link
//       carried, over the simulated network (net/loopback.h), simulated time.
//       Every ghost frame drawn is checked against the other player's game.
//   --vs-host PORT / --vs-join ADDRESS   one player, over real UDP, real time.
//   --vs-leave P:FRAME          player P leaves at that frame (says goodbye)
//   --vs-cut P:FRAME            player P goes silent at that frame (a cable cut)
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
//   --vs-leave-between P / --vs-cut-between P   after the first race, waiting
//       for the next one
//   --vs-cut P:FRAME:N          goes silent N frames' time after that frame
//       came (so in the middle of a pause)
//
// Common: --rom, --frames (race frames at most, default 6000), --wide N,
// --vs-after N (frames to go on after the result, default 300), --interp.
#include "frontend/vs_race_headless.h"

#include "frontend/ghost.h"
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
    PlayerOptions p[2];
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

struct Side {
    int index = 0;
    const char* name = "";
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
    // Timing.
    double ms_total = 0, ms_worst = 0;
    uint64_t timed_frames = 0;
    // Its picture with the other drawn over it, and how that went.
    std::vector<uint32_t> pic;
    uint64_t ghost_frames = 0, ghost_pixels = 0, ghost_at_own = 0, ghost_compared = 0;
    // Online.
    net::VsLink link;
    std::vector<uint8_t> start;
    ghost::Player opp;
    bool opp_started = false;
    std::vector<Look> looks;          // its own characters by race frame (what its ghost should show)
    uint64_t opp_checked = 0, opp_wrong = 0, opp_held = 0, opp_lag_max = 0;
    bool silent = false;
    bool told_goal = false, told_out = false;
    // The bonus stage: trips into it, and anything drawn while there (its
    // characters captured for the other player, or the other drawn over its
    // picture), which must be nothing.
    bool was_away = false;
    uint32_t trips = 0, back = 0;
    uint64_t away_captured = 0, away_drawn_over = 0;
    // The other player drawn in this one's picture once the other was back
    // from the bonus stage (the race went on for them, and so does the ghost).
    uint64_t drawn_after_their_trip = 0;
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

// The pads of the frame about to run.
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
            std::printf("vs: %s surrenders at race frame %u of race %u\n", s.name, s.surrendered_at, s.race);
        }
}

// How this side lost without the other at the goal, if it did.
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
    const bool lost = race.player(0).loss != vs_race::Race::Loss::None || race.player(1).loss != vs_race::Race::Loss::None;
    if (rules.end != vs_race::EndRule::AfterFirst || lost) return race.finished(rules, uint64_t(since_ms));
    return race.over() || (race.decided() && race.winner_done() && since_ms > double(after) * 1000 / 60);
}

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

// One frame of a player's game, timed; then the race is told.
void run_frame(Side& s) {
    const uint16_t pad = pads_for(s);
    s.m->input.pad[0] = pad;
    s.m->input.pad[1] = 0;
    const bool started_before = s.follow.started();
    s.m->bosses_off = s.follow.active() && !s.rules.bosses;
    s.at_frame_ticks = 0;
    if (started_before) {
        s.link.push(pad, ghost::Settings::of(*s.m));
        // Before race frame frames() + 1 runs.
        for (const Poke& k : s.opt.pokes)
            if (k.race == s.race && k.frame == s.follow.frames() + 1) s.m->wram[k.addr] = k.value;
    }
    const auto t0 = std::chrono::steady_clock::now();
    s.m->run_frame();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    s.m->audio_out.clear();
    s.m->music_events.clear();
    if (started_before) {
        s.ms_total += ms;
        s.ms_worst = std::max(s.ms_worst, ms);
        ++s.timed_frames;
    }
    s.follow.after_frame(*s.m);
    s.chars.after_frame(*s.m, s.follow.in_play());
    // What a picture shows is the capture from the frame before: drawn for
    // the other while there is a capture made in the bonus stage.
    if (s.was_away && s.follow.away() && s.chars.shown().visible) ++s.away_captured;
    if (s.follow.away() != s.was_away) {
        s.was_away = s.follow.away();
        if (s.was_away) ++s.trips;
        else ++s.back;
        std::printf("vs: %s: %s at race frame %u\n", s.name,
                    s.was_away ? "into the bonus stage" : "back in the level from the bonus stage", s.follow.frames());
    }
    if (s.follow.started() && !started_before) s.start = savestate::save(*s.m, {}, 0, 0);
    if (s.follow.started()) {
        // Once a frame: the count stands still when its level is over.
        if (s.looks.size() < size_t(s.follow.frames()) + 1) {
            s.looks.resize(size_t(s.follow.frames()) + 1);
            s.looks[s.follow.frames()] = Look::of(s.chars.shown());
        }
    }
}

void tell(vs_race::Race& race, const Side& s) {
    const vs_race::Follower& f = s.follow;
    if (!f.started()) return;
    if (f.goal()) race.goal(s.index, f.goal_frame());
    if (f.timed()) race.time(s.index, f.time());
    if (f.out()) race.out(s.index, f.out_frame());
    uint32_t lf = 0;
    const vs_race::Race::Loss how = loss_of(s, lf);
    race.lost(s.index, how, lf);
    race.ran(s.index, f.frames());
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

void report(const vs_race::Race& race, const Side* sides[2]) {
    for (int p = 0; p < 2; ++p) {
        const Side& s = *sides[p];
        if (s.trips)
            std::printf("vs: %s: %u trip(s) into the bonus stage, %u back; drawn for the other while there on %llu "
                        "frames, the other drawn over it there on %llu; the other drew it on %llu frames after\n",
                        s.name, s.trips, s.back, (unsigned long long)s.away_captured,
                        (unsigned long long)s.away_drawn_over,
                        (unsigned long long)sides[1 - p]->drawn_after_their_trip);
    }
    for (int p = 0; p < 2; ++p) {
        const vs_race::Race::Player& pl = race.player(p);
        std::printf("vs: %s (%s): %s%s, %s\n", sides[p]->name,
                    vs_race::team_name(sides[p]->opt.team).c_str(),
                    pl.goal ? ("goal at frame " + std::to_string(pl.goal_frame)).c_str() : "no goal",
                    pl.left ? ", left" : pl.out ? ", out" : "", race.time_text(p).c_str());
    }
    std::printf("vs: result: %s\n", race.headline().c_str());
    std::fflush(stdout);
}

bool parse_player(const std::string& s, int& p) {
    p = std::atoi(s.c_str()) - 1;
    return p == 0 || p == 1;
}

// ---- local ------------------------------------------------------------------

void write_shot(const Options& o, Side* sides[2], const std::string& path) {
    const uint32_t* pics[2] = {sides[0]->pic.data(), sides[1]->pic.data()};
    const int w[2] = {sides[0]->m->fb_width, sides[1]->m->fb_width};
    const int h[2] = {sides[0]->m->fb_height, sides[1]->m->fb_height};
    std::vector<uint32_t> out;
    int ow = 0, oh = 0;
    vs_race::join(o.layout, pics, w, h, 4, out, ow, oh);
    const bool ok = write_png(path, out.data(), ow, oh, ow);
    std::printf("vs: split screen %dx%d (%s) -> %s%s\n", ow, oh, vs_race::layout_name(o.layout), path.c_str(),
                ok ? "" : " (could not write it)");
}

// Both names into player `me`'s picture.
void draw_names(const Side& me, const Side& other, std::vector<uint32_t>& pic) {
    if (me.opt.name.empty() && other.opt.name.empty()) return;
    static GameFont font;
    if (font.empty()) build_game_font(me.m->rom.data, font, nullptr);
    int cx = 0, cy = 0;
    me.chars.camera(cx, cy);
    vs_race::draw_name(pic.data(), me.m->fb_width, me.m->fb_height, me.m->fb_extra, other.chars.shown(), cx, cy,
                       other.opt.name, font);
    vs_race::draw_name(pic.data(), me.m->fb_width, me.m->fb_height, me.m->fb_extra, me.chars.shown(), cx, cy,
                       me.opt.name, font);
}

int run_local(const Options& o, Side& a, Side& b) {
    // (One race: a rematch on one screen is the same thing started again.)
    Side* sides[2] = {&a, &b};
    vs_race::Race race;
    race.begin();
    vs_race::Pause pause;
    for (Side* s : sides) s->rules = o.rules;
    // Both start together: from power-on to the request (the same game), or
    // from their ghosts' starts.
    for (Side* s : sides) {
        if (!s->from_ghost) continue;
        s->follow.begin(s->request);
        s->follow.after_frame(*s->m);   // the start state is the end of the frame the stage was taken on
        s->chars.after_frame(*s->m, false);
    }
    uint64_t frame = 0;
    uint64_t decided_at = 0;
    Machine* bound = nullptr;
    double pair_total = 0, pair_worst = 0;
    uint64_t pair_frames = 0;
    for (;;) {
        for (Side* s : sides) {
            if (!s->from_ghost && o.stage_set && frame == o.stage_frame) {
                s->m->stage_request = s->request;
                s->m->stage_pending = true;
                s->kick = 0;
                s->follow.begin(s->request);
            }
        }
        for (int p = 0; p < 2; ++p) {
            pause.hold(p, holding(*sides[p]), o.rules);
            maybe_surrender(*sides[p]);
        }
        if (pause.frozen()) {
            // Neither game runs; only time goes by.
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
        const auto t0 = std::chrono::steady_clock::now();
        for (Side* s : sides) {
            if (bound != s->m.get()) bound = s->m.get(), bind_recompiled_code(*bound);
            run_frame(*s);
        }
        const double pair_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (a.follow.started() && b.follow.started()) {
            pair_total += pair_ms;
            pair_worst = std::max(pair_worst, pair_ms);
            ++pair_frames;
        }
        ++frame;
        for (Side* s : sides) tell(race, *s);
        // Each picture with the other drawn into it.
        for (int p = 0; p < 2; ++p) {
            Side& me = *sides[p];
            const Side& other = *sides[1 - p];
            // As the app: the other is drawn while this player's level is
            // in play (vs_picture), not over the bonus stage.
            const ghost::Placed at = me.follow.in_play() ? vs_race::compose(*me.m, me.chars, other.chars.shown(), me.pic)
                                                         : ghost::Placed{};
            if (!me.follow.in_play())
                me.pic.assign(me.m->framebuffer, me.m->framebuffer + size_t(kScreenWidth) * size_t(kScreenHeight));
            if (me.follow.in_play()) draw_names(me, other, me.pic);
            if (at.pixels && me.follow.away()) ++me.away_drawn_over;
            if (at.pixels && other.back) ++me.drawn_after_their_trip;
            if (at.pixels) {
                ++me.ghost_frames;
                me.ghost_pixels += uint64_t(at.pixels);
                // Where its own characters are: a ghost in the same place
                // is one that is exactly where the other player is level
                // with it (as a race of two same runs has it, every frame).
                std::vector<uint32_t> scratch;
                const ghost::Placed own = vs_race::compose(*me.m, me.chars, me.chars.shown(), scratch);
                ++me.ghost_compared;
                if (own.pixels && own.x == at.x && own.y == at.y && own.w == at.w && own.h == at.h) ++me.ghost_at_own;
            }
        }
        const uint32_t rf = std::min(a.follow.frames(), b.follow.frames());
        if (o.log_every && a.follow.started() && rf % o.log_every == 0)
            std::printf("vs: frame %u: player 1 at %d,%d (camera), player 2 at %d,%d\n", rf, patches::camera_x(*a.m),
                        patches::camera_y(*a.m), patches::camera_x(*b.m), patches::camera_y(*b.m));
        for (auto it = o.shots.begin(); it != o.shots.end(); ++it)
            if (a.follow.started() && rf == it->first && a.follow.frames() == rf) write_shot(o, sides, it->second);
        if (race.decided() && !decided_at) {
            decided_at = frame;
            std::printf("vs: decided at race frame %u: %s\n", rf, race.headline().c_str());
        }
        if (decided_at && race_done(race, o.rules, double(frame - decided_at) * 1000 / 60, o.after)) break;
        if (rf >= o.frames && (a.follow.started() || frame > o.stage_frame + o.frames)) break;
    }
    const Side* cs[2] = {&a, &b};
    report(race, cs);
    if (a.frozen_ticks) std::printf("vs: both games stood still for %llu frames\n", (unsigned long long)a.frozen_ticks);
    std::printf("vs: ended at frame %u\n", std::max(a.follow.frames(), b.follow.frames()));
    for (Side* s : sides)
        std::printf("vs: %s's picture: the other player drawn on %llu frames (%llu pixels), at its own place on %llu "
                    "of them\n",
                    s->name, (unsigned long long)s->ghost_frames, (unsigned long long)s->ghost_pixels,
                    (unsigned long long)s->ghost_at_own);
    for (Side* s : sides)
        std::printf("vs: %s's game: %.3f ms a frame on average, %.3f worst (%llu frames)\n", s->name,
                    s->timed_frames ? s->ms_total / double(s->timed_frames) : 0.0, s->ms_worst,
                    (unsigned long long)s->timed_frames);
    std::printf("vs: both games: %.3f ms a frame on average, %.3f worst (%llu frames, %s)\n",
                pair_frames ? pair_total / double(pair_frames) : 0.0, pair_worst, (unsigned long long)pair_frames,
                o.interp ? "interpreters" : "the recompiled code bound to each in turn");
    // --vs-shot 0:PNG: the split screen as the run ended.
    if (auto it = o.shots.find(0); it != o.shots.end()) write_shot(o, sides, it->second);
    return 0;
}

// ---- online -----------------------------------------------------------------

net::Identity identity_of(Machine& m) {
    net::MachineGame g(m);
    return g.identity();
}

// The link and the other player's ghost, after a frame (or a pass).
void follow_link(const Options& o, Side& s, vs_race::Race& race) {
    if (s.link.phase() != net::VsLink::Phase::Racing && s.link.phase() != net::VsLink::Phase::Ended) return;
    if (!s.follow.active()) return;   // between races, or lost there: nothing of a race to follow
    const int them = 1 - s.index;
    if (!s.start.empty()) s.link.set_start(s.start);
    net::VsProgress mine = progress_of(s);
    mine.pausing = false;
    for (const PlayerOptions::Hold& h : s.opt.holds) mine.pausing |= h.race == s.race && !h.done && h.left > 0;
    s.link.set_progress(mine);
    if (!s.opp_started && s.link.their_start_ready()) {
        ghost::Settings first;
        if (s.link.their_first_settings(first)) {
            ghost::Ghost g;
            g.start = s.link.their_start();
            g.request = vs_race::request(s.request, vs_race::Team{s.link.their_team().player, s.link.their_team().combi});
            g.settings.push_back({0, first});
            // The other player's --vs-poke: their game is the one poked.
            for (const Poke& k : o.p[them].pokes)
                if (k.race == s.race) g.pokes.push_back({k.frame, k.addr, k.value});
            std::string why;
            if (s.opp.start_live(s.m->rom, std::move(g), o.threaded, &why)) {
                s.opp_started = true;
                // In step with this player's frames: as many asked as run.
                for (uint32_t i = 0; i < s.follow.frames(); ++i) s.opp.advance();
                std::printf("vs: %s: the other player's start state arrived (%zu bytes) at frame %u\n", s.name,
                            s.link.their_start().size(), s.follow.frames());
            } else {
                std::printf("vs: %s: the other player's start state does not load: %s\n", s.name, why.c_str());
            }
        }
    }
    if (s.opp_started) {
        std::vector<uint32_t> pads;
        std::vector<ghost::SettingsChange> changes;
        s.link.take(pads, changes);
        if (!pads.empty() || !changes.empty()) s.opp.feed(pads, changes);
    }
    const net::VsProgress& p = s.link.their_progress();
    if (p.started) {
        if (p.goal) race.goal(them, p.goal_frame);
        if (p.timed) race.time(them, p.time);
        if (p.out) race.out(them, p.out_frame);
        if (p.loss != vs_race::Race::Loss::NoRings || s.rules.ringless_loses) race.lost(them, p.loss, p.loss_frame);
        race.ran(them, p.frames);
    }
    if (s.link.phase() == net::VsLink::Phase::Ended) {
        if (s.link.end() == net::VsLink::End::Left) race.left(s.index);
        else if (s.link.end() != net::VsLink::End::None) race.left(them);
    }
}

// The other player's ghost as this player sees it now, checked against the
// other's own game where that is in this process.
void check_ghost(Side& s, const Side* other, uint32_t now_frame) {
    if (!s.opp_started) return;
    ghost::Frame f;
    s.opp.latest(f, 0);
    const uint64_t lag = now_frame > f.index ? now_frame - f.index : 0;
    s.opp_lag_max = std::max(s.opp_lag_max, lag);
    if (lag) ++s.opp_held;
    if (other && f.index > 0 && f.index < other->looks.size()) {
        ++s.opp_checked;
        // Past the end of its run the ghost keeps its last frame's number and
        // shows nothing, as the game itself has nothing to draw by then.
        const Look expected = s.opp.status().frames > f.index ? Look{} : other->looks[f.index];
        if (!(Look::of(f) == expected)) {
            if (s.opp_wrong < 5)
                std::printf("vs: %s: the ghost's frame %llu differs from the other player's game\n", s.name,
                            (unsigned long long)f.index);
            ++s.opp_wrong;
        }
    }
    // As the app: drawn over this player's level while it is in play (not
    // over the bonus stage).
    if (f.visible && s.follow.in_play()) {
        const ghost::Placed at = vs_race::compose(*s.m, s.chars, f, s.pic);
        if (at.pixels) {
            ++s.ghost_frames;
            s.ghost_pixels += uint64_t(at.pixels);
            if (other && other->back) ++s.drawn_after_their_trip;
        }
    }
}

void online_tick(const Options& o, Side& s, vs_race::Race& race, uint32_t now) {
    if (s.silent) return;
    if (s.link.phase() == net::VsLink::Phase::Racing && !s.follow.active()) {
        // The race is on: to the stage (or from the ghost's start).
        s.request = vs_race::request(s.link.stage(), s.opt.team);
        s.race = s.link.race();
        s.rules = s.link.rules();
        std::printf("vs: %s: race %u on place %u level %u, rules %s%s%s%s, against \"%s\"\n", s.name, s.race,
                    unsigned(s.request.place), unsigned(s.request.level), vs_race::end_rule_key(s.rules.end),
                    s.rules.pause ? "" : ", no pausing", s.rules.bosses ? "" : ", no bosses",
                    s.rules.ringless_loses ? ", lost without rings" : "", s.link.their_name().c_str());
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
    // Either side's pause holds this side's game too.
    const bool hold = holding(s) && s.rules.pause;
    const bool theirs = s.link.their_progress().pausing && s.rules.pause && s.link.phase() == net::VsLink::Phase::Racing;
    const bool frozen = s.follow.active() && (hold || theirs);
    if (frozen) {
        if (s.at_frame_ticks == 0)
            std::printf("vs: %s: paused by %s at race frame %u\n", s.name, hold ? "this side" : "the other side",
                        s.follow.frames());
        ++s.frozen_ticks;
        ++s.at_frame_ticks;
    } else if (s.follow.active()) {
        const bool started_before = s.follow.started();
        run_frame(s);
        if (started_before && s.opp_started) s.opp.advance();
    }
    maybe_surrender(s);
    tell(race, s);
    follow_link(o, s, race);
    s.link.update(now);
    const int64_t f = int64_t(s.follow.frames());
    if (s.follow.started() && s.opt.leave_at >= 0 && f >= s.opt.leave_at && s.link.phase() == net::VsLink::Phase::Racing) {
        std::printf("vs: %s leaves the race at frame %lld\n", s.name, (long long)f);
        s.link.leave(now);
        follow_link(o, s, race);
    }
    if (s.follow.started() && s.opt.cut_at >= 0 && f >= s.opt.cut_at && s.cut_ticks++ >= s.opt.cut_after) {
        std::printf("vs: %s goes silent at frame %lld\n", s.name, (long long)f);
        s.silent = true;
    }
}

// This side's race is over: its game goes back to where it was before the
// first, and it is ready for the next one, the link still up.
bool next_race(const Options& o, Side& s, vs_race::Race& race) {
    s.link.race_over();
    s.opp.stop();
    s.opp_started = false;
    s.start.clear();
    s.looks.clear();
    s.follow.cancel();
    s.chars.reset();
    s.surrendered = false;
    s.at_frame_ticks = 0;
    s.kick = -1;
    s.next_setting = 0;
    s.was_away = false;
    race.begin();
    std::string why;
    if (!savestate::load(*s.m, s.at_title, &why)) {
        std::printf("vs: %s: %s\n", s.name, why.c_str());
        return false;
    }
    if (s.opt.leave_between || s.opt.cut_between) return true;
    if (s.link.is_host() && o.next_set) s.link.offer(o.next_stage, o.next_rules);
    return true;
}

// Between races, once a frame's time.
void between(Side& s, uint32_t now) {
    if (s.link.phase() != net::VsLink::Phase::Between || s.silent) return;
    if (s.opt.leave_between) {
        std::printf("vs: %s leaves between races\n", s.name);
        s.link.leave(now);
    } else if (s.opt.cut_between) {
        std::printf("vs: %s goes silent between races\n", s.name);
        s.silent = true;
    } else if (!s.link.is_ready()) {
        s.link.ready(true, net::VsTeam{uint16_t(s.opt.team.player), uint16_t(s.opt.team.combi)});
    }
}

void report_online(const Side& s) {
    std::printf("vs: %s: link %s%s%s, ping %d ms; the other player's ghost: %s, %llu frames fed, drawn on %llu "
                "frames, behind on %llu of them (at most %llu frames)%s\n",
                s.name, net::vs_phase_name(s.link.phase()), s.link.end_reason().empty() ? "" : " - ",
                s.link.end_reason().c_str(), s.link.ping_ms(), s.opp_started ? "played" : "never started",
                (unsigned long long)(s.opp_started ? s.opp.fed() : 0), (unsigned long long)s.ghost_frames,
                (unsigned long long)s.opp_held, (unsigned long long)s.opp_lag_max,
                s.opp_checked ? (", " + std::to_string(s.opp_checked) + " frames checked against the other's game, " +
                                 std::to_string(s.opp_wrong) + " different")
                                    .c_str()
                              : "");
}

int run_loopback(const Options& o, Side& a, Side& b) {
    Side* sides[2] = {&a, &b};
    // Each side has a referee of its own, as two programs have: they must
    // come to the same result.
    vs_race::Race races[2];
    for (vs_race::Race& r : races) r.begin();
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = o.latency;
    c.jitter_ms = o.jitter;
    c.loss = o.loss / 100.0;
    net::LoopbackNetwork network(c, 1);
    // Both run on to the title (or are at their ghosts' starts) first.
    if (!a.from_ghost)
        for (uint64_t f = 0; f < o.stage_frame; ++f) for (Side* s : sides) {
            bind_recompiled_code(*s->m);
            run_frame(*s);
        }
    net::VsLink::Options lo;
    for (Side* s : sides) s->at_title = savestate::save(*s->m, {}, 0, 0);
    stage_select::Request stage = o.stage;
    if (a.from_ghost) stage = a.g.request;
    a.link.host(network.make(0), identity_of(*a.m), stage, net::VsTeam{uint16_t(a.opt.team.player), uint16_t(a.opt.team.combi)},
                lo, 1, o.rules, a.opt.name);
    b.link.join(network.make(1), net::LoopbackNetwork::endpoint(0), identity_of(*b.m),
                net::VsTeam{uint16_t(b.opt.team.player), uint16_t(b.opt.team.combi)}, lo, 1, b.opt.name);
    double now = 1;
    double next[2] = {1, 1 + 1000.0 / 120.0};
    Machine* bound = nullptr;
    double decided_at_ms[2] = {0, 0};
    uint32_t over[2] = {0, 0};   // races finished by each side
    std::string results[2];
    const Side* cs[2] = {&a, &b};
    const auto wall0 = std::chrono::steady_clock::now();
    while (now < o.timeout_s * 1000.0 * 20) {
        network.set_now(now);
        for (int p = 0; p < 2; ++p) {
            Side& s = *sides[p];
            if (now < next[p]) continue;
            next[p] += 1000.0 / 60.0;
            if (bound != s.m.get()) bound = s.m.get(), bind_recompiled_code(*bound);
            vs_race::Race& race = races[p];
            online_tick(o, s, race, uint32_t(now));
            between(s, uint32_t(now));
            if (s.race == sides[1 - p]->race) check_ghost(s, sides[1 - p], s.follow.frames());
            if (s.at_frame_ticks) decided_at_ms[p] += decided_at_ms[p] ? 1000.0 / 60.0 : 0;
            if (race.decided() && !decided_at_ms[p]) {
                decided_at_ms[p] = now;
                std::printf("vs: %s: decided at %.1f s: %s\n", s.name, now / 1000.0, race.headline().c_str());
            }
            const double since = now - decided_at_ms[p];
            if (over[p] < o.races && decided_at_ms[p] && race_done(race, s.rules, since, o.after)) {
                ++over[p];
                results[p] += "race " + std::to_string(s.race) + ": " + race.headline() + " (" + race.time_text(0) +
                              ", " + race.time_text(1) + "); ";
                if (over[p] < o.races) {
                    std::printf("vs: %s: race %u over at frame %u: %s\n", s.name, s.race, s.follow.frames(),
                                race.headline().c_str());
                    if (p == 0) report(race, cs);
                    if (!next_race(o, s, race)) return 1;
                    bound = nullptr;
                    decided_at_ms[p] = 0;
                }
            }
        }
        if ((over[0] >= o.races || a.silent) && (over[1] >= o.races || b.silent)) break;
        // One side gone between races: the other notices.
        if (over[0] && over[1] && a.follow.active() == false && b.follow.active() == false &&
            (a.link.phase() == net::VsLink::Phase::Ended || a.silent) &&
            (b.link.phase() == net::VsLink::Phase::Ended || b.silent))
            break;
        if (std::min(a.follow.frames(), b.follow.frames()) >= o.frames && a.follow.started()) break;
        now += 1.0;
    }
    const vs_race::Race& race = races[a.silent ? 1 : 0];
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
    std::printf("vs: loopback %.0f ms +- %.0f ms, %.0f%% lost (%llu of %llu datagrams), %.1f s simulated in %.1f s\n",
                o.latency, o.jitter, o.loss, (unsigned long long)network.lost(), (unsigned long long)network.sent(),
                now / 1000.0, wall);
    report(race, cs);
    const bool agree = results[0] == results[1];
    std::printf("vs: each side's results: %s%s\n", results[0].c_str(),
                agree ? "the same on both" : ("BUT THE OTHER SIDE HAS " + results[1]).c_str());
    for (const Side* s : cs)
        if (s->frozen_ticks)
            std::printf("vs: %s's game stood still for %llu frames' time\n", s->name, (unsigned long long)s->frozen_ticks);
    report_online(a);
    report_online(b);
    for (Side* s : sides) s->opp.stop();
    const bool wrong = a.opp_wrong || b.opp_wrong;
    std::printf("vs: online ghosts %s\n", wrong ? "DIFFER from the games they came from"
                                                : "match the games they came from, frame for frame");
    return wrong ? 1 : 0;
}

int run_udp(const Options& o, Side& s) {
    const bool host_side = o.host_port >= 0;
    vs_race::Race race;
    race.begin();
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
    if (!s.from_ghost) for (uint64_t f = 0; f < o.stage_frame; ++f) run_frame(s);
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    auto now_ms = [&] { return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count()) + 1; };
    stage_select::Request stage = o.stage;
    if (s.from_ghost) stage = s.g.request;
    const net::VsTeam team{uint16_t(s.opt.team.player), uint16_t(s.opt.team.combi)};
    s.at_title = savestate::save(*s.m, {}, 0, 0);
    if (host_side)
        s.link.host(std::move(socket), identity_of(*s.m), stage, team, net::VsLink::Options{}, now_ms(), o.rules, s.opt.name);
    else
        s.link.join(std::move(socket), host_at, identity_of(*s.m), team, net::VsLink::Options{}, now_ms(), s.opt.name);
    uint32_t over = 0;
    double next = double(now_ms());
    uint32_t decided_at = 0;
    while (double(now_ms()) < o.timeout_s * 1000.0) {
        const uint32_t now = now_ms();
        if (double(now) < next) {
            s.link.update(now);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        next += 1000.0 / 60.0;
        online_tick(o, s, race, now);
        between(s, now);
        check_ghost(s, nullptr, s.follow.frames());
        if (s.at_frame_ticks && decided_at) decided_at += 17;
        if (race.decided() && !decided_at) {
            decided_at = now;
            std::printf("vs: decided: %s\n", race.headline().c_str());
            std::fflush(stdout);
        }
        const bool done = decided_at && race_done(race, s.rules, double(now - decided_at), o.after);
        if (done && ++over < o.races && s.link.phase() == net::VsLink::Phase::Racing) {
            std::printf("vs: %s: race %u over at frame %u: %s (%s, %s)\n", s.name, s.race, s.follow.frames(),
                        race.headline().c_str(), race.time_text(0).c_str(), race.time_text(1).c_str());
            std::fflush(stdout);
            if (!next_race(o, s, race)) return 1;
            decided_at = 0;
            continue;
        }
        if (done) break;
        if (over && !s.follow.active() && s.link.phase() == net::VsLink::Phase::Ended) break;
        if (s.link.phase() == net::VsLink::Phase::Ended && s.link.end() != net::VsLink::End::OtherLeft &&
            s.link.end() != net::VsLink::End::Lost)
            break;
        if (s.follow.frames() >= o.frames) break;
    }
    // A moment for the other side to hear how it ended, then goodbye.
    for (const uint32_t until = now_ms() + 300; now_ms() < until && s.link.phase() == net::VsLink::Phase::Racing;) {
        s.link.update(now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (s.link.phase() == net::VsLink::Phase::Racing) s.link.leave(now_ms(), "the race is over");
    std::printf("vs: %s (%s): %s\n", s.name, vs_race::team_name(s.opt.team).c_str(), race.time_text(s.index).c_str());
    std::printf("vs: the other player: %s\n", race.time_text(1 - s.index).c_str());
    std::printf("vs: result: %s\n", race.headline().c_str());
    report_online(s);
    s.opp.stop();
    return race.decided() || over ? 0 : 1;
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
            if (p.size() < 8) { std::fprintf(stderr, "bad --vs-race\n"); return 2; }
            o.stage_frame = std::strtoull(p[0].c_str(), nullptr, 10);
            o.stage.place = uint16_t(std::atoi(p[1].c_str()));
            o.stage.level = uint16_t(std::atoi(p[2].c_str()));
            o.stage.attime = uint16_t(std::atoi(p[3].c_str()));
            o.p[0].team = {std::atoi(p[4].c_str()), std::atoi(p[5].c_str())};
            o.p[1].team = {std::atoi(p[6].c_str()), std::atoi(p[7].c_str())};
            o.stage_set = true;
        } else if (a == "--vs-ghost1") o.p[0].ghost_path = next();
        else if (a == "--vs-ghost2") o.p[1].ghost_path = next();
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
    Side a, b;
    a.index = 0;
    a.name = "player 1";
    b.index = 1;
    b.name = "player 2";
    a.opt = o.p[0];
    b.opt = o.p[1];
    a.fuzz = FuzzPad(a.opt.fuzz);
    b.fuzz = FuzzPad(b.opt.fuzz * 7919u + 1u);
    // In a UDP run this process is one player: the host player 1, the other 2.
    Side* mine[2] = {&a, &b};
    const int only = udp ? (o.host_port >= 0 ? 0 : 1) : -1;
    for (int p = 0; p < 2; ++p) {
        if (only >= 0 && p != only) continue;
        Side& s = *mine[p];
        if (!make_machine(o, s)) return 1;
        s.request = vs_race::request(o.stage, s.opt.team);
        if (!s.opt.ghost_path.empty() && !load_ghost_side(s)) return 1;
        if (s.opt.ghost_path.empty() && !o.stage_set) {
            std::fprintf(stderr, "vs: %s needs --vs-race or --vs-ghost%d\n", s.name, p + 1);
            return 2;
        }
    }
    if (o.stage_set && !vs_race::raceable(o.stage)) {
        std::fprintf(stderr, "vs: place %u level %u cannot be raced\n", unsigned(o.stage.place), unsigned(o.stage.level));
        return 2;
    }
    if (udp) {
        Side& s = *mine[only];
        // Its own fuzz as in a loopback run.
        return run_udp(o, s);
    }
    if (o.loopback) return run_loopback(o, a, b);
    return run_local(o, a, b);
}

} // namespace chaotix
