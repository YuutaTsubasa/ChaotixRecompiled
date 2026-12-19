// Bosses off (VS RACE's rule, issue #203, docs/VS_RACE.md): an attraction's
// level 5 ends where its boss would begin.
//
// Level 5 of each attraction has a boss, and all five are one 68K object
// (0x110, $8B4A68), which goes to its zone's code by FFDFF2. The level engine
// makes the object that leads the boss in (0x58, the zone's own kind in +24)
// when the player has reached the arena, at five places alike ($8882B8,
// $8886D6, $88881A, $88898A, $888C70, once each: bit 3 of the plane struct's
// +3E). A beaten boss ends in a step of its own that adds its 10000 points,
// calls $891058 (which puts up the object that ends the level: FFFDE8, then
// FFFDC5 and the results) and deletes the object.
//
// With `Machine::bosses_off` the object the level engine has just made is
// made in the bosses' list (the allocator's d0 = 6, not 8) and turned into a
// boss that has just taken its last hit, so the game's own code
// ends the level, a second and a half later, the way it does after a fight.
// SPEED SLIDER's last steps ($8B3F4C, $8B3F5E) are used in every zone: they
// only count down, where others wait for the boss's parts to go. Nothing else
// is touched, and nothing at all when it is off (the game as it was). A
// setting like the tether's: machines that must run alike (a ghost,
// lockstep) must have the same value.
#pragma once
#include "cpu/m68k/m68k.h"

#include <cstdint>

namespace chaotix {

class Machine;

namespace boss_skip {

// The level engine's calls to the allocator ($881702) for that object, the
// list in d0.
inline constexpr uint32_t kMakeSites[] = {0x8882BA, 0x8886D8, 0x88881C, 0x88898C, 0x888C72};
// Where the level engine has filled in the new object (a0): SPEED SLIDER,
// BOTANIC BASE and the others, in address order. AMAZING ARENA's is its last
// write, which clears +26.
inline constexpr uint32_t kMadeSites[] = {0x8882DC, 0x8886FA, 0x88883A, 0x8889AE, 0x888C94};
// The boss's object, its zone just read into d0 ($8B4A68).
inline constexpr uint32_t kZoneRead = 0x8B4A6C;

void on_make(Machine& m, m68k::State* c);
void on_made(Machine& m, m68k::State* c);
void on_zone_read(Machine& m, m68k::State* c);

} // namespace boss_skip
} // namespace chaotix
