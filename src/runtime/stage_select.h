// The game's own stage select, as data.
//
// Knuckles' Chaotix carries a complete stage-select screen (game mode 0x30,
// handler $8F6F6C) that the shipped game never reaches. It offers PLACE,
// LEVEL, AT-TIME, PLAYER, COMBI and PLAYERS, which is exactly what a time
// attack needs, and its "start" routine ($8F72C8, via $8F7352) is the game's
// own way into a level. Everything below is taken from that code and its
// tables rather than guessed at:
//
//   $8F739E   the PLACE names, 0x15 bytes apart, eleven of them
//   $8F738A   one byte per place: bit N set means LEVEL N exists
//   $8F74B1   the AT-TIME names (FFDFF6 masked with 6, so 0/2/4/6)
//   $8F74E8   the character names, in FFE038 / FFE03A order
//   $8F739A   two bytes per PLAYERS setting: the new FFE04C and FFE05C
//
// The variables:
//   FFFBC0  PLACE, copied to FFDFF2 (the zone) when the level starts
//   FFDFF4  LEVEL
//   FFDFF6  AT-TIME
//   FFE038  player's character, multiplied by 4 on the way in
//   FFE03A  partner's character, likewise
//   FFE04C  PLAYERS while the menu is up; on start it selects FFE05C, which
//           is the offset of the controller a player reads ($8A8778), so
//           0x10 is what gives the partner to the second pad
//   FFE01C  the DATA slot a finished level is saved to (0-3); the stage
//           select's set-up ($8F6FD8) makes it -1, NO SAVE
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace chaotix {

class Machine;
struct Rom;

namespace stage_select {

struct Place {
    const char* name;
    uint8_t levels;   // bit N: LEVEL N is a real level
};

// Eleven places; the last three are not ordinary levels and the front end
// offers only kPlayablePlaces of them.
inline constexpr Place kPlaces[] = {
    {"BOTANIC BASE", 0x3E},   {"SPEED SLIDER", 0x3E},  {"AMAZING ARENA", 0x3E},
    {"TECHNO TOWER", 0x3E},   {"MARINA MADNESS", 0x3E}, {"TRAINING", 0x1F},
    {"INTRODUCTION", 0x3F},   {"WORLD ENTRANCE", 0xFF}, {"NOT USED", 0x01},
    {"BONUS STAGE", 0xFF},    {"SPECIAL STAGE", 0xFF},
};
inline constexpr int kPlaceCount = int(sizeof kPlaces / sizeof kPlaces[0]);
// The seven that are a level you can run through and time.
inline constexpr int kPlayablePlaces = 7;

inline constexpr const char* kTimes[] = {"MORNING", "DAY", "SUNSET", "NIGHT"};
inline constexpr int kTimeCount = 4;

// FFE038 / FFE03A order. Slot 1 is a gap in the game's own table (it shows as
// ten asterisks and loads the wrong art), so the front end skips it.
inline constexpr const char* kCharacters[] = {
    "MIGHTY", "**********", "KNUCKLES", "CHARMY BEE", "VECTOR", "BOMB", "HEAVY", "ESPIO",
};
inline constexpr int kCharacterCount = int(sizeof kCharacters / sizeof kCharacters[0]);
inline constexpr int kBrokenCharacter = 1;

// The names as the ROM has them, for a front end to offer: $8F7254 (ROM
// 0x077254) holds one word per character, the offset from that word to its
// NUL-terminated name, padded with spaces, at $8F74E8. So a ROM patch that
// renames a character, or gives slot 1 a name, shows up. A name that cannot
// be read (an offset out of the ROM, no terminator, a character the font
// does not have) falls back to kCharacters.
std::vector<std::string> character_names(const Rom& rom);
// The PLACE names as the ROM has them ($8F739E, ROM 0x07739E: kPlaceCount
// names 0x15 bytes apart, NUL-terminated and padded with spaces), trailing
// spaces dropped; a name that cannot be read falls back to kPlaces.
std::vector<std::string> place_names(const Rom& rom);
// The game's placeholder for a slot without a character: only asterisks
// (slot 1's "**********"), or nothing at all.
bool is_placeholder_name(const std::string& name);

// What the game normally starts you with.
inline constexpr int kKnuckles = 2;
inline constexpr int kEspio = 7;

struct Request {
    uint16_t place = 0;
    uint16_t level = 1;
    uint16_t attime = 0;        // 0, 2, 4 or 6
    uint16_t player = kKnuckles;
    uint16_t combi = kEspio;
    bool two_players = false;
    // ZONE TOUR (issue #160, frontend/zone_tour.h) goes on from level to level
    // with a story of its own, so it hands the game what its DATA slot would
    // have ($8BE4F6): the Chaos Rings won and the score, and every
    // attraction's progress as a new game has it ($8BEF6C: 1), the place's own
    // at the level started, so that the level's end moves it on ($890F88).
    // Still NO SAVE. Only for places 0-7.
    bool story = false;
    uint16_t chaos = 0;         // FFE01A
    uint32_t score = 0;         // FFE00A
    // ISOLATED ISLAND as a new game has it: what START on an empty slot of
    // DATA LOAD does ($8BEF6C), from the opening on, with Knuckles and Espio
    // whoever the request names. Place 6, level 0.
    bool new_game = false;
};

// The level clock.
//
// FFE052 looks like it, and it does start at zero when play begins -- but the
// player resets it by pressing anything, while the HUD carries on (measured:
// one jump sent FFE052 from 888 back to 1 with the HUD going 0'14"58 ->
// 0'16"41). It was only ever checked against the HUD in runs with no input
// after the level loaded, which is why it passed.
//
// What the HUD draws is the level engine's own frame counter, the long at
// FFE002, less whatever it held when the clock started. FFE052 is still what
// marks that moment: it reads zero through the level's entry sequence, and the
// player cannot press anything to reset it before play begins. So the base is
// taken on the first frame FFE052 is non-zero and FFE052 is not used again.
inline constexpr uint32_t kFrameCounter = 0xE002;   // long
// Where a level's clock started, which is what the elapsed time is measured
// from. Nothing holds it: FFAEFE looked like it and is not (it kept a previous
// level's value through a whole run of Techno Tower). What there is, is
// FFE052, which counts one per frame from the moment play begins -- so while
// it is running untouched it *is* the elapsed time, and the counter less it is
// where the level started.
//
// It cannot simply be read, for two reasons. It arrives holding whatever the
// scene before left in it (77, in that same run) and is only zeroed part way
// through the level's entry; and it blips to 1 for a single frame during that
// entry before settling. So a reading counts only after it has climbed by one
// on each of several consecutive frames, and the earliest start any such
// reading implies is the true one -- the player pressing something puts it
// back to zero, which can only make a later reading imply a later start.
inline constexpr uint32_t kSinceStart = 0xE052;     // word
inline constexpr int kCalibrationFrames = 2;
// FFE002 keeps going while the game's clock is stopped -- pause it and the HUD
// holds still while FFE002 does not, and the base above does not move either.
// The frames it was stopped for are counted in FFAEEC, which advances by
// exactly the length of a pause across one (measured: +600 for a pause of 600
// frames) and is otherwise still. It wraps, so it is taken as differences.
inline constexpr uint32_t kStoppedFrames = 0xAEEC;  // word, wraps
// Reaching the goal stops the clock too, and that is not a stop FFAEEC counts:
// the game holds the finished time on its results screen while the counter
// runs on through the twenty-odd seconds of tally. FFFDC5 goes from 0 to 0xFF
// on exactly the frame the drawn time stops, stays 0 through ordinary play,
// and stays 0 when a level ends by running out of time instead (found by
// replaying a session somebody finished and taking the addresses that changed
// then and only then).
inline constexpr uint32_t kReachedGoal = 0xFDC5;
// The drawn time settles four frames after that flag is set (the reading the
// results screen then held matched the clock four frames later, measured on a
// finished run). Within a frame either way.
inline constexpr int kGoalSettle = 4;
// The HUD draws the time six frames behind the counter (measured against the
// screen at several points), so the same offset is applied when a time is
// written out and the two agree to within a hundredth of a second.
inline constexpr int kHudLag = 6;
// The level's own limit. A run that reaches it was not finished.
inline constexpr int kTimeLimit = 36000;

// m'ss"cc, the way the game writes it.
std::string format_time(int frames);

// Where the game sends you when a run ends, however it ended: its lobby. So a
// run is over once the zone is no longer the one that was asked for.
inline constexpr int kLobbyPlace = 7;

// Whether the place has this level at all, by the game's own table.
bool has_level(int place, int level);
// The first level the place does have, for when a place changes under a level
// number it does not offer.
int first_level(int place);
bool valid(const Request& r);

// Writes the request into 68K work RAM and leaves the game in the level mode,
// doing exactly what $8F72C8 does when Start is pressed on the stage select.
//
// This must run while the game is between scenes: a game mode handler runs its
// own loop and only returns to the dispatcher at $883262 when it is done, so
// the caller is the patch hook there rather than the frame loop.
void apply(Machine& m, const Request& r);

} // namespace stage_select
} // namespace chaotix
