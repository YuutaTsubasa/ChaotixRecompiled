// ZONE TOUR (issue #160): the game as one straight road, the way the classic
// Sonic games go -- ISOLATED ISLAND, two levels of each attraction, the final
// battle -- without the lobby, the roulette and the Combi Catcher between.
// docs/ZONE_TOUR.md has the long form.
//
// Each stop is started the way TIME ATTACK and LEVEL SELECT start a level
// (runtime/stage_select.h), NO SAVE, and watched from outside the same way:
// when the game moves on to its lobby the front end puts the title back, notes
// in the tour's own slot how it went, shows the route and starts the next
// stop. What the game would have kept in its DATA slot between levels (the
// Chaos Rings and the score) is kept in the tour's slot and handed back.
//
// The game's own rules say whether a level is cleared: its end moves the
// attraction's progress byte on ($890F88), except in AMAZING ARENA while the
// lights are still out ($890F7E).
#pragma once
#include "runtime/stage_select.h"

#include <cstdint>
#include <string>

namespace chaotix {

class Machine;

namespace zone_tour {

// ---------------------------------------------------------------------------
// The route.
// ---------------------------------------------------------------------------
struct Stop {
    int place, level;    // as the game numbers them
    int act, acts;       // as the tour does: act 1 of 2
};
// The attractions' levels 4 and 5: the longest and last of each, boss and all.
inline constexpr Stop kStops[] = {
    {6, 0, 1, 1},                              // ISOLATED ISLAND
    {0, 4, 1, 2}, {0, 5, 2, 2},                // BOTANIC BASE
    {1, 4, 1, 2}, {1, 5, 2, 2},                // SPEED SLIDER
    {4, 4, 1, 2}, {4, 5, 2, 2},                // MARINA MADNESS
    {2, 4, 1, 2}, {2, 5, 2, 2},                // AMAZING ARENA
    {3, 4, 1, 2}, {3, 5, 2, 2},                // TECHNO TOWER
    {7, 2, 1, 1},                              // WORLD ENTRANCE: the final battle
};
inline constexpr int kStopCount = int(sizeof kStops / sizeof kStops[0]);
inline constexpr int kFinished = kStopCount;   // Slot::stop once the tour is done
inline constexpr int kIsland = 6, kArena = 2, kWorldEntrance = 7;
inline constexpr int kBattleLevel = 2;
// The zones along it, in order: the route screen's signs.
inline constexpr int kZones[] = {6, 0, 1, 4, 2, 3, 7};
inline constexpr int kZoneCount = int(sizeof kZones / sizeof kZones[0]);

const char* zone_name(int place);
// Which of kZones a stop is in; kZoneCount once finished.
int zone_of(int stop);
// "SPEED SLIDER 2/2", "ISOLATED ISLAND", "COMPLETE".
std::string stop_label(int stop);

// ---------------------------------------------------------------------------
// The slots: SaveData/zone_tour.sav, so that SAVE DATA's export has it.
// ---------------------------------------------------------------------------
inline constexpr int kSlotCount = 3;
inline constexpr int kAllRings = 6;
// FFE01A goes on counting special stages won after all six rings (7-11).
inline constexpr int kMostWins = 11;

struct Slot {
    bool used = false;
    int stop = 0;                              // the next to play, or kFinished
    int player = stage_select::kKnuckles;
    int combi = stage_select::kEspio;
    bool no_partner = false;                   // PARTNER NONE: played as SOLO
    bool two_players = false;
    int time = 0;                              // AT-TIME of that stop: 0, 2, 4 or 6
    int chaos = 0;                             // special stages won, as FFE01A has it
    uint32_t score = 0;

    int rings() const { return chaos < kAllRings ? chaos : kAllRings; }
    bool finished() const { return stop >= kFinished; }
    bool solo() const { return no_partner && !two_players; }
};
bool valid(const Slot& s);

struct File {
    Slot slots[kSlotCount];
};
enum class Loaded { Ok, Missing, Damaged };
std::string write_text(const File& f);
// A line that makes no sense leaves its slot empty; Damaged says there was
// one, or that this is not such a file (or one from a later version).
Loaded read_text(const std::string& text, File& f);
std::string file_path(const std::string& save_dir);
// A damaged file is copied to "<path>.bad" before anything is written over it.
Loaded load(const std::string& path, File& f);
// Written beside and renamed over, so a crash leaves the old one.
bool save(const std::string& path, const File& f);

// ---------------------------------------------------------------------------
// Playing it.
// ---------------------------------------------------------------------------
// What to ask the game for at the slot's stop (not for a finished slot).
stage_select::Request request(const Slot& s);

enum class Event {
    None,
    Cleared,   // the stop is done: the next one
    Again,     // it is over and was not cleared: the same one again
    Finished,  // the final battle is won and the ending has begun
    Over,      // the ending is over
};

// Moves the slot on after Cleared or Finished. Each cleared level moves the
// time of day one step on; a new zone starts at one picked by `random`.
void advance(Slot& s, uint32_t random);

// Following a stop, once per emulated frame. `running` stays true through
// the ending (after Finished), and is false after Cleared, Again and Over.
struct Session {
    bool running = false;
    int slot = 0;
    Stop stop{};
    bool solo = false;
    bool reached = false;      // the scene asked for has come up
    bool ending = false;
    bool lights_out = false;   // Again, in AMAZING ARENA, for its lights
    // What the game had at the last event, for the slot.
    int chaos = 0;
    uint32_t score = 0;

    void begin(int slot_index, const Slot& s);
    void cancel() { running = false; }
    bool solo_now() const { return running && solo; }
    Event update(const Machine& m);
    // After a save state was loaded: whether the game is still at this stop.
    bool still_there(const Machine& m) const;

private:
    unsigned clock = 0;        // the level's clock when last seen in it
    void note_winnings(const Machine& m);
};

} // namespace zone_tour
} // namespace chaotix
