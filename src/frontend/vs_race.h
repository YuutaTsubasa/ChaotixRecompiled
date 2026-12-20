// VS RACE (issue #203, docs/VS_RACE.md): two to kVsMaxPlayers players race
// each other through a level, each with the team they chose, each in a game of
// their own.
//
// Each player runs an ordinary copy of the game -- a Machine started on the
// same stage with their own characters -- and sees the others as ghosts, the
// way TIME ATTACK draws one (frontend/ghost.h). Nothing in either game is
// changed: the race is watched from outside, as a time attack run is
// (frontend/time_attack.h), and the first to reach the goal wins.
//
// This file has the parts with no window and no network: following one game
// through the race, deciding the race, the split screen's layout, and drawing
// the other players' characters into a picture. Kept apart so that a test can
// drive them with a Machine and nothing else.
#pragma once
#include "frontend/ghost.h"
#include "frontend/time_attack.h"
#include "frontend/vs_limits.h"
#include "renderer/game_font.h"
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

// ---- the rules --------------------------------------------------------------

// When the race is over. AfterFirst is how VS RACE began: it goes on until
// both are done, or ten seconds after it was decided for the one still on the
// way. FirstFinishes: as soon as the winner has their time. BothFinish: until
// both are done, however long that takes, so both times show.
// With more than two, BothFinish is ALL FINISH.
enum class EndRule { AfterFirst, FirstFinishes, BothFinish };
constexpr int kEndRules = 3;

// Online they are the host's, sent to the others.
struct Rules {
    bool pause = true;            // a player can pause; it holds every game
    EndRule end = EndRule::AfterFirst;
    bool bosses = true;           // off: level 5 ends where its boss would begin (runtime/boss_skip.h)
    bool ringless_loses = false;  // hit with no rings: the race is lost
    bool operator==(const Rules& o) const {
        return pause == o.pause && end == o.end && bosses == o.bosses && ringless_loses == o.ringless_loses;
    }
    bool operator!=(const Rules& o) const { return !(*this == o); }
};
const char* end_rule_name(EndRule r);   // "10 S AFTER THE FIRST", "THE FIRST FINISHES", "ALL FINISH"
const char* end_rule_key(EndRule r);    // "AfterFirst", "FirstFinishes", "BothFinish" (the config file's)
EndRule parse_end_rule(const std::string& s, EndRule fallback);
// What is not as usual, in a few words: "NO PAUSING, ALL FINISH".
std::string rules_text(const Rules& r);

// ---- names -------------------------------------------------------------------

// A player's name: at most this many of the game font's characters.
constexpr size_t kMaxName = 12;
// The characters a name may have, as the menu's text rows take them.
extern const char* const kNameCharacters;
// Any text as a name: capitals, only the characters allowed, no spaces at
// either end or two together, at most kMaxName. From the settings file, from
// the menu and from the network alike.
std::string clean_name(const std::string& s);

// ---- pausing ------------------------------------------------------------------

// Every game stands still while any player holds the pause: no frame of any
// is run, so the race's frames, the times and the ghosts know nothing
// of it, however long it lasts. Each player only ever lets go of their own.
class Pause {
public:
    void begin();
    // Player p holds it, or lets go. Without the rule nobody can.
    void hold(int p, bool on, const Rules& r);
    bool held(int p) const { return p >= 0 && p < kVsMaxPlayers && held_[p]; }
    bool frozen() const { return by_ >= 0; }
    int by() const { return by_; }   // who paused (first, when several hold it); -1: not paused

private:
    bool held_[kVsMaxPlayers] = {};
    int by_ = -1;
};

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
    void cancel() { active_ = started_ = false; }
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
    uint32_t out_frame() const { return out_frame_; }
    // Hit with no rings (the player's own character, before the goal), and
    // the frame it first was. Noticed whatever the rules are.
    bool ringless() const { return ringless_; }
    uint32_t ringless_frame() const { return ringless_frame_; }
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
    bool ringless_ = false;
    uint32_t frames_ = 0, goal_frame_ = 0, out_frame_ = 0, ringless_frame_ = 0;
    uint32_t hits_before_ = 0;
    time_attack::Run run_;
};

// ---- the race ----------------------------------------------------------------

// What each player is known to have done, who won, and the ranking. The same
// on every side of an online race given the same facts, whatever order they
// arrive in: it goes by the frame each reached the goal on, counted from its
// own start. (Online the host's facts are the ones that count when a race
// ends, net/vs_link.h: take() puts them here.)
//
// With two players the race is over for both as soon as one is out of it.
// With more it goes on while two are still in it: giving up, a hit with no
// rings, running out of level and leaving only take that player out. Those at
// the goal are ranked by their frame, then whoever was still on the way when
// the race ended (they share the next place), then those out of it, the last
// one out first, and those who left.
class Race {
public:
    // LastIn: (more than two players) everyone else is out, nobody at the goal.
    enum class End : uint8_t { Racing, Goal, Tie, OtherLeft, OtherOut, NoWinner, Surrender, NoRings, LastIn };
    static constexpr int kEnds = 9;
    // How a player lost without the other reaching the goal.
    enum class Loss : uint8_t { None, Surrender, NoRings };
    struct Player {
        uint32_t frames = 0;   // known to have run (without reaching the goal before)
        bool goal = false;
        uint32_t goal_frame = 0;
        bool timed = false;
        int time = 0;
        bool out = false;      // its level ended without the goal, ...
        uint32_t out_frame = 0;   // ...on this frame
        bool left = false;     // gone: disconnected, or the race was left, ...
        uint32_t left_frame = 0;  // ...last heard of at this frame
        Loss loss = Loss::None;   // gave up, or was hit with no rings, ...
        uint32_t loss_frame = 0;  // ...on this frame
    };

    void begin(int players = 2);
    int players() const { return n_; }
    // What a player has done, as it becomes known. ran() only moves forward.
    void ran(int p, uint32_t frames);
    void goal(int p, uint32_t frame);
    void time(int p, int t);
    void out(int p, uint32_t frame);
    void left(int p);
    // Gave up, or hit with no rings (that rule on), on a frame of their race.
    // Not after their goal. Both can have lost before either knows of the
    // other (online): the first by frames lost, the same on both sides, and
    // the same frame is no winner.
    void lost(int p, Loss how, uint32_t frame);

    bool decided() const { return end_ != End::Racing; }
    End end() const { return end_; }
    // The winner's number; -1 for a tie or no winner (or not decided yet).
    int winner() const { return winner_; }
    const Player& player(int p) const { return p_[p >= 0 && p < n_ ? p : 0]; }
    // Out of the race without the goal: gave up, hit with no rings, out of
    // level or gone.
    bool dropped(int p) const;
    // Neither at the goal nor out of it, and how many are.
    bool in_it(int p) const { return !player(p).goal && !dropped(p); }
    int still_in() const;
    // At the goal, and nobody still in the race can be there before: the
    // place cannot change any more.
    bool settled(int p) const;
    // Everybody, best first. Players with the same place are equal; 0 is no
    // place (the last ones in it lost on the same frame).
    struct Standing {
        int player = 0, place = 0;
    };
    std::vector<Standing> ranking() const;
    int place(int p) const;
    // Another side's race as it stands, in place of what is here.
    void take(const std::vector<Player>& players, End end, int winner);
    // A player is done: at the goal with its time settled, out of level, or
    // gone.
    bool done(int p) const;
    // All are done: each reached the goal, left or ran out of level.
    bool over() const;
    // The winner is done (or there is none). A race won because the other
    // player left or ran out of level is decided while the winner is still on
    // the way: it goes on until they reach the goal, so the result can show
    // their time (issue #203: it was put away ten seconds after it was
    // decided, the winner's time blank). The loser's game is not waited for.
    bool winner_done() const;
    // Time to put it away, `since_ms` after it was decided (time spent paused
    // not counted): by the end rule; a surrender or a loss to a hit that
    // leaves one player ends it whatever the rule, after a moment to read it.
    bool finished(const Rules& r, uint64_t since_ms) const;
    // "PLAYER 1 WINS", "A TIE", "PLAYER 2 WINS - PLAYER 1 LEFT", ...
    // (names: one for each player).
    std::string headline(const char* const* names = nullptr) const;
    // A player's time as the result shows it: "0'34\"66", "--'--\"--" not yet,
    // "DID NOT FINISH", "LEFT".
    std::string time_text(int p) const;

private:
    void decide();
    void decide_two();
    void decide_many();
    uint32_t dropped_at(int p) const;
    Player* at(int p) { return p >= 0 && p < n_ ? &p_[p] : nullptr; }
    Player p_[kVsMaxPlayers];
    int n_ = 2;
    End end_ = End::Racing;
    int winner_ = -1;
};

// Several games' sound as one: `own` (player 1's, whole) and the sum of the
// others' effects. Loud moments together are rounded off below full scale
// rather than cut at it; with nothing from the others `own` is left alone.
int16_t mix(int own, int others);

std::string place_name(int place);   // "1ST", "2ND", ...; "-" for none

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
// The same for any number of players: one has the whole window, two as above,
// more a grid (2 x 2 for three and four), filled row by row, player 1 first.
// `out` has every cell of the grid: with three players the fourth, which shows
// how the race stands, comes last.
Layout cells(Layout l, int players, float w, float h, float aspect, float gap, std::vector<Rect>& out);
// The aspect of the picture's half for a window w x h: what a game's
// widescreen margins follow in a race (a half of a 16:9 window stacked is
// 32:9 wide).
float half_aspect(Layout l, float w, float h, float aspect, float gap);

// ---- the other players, drawn ---------------------------------------------------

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

// A player's name over their character's head in a picture: small letters of
// the game's own font (yellow) on a translucent black box. `f` is that
// player's frame, the picture and camera as for ghost::compose. Kept inside
// the picture at its sides and top; nothing is drawn for a character that is
// off it, without a name, or without the font. `avoid`: the boxes of the names
// drawn already (`avoid_count` of them), which this one is put above (or, at
// the top, below) rather than over.
ghost::Placed draw_name(uint32_t* picture, int width, int height, int extra, const ghost::Frame& f, int cam_x,
                        int cam_y, const std::string& name, const GameFont& font,
                        const ghost::Placed* avoid = nullptr, size_t avoid_count = 1);

// The picture of `own` (its frame buffer) with the other player's characters
// `other` drawn over it as a ghost, into `out` (kScreenWidth stride).
ghost::Placed compose(const Machine& own, const Characters& own_characters, const ghost::Frame& other,
                      std::vector<uint32_t>& out);

// And with several others.
void compose(const Machine& own, const Characters& own_characters, const std::vector<const ghost::Frame*>& others,
             std::vector<uint32_t>& out);

// The two pictures side by side or one over the other at their own size, with
// a `gap` of black between: the split screen as one image (headless dumps).
// `pictures` are kScreenWidth-stride buffers of the sizes given.
void join(Layout l, const uint32_t* pictures[2], const int widths[2], const int heights[2], int gap,
          std::vector<uint32_t>& out, int& out_w, int& out_h);
// Three or more in their grid, as cells() has it.
void join(const std::vector<const uint32_t*>& pictures, const std::vector<int>& widths,
          const std::vector<int>& heights, int gap, std::vector<uint32_t>& out, int& out_w, int& out_h);

} // namespace vs_race
} // namespace chaotix
