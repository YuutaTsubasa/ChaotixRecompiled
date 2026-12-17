// VS RACE (issue #203, docs/VS_RACE.md): two players race each other through
// a level, each with the team they chose, each in a game of their own.
//
// Each player runs an ordinary copy of the game -- a Machine started on the
// same stage with their own characters -- and sees the other as a ghost, the
// way TIME ATTACK draws one (frontend/ghost.h). Nothing in either game is
// changed: the race is watched from outside, as a time attack run is
// (frontend/time_attack.h), and the first to reach the goal wins.
//
// This file has the parts with no window and no network: following one game
// through the race, deciding the race, the split screen's layout, and drawing
// the other player's characters into a picture. Kept apart so that a test can
// drive them with a Machine and nothing else.
#pragma once
#include "frontend/ghost.h"
#include "frontend/time_attack.h"
#include "runtime/stage_select.h"

#include <cstdint>
#include <string>
#include <vector>

namespace chaotix {

class Machine;

namespace vs_race {

// A player's team: the game's own player and partner numbers (FFE038/FFE03A
// order, stage_select::kCharacters).
struct Team {
    int player = stage_select::kKnuckles;
    int combi = stage_select::kEspio;
    bool operator==(const Team& o) const { return player == o.player && combi == o.combi; }
};

// The stage both race on (place, level, time of day), with this player's
// team: what their game is asked for, the way TIME ATTACK asks for a stage
// (NO SAVE, one player).
stage_select::Request request(const stage_select::Request& stage, const Team& team);
// Whether it can be raced: the seven places TIME ATTACK offers but
// INTRODUCTION, which keeps no clock, and a real level of the place.
bool raceable(const stage_select::Request& stage);
// "KNUCKLES & ESPIO", with the game's names when given.
std::string team_name(const Team& t, const std::vector<std::string>& names = {});

// ---- following one game -----------------------------------------------------

// One player's game in the race, followed once per frame (after the frame).
// The race begins for it at the end of the frame its game takes the stage:
// from there `frames` counts the frames it has run, which is what the race
// compares (the game's clock stops while it is paused; a race does not). A
// bonus ring does not end it: the frames go on through the bonus stage and
// back, as real time does, and the time is the level clock's, which counts
// the bonus stage as the game itself does.
class Follower {
public:
    void begin(const stage_select::Request& r);
    void cancel() { active_ = false; }
    bool active() const { return active_; }
    // Call after every frame of its game.
    void after_frame(const Machine& m);

    bool started() const { return started_; }       // its stage has been taken
    uint32_t frames() const { return frames_; }     // run since then
    bool goal() const { return goal_; }              // reached the goal...
    uint32_t goal_frame() const { return goal_frame_; }  // ...on this frame (1 = the first after the start)
    bool timed() const { return timed_; }            // and its time has settled:
    int time() const { return run_.time; }           // level-clock frames, as TIME ATTACK times it
    bool out() const { return out_; }                // its level ended without the goal
    // The clock is running and the goal not reached: its characters are
    // drawn for the other player (not the title card's portraits, nor the
    // results screen's icons). Not in the bonus stage either: its picture is
    // not the level's, so neither its characters nor its camera mean
    // anything there.
    bool in_play() const { return started_ && run_.have_start && !run_.finished && run_.running && !run_.away; }
    // In the bonus stage (a level's bonus ring): still racing, not drawn.
    bool away() const { return run_.away; }
    const time_attack::Run& run() const { return run_; }

private:
    bool active_ = false, started_ = false, goal_ = false, timed_ = false, out_ = false;
    uint32_t frames_ = 0, goal_frame_ = 0;
    time_attack::Run run_;
};

// ---- the race ----------------------------------------------------------------

// What each side is known to have done, and who won. The same on both sides
// of an online race given the same facts, whatever order they arrive in: it
// goes by the frame each reached the goal on, counted from its own start.
class Race {
public:
    enum class End { Racing, Goal, Tie, OtherLeft, OtherOut, NoWinner };
    struct Player {
        uint32_t frames = 0;   // known to have run (without reaching the goal before)
        bool goal = false;
        uint32_t goal_frame = 0;
        bool timed = false;
        int time = 0;
        bool out = false;      // its level ended without the goal
        bool left = false;     // gone: disconnected, or the race was left
    };

    void begin();
    // What a player has done, as it becomes known. ran() only moves forward.
    void ran(int p, uint32_t frames);
    void goal(int p, uint32_t frame);
    void time(int p, int t);
    void out(int p);
    void left(int p);

    bool decided() const { return end_ != End::Racing; }
    End end() const { return end_; }
    // 0 or 1; -1 for a tie or no winner (or not decided yet).
    int winner() const { return winner_; }
    const Player& player(int p) const { return p_[p & 1]; }
    // A player is done: at the goal with its time settled, out of level, or
    // gone.
    bool done(int p) const;
    // Both are done: each reached the goal, left or ran out of level.
    bool over() const;
    // The winner is done (or there is none). A race won because the other
    // player left or ran out of level is decided while the winner is still on
    // the way: it goes on until they reach the goal, so the result can show
    // their time (issue #203: it was put away ten seconds after it was
    // decided, the winner's time blank). The loser's game is not waited for.
    bool winner_done() const { return winner_ < 0 || done(winner_); }
    // "PLAYER 1 WINS", "A TIE", "PLAYER 2 WINS - PLAYER 1 LEFT", ...
    std::string headline(const char* names[2] = nullptr) const;
    // A player's time as the result shows it: "0'34\"66", "--'--\"--" not yet,
    // "DID NOT FINISH", "LEFT".
    std::string time_text(int p) const;

private:
    void decide();
    Player p_[2];
    End end_ = End::Racing;
    int winner_ = -1;
};

// ---- the split screen --------------------------------------------------------

// Two pictures in one window: one over the other (as Sonic 2's 2P mode, each
// picture squeezed into half the height there; here each keeps its shape and
// is scaled to fit its half), or side by side. AUTO is one over the other
// unless side by side shows the pictures clearly larger (by more than 15%) in
// the window it is given: the wide view ahead is what a race is run by.
enum class Layout { Auto, Stacked, SideBySide };
const char* layout_name(Layout l);   // "AUTO", "TOP / BOTTOM", "SIDE BY SIDE"
Layout parse_layout(const std::string& s, Layout fallback);
const char* layout_key(Layout l);    // "Auto", "Stacked", "SideBySide" (the config file's)

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};
// The two halves of a window w x h (player 1 first: the top or the left),
// for pictures of aspect `aspect` (width / height). `gap` pixels between them.
// Returns the layout used (AUTO resolved).
Layout split(Layout l, float w, float h, float aspect, float gap, Rect out[2]);
// The aspect of the picture's half for a window w x h: what a game's
// widescreen margins follow in a race (a half of a 16:9 window stacked is
// 32:9 wide).
float half_aspect(Layout l, float w, float h, float aspect, float gap);

// ---- the other player, drawn ---------------------------------------------------

// The characters of one game, ready to be drawn into the other player's
// picture. Like ghost::Player: what a frame shows is the sprite list made at
// the end of the frame before, with that frame's camera, so the capture made
// after a frame is shown after the next one.
class Characters {
public:
    void reset();
    // After each frame of the game it follows (which needs a sprite recorder).
    void after_frame(const Machine& m, bool in_play);
    // What to draw now: the capture from the frame before.
    const ghost::Frame& shown() const { return shown_; }
    // The camera the game's picture was drawn with (ghost::CameraTrail).
    void camera(int& x, int& y) const { trail_.get(x, y); }

private:
    ghost::Frame held_, shown_;
    ghost::CameraTrail trail_;
};

// The picture of `own` (its frame buffer) with the other player's characters
// `other` drawn over it as a ghost, into `out` (kScreenWidth stride).
ghost::Placed compose(const Machine& own, const Characters& own_characters, const ghost::Frame& other,
                      std::vector<uint32_t>& out);

// The two pictures side by side or one over the other at their own size, with
// a `gap` of black between: the split screen as one image (headless dumps).
// `pictures` are kScreenWidth-stride buffers of the sizes given.
void join(Layout l, const uint32_t* pictures[2], const int widths[2], const int heights[2], int gap,
          std::vector<uint32_t>& out, int& out_w, int& out_h);

} // namespace vs_race
} // namespace chaotix
