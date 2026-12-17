// Following a time attack run.
//
// The game has no notion of one: when a run ends -- the goal, the level's own
// ten-minute limit, anything -- it simply moves the player on, to its lobby or
// to the next level. So a run is watched from outside: while the zone and
// level are the ones that were asked for it is still going, and the level
// clock at the last moment they were is the time.
//
// Kept out of the frontend's window code so it can be driven by a test with a
// Machine and nothing else.
#pragma once
#include "runtime/stage_select.h"

#include <cstdint>

namespace chaotix {

class Machine;

namespace time_attack {

struct Run {
    bool running = false;
    stage_select::Request request;
    // Elapsed level-clock frames, as the game itself reckons them.
    int time = 0;
    // The level has been reached at least once. Until then a mismatch only
    // means the game has not arrived yet.
    bool started = false;
    // The goal has been reached, so the time is what it is: the game holds it
    // on its results screen while everything else runs on. The clock settles a
    // few frames after the flag, so it is counted down rather than stopped.
    bool finished = false;
    int settling = 0;
    // Whether the goal flag was already set when this run reached the level,
    // so one left over from whatever came before cannot end it.
    bool goal_was_set = false;
    // Frames the game's clock was not counting (see stage_select.h), summed as
    // differences because the game's own counter of them wraps.
    unsigned stopped_total = 0;
    unsigned last_stopped = 0;
    // Where this level's clock started, and the state of working that out: how
    // many consecutive frames FFE052 has climbed by one, and what it read last.
    bool have_start = false;
    uint32_t start_at = 0;
    int climbing = 0;
    unsigned last_since = 0;

    // Through the bonus stage (VS RACE, issue #203). A level's bonus ring
    // takes the player into the bonus stage and back to the level, without
    // leaving the level's game mode: the zone and level read the level's all
    // along but for a moment of WORLD ENTRANCE 3 as it loads (zone_tour.cpp).
    // TIME ATTACK ends a run there, as it always has; a race goes on through
    // it. The level's clock goes on through the bonus stage too, as the game
    // counts it (at the stage's half rate) and stands still on the way in and
    // out; the frame counter the time is otherwise taken from does neither.
    // So once the player has been away, the time is the clock the HUD draws,
    // FFE010 (kHudClock), with the HUD's lag added as format_time expects.
    bool through_bonus = false;
    bool away = false;        // in the bonus stage now (kSceneRoutine)
    bool been_away = false;   // has been: the time is FFE010's from then on

    // through_bonus: see above (false is TIME ATTACK's run, unchanged).
    void begin(const stage_select::Request& r, bool through_bonus = false);
    void cancel() { running = false; }
    // Call once per emulated frame. Returns true on the frame the run ends,
    // with time holding the result; running is false afterwards.
    bool update(const Machine& m);
    // A run that reached the level's own limit was not finished, so it is not
    // a time.
    bool timed_out() const { return time >= stage_select::kTimeLimit; }
    // Whether this run was timed at all. Introduction's clock never starts --
    // it is a tutorial, and nothing in it counts -- so a run there has no time
    // rather than a time of zero.
    bool timed() const { return have_start; }
};

// The routine the level engine runs each frame (a long at FFC032): $884D58
// while a level is played, $8B1Cxx on its title card, $885C58 in a special
// stage entered from the goal's giant ring, and $8BE27A from the moment a
// bonus ring is touched until the player is back in the level (measured on
// BOTANIC BASE 1 and SPEED SLIDER 1, the bonus ring put on the player as
// tests/CMakeLists.txt's bonus_stage_from_a_level does).
inline constexpr uint32_t kSceneRoutine = 0xC032;
inline constexpr uint32_t kBonusRoutine = 0x8BE27A;
// The level clock as the HUD draws it (a word): minutes in the top four
// bits, then seconds (six bits, 0-59) and frames (six bits, 0-59). 0 until
// the player has control, stopped at the goal (FFFDC5): 0'34"66 is $08A8, 34
// seconds and 40 frames. It runs kHudLag frames behind the counter's time
// once that has settled, so the two give the same time.
inline constexpr uint32_t kHudClock = 0xE010;
// FFE010 in frames at 60 Hz.
int hud_frames(unsigned hud);

} // namespace time_attack
} // namespace chaotix
