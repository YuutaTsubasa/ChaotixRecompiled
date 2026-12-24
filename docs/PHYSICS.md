# Physics: Chaotix's and Sonic 3 & Knuckles'

Issue #223 asked for "a physics engine similar to Sonic 3 & Knuckles" (and
the ring tether gone, which GAMEPLAY > PARTNER: SOLO already does,
[RING_TETHER.md](RING_TETHER.md)). This is how Chaotix moves its characters,
how that differs from S3&K, and what OPTIONS > GAMEPLAY > PHYSICS: S3K (Sonic 3
& Knuckles) changes. The option is off by default (ORIGINAL), and off the
game runs exactly as before.

Addresses are as in [CHARACTERS.md](CHARACTERS.md): `$88xxxx` is 68K code
in ROM at `xxxx`, `FFxxxx` work RAM, the character's object in `a6` (the
player's at `FFAD48` in a level), its stats record (`$88BE58`, CHARACTERS.md
section 3) in `a4`, its button record in `a5`. Speeds are in the game's
units: 8.8 fixed point (0x100 is one pixel a frame) for the ground speed
`+2C`, 16.16 for the X and Y velocity `+18`/`+1C`.

How it was found: the shared player code (`$889DF2`-`$88BE58`, a state
machine on object `+7`: 02 ground, 04 jump, 06 roll, 08 airborne, 0A/0C
holding the partner, 10 spin dash) and the routines it calls (`$88F334`
landing, `$88F4A2` slope factor, `$88B6C8` the move), disassembled from the
ROM; then measured with `chaotix_headless --peek-every` of the player's
object while scripted input runs, stands, jumps and spin dashes in BOTANIC
BASE 1 (`--stage 300:0:1:0:0:7:0`, Mighty, PARTNER SOLO so the tether does
not pull). The S3&K numbers are the Sonic Physics Guide's (Sonic Retro) for
Sonic 3 & Knuckles.

## 1. Chaotix against S3&K

Mighty is the reference character: his record is the closest to Sonic's.

| | Chaotix (Mighty) | where | S3&K (Sonic) |
| --- | --- | --- | --- |
| ground acceleration | 0x0C | record `+06` | 0x0C |
| friction, nothing held | 0x0C (= the acceleration) | record `+06`, `$889E68` | 0x0C |
| deceleration, pressing against | 0x80; a skid at once from 0x80 up (animation 0x1A), which runs until the character stops whatever is held | record `+08`, `$889FD8`, `$88A08E` | 0x80 while held; turns at 0 |
| **running top speed** | **none**: the acceleration is added for as long as the direction is held (measured: 7.5 px a frame after 160 frames, 11.7 after 270) | `$88A006`-`$88A01A` | **6 px** (0x600); above it (a slope, a spin dash) speed is kept, not added to |
| speed cap | 16 px per axis, on the move, not on the speed itself | record `+04`, `$88B72E` | 16 px (rolling, falling) |
| slope factor, running | 0x20 x sin | `$88F4A2` | 0x20 |
| gravity | 0x3800 (Knuckles 0x3C00) | record `+0A` | 0x3800 for everyone |
| jump | 0x680 along the surface's normal, on top of the ground speed | record `+16`, `$88B87C` | 0x680 (Knuckles 0x600), the same way |
| jump let go early | the rise cut to 3.5 px (0x380) | record `+14`, `$88A64A` | 4 px (0x400) |
| **air acceleration** | **0x10 (1/16 px) for every character**, no top speed | `$88A738`-`$88A778` (also `$88A5FC`, `$88A7C2`) | 0x18 (twice the ground's), only up to the top speed |
| **air, nothing held** | **slows by 1/16 px a frame**, to 0 below 1/32 px | same | keeps its speed |
| **air drag** | none | | x speed - x speed / 32 a frame while rising slower than 4 px |
| **landing** | the velocity projected on the floor: `x cos + y sin` of the floor's angle, from the integer part of each | `$88F3D6` | by angle: flat (0x00-0x0F) the X speed; slope (0x10-0x1F) the X speed if it is larger than the fall, else half the fall down the slope; steep (0x20-0x3F) all of the fall |
| rolling friction | 0x04 | record `+36` | 0x06 (half the acceleration) |
| rolling, pressing against | 3 x acceleration (0x24) | `$88A268` | 0x20, plus the friction |
| **rolling on slopes** | **0x20 x sin both ways** (the running factor) | `$88F4A2` | 0x50 downhill, 0x14 uphill |
| roll ends | at 0 | `$88A222` | below 0.5 px (0x80) |
| roll starts | with down pressed, faster than the acceleration | `$88A124` | down held, faster than 1 px (S3&K) |
| **spin dash charge** | **lost**: each press sets the charge to 0x16C (the sound request at `$88A910` overwrites `d0` before `$88A918` adds the step), and the next frame puts it back to the minimum, so it is always released at **8 px** | `$88A8D4`-`$88A940`, record `+18`/`+1A`/`+1C` | each press adds 1 px (2 revs), up to 12 px; the revs drain by 1/32 a frame; released at 8 + revs / 2 in half pixels |
| speed shoes | the acceleration doubled | status object `+34`, `$88A00E` | top speed, acceleration and friction doubled |

The rows in bold are what makes Chaotix feel unlike S3&K: no top speed (a
long run keeps gaining speed to 16 px a frame), little and uniform control
in the air that also brakes when nothing is held, slopes that do not speed
up a roll, and a spin dash that never charges. The numbers in the record --
acceleration, deceleration, gravity, jump -- are already S3&K's for Mighty
(and Bomb and Espio).

Measured, Mighty from standing in BOTANIC BASE 1 (`tests/CMakeLists.txt`,
`physics_*`):

| | ORIGINAL | S3K |
| --- | --- | --- |
| ground speed after holding right 160 frames | 0x780 | **0x600** (and stays) |
| X velocity 11 frames into a jump, right held | 0xBC00 | **0x11400** (0xC00 from the ground + 11 x 0x1800) |
| Y velocity on the 3rd frame after a 3-frame tap of jump | -0x38000 | **-0x40000** |
| short hop apex (that tap) | 42 px | 51 px |
| full jump apex | 94 px | 94 px (the same numbers) |
| spin dash, four more presses, released at once | 0x800 (then 0x7FC) | **0xB00** (then 0xAFA) |
| rolling friction | 4 a frame | 6 a frame |

## 2. What the option changes

Every change is made by a patch hook on the 68K (`runtime/physics.{h,cpp}`,
listed in `patches::kM68kHooks`) that changes a register, or the character's
object, just before the game uses it; no ROM byte and no stats record is
changed. The hooks are:

| hook | the game's instruction | with S3K |
| --- | --- | --- |
| `$88A006` / `$88A01A` (ground), `$88A446` / `$88A44E` (holding the partner) | the accelerating path's acceleration / the new ground speed | no more than the top speed; none added above it |
| `$88A63C`, `$88A778`, `$88A802` | the X change in the air, about to be added | S3&K's: twice the acceleration (four times with shoes) towards the held direction, up to the top speed; 0 with nothing held; then the air drag |
| `$88A64E` | the jump-release cap | 4 px (scaled for weaker jumps, below) |
| `$88F3E8` / `$88F400` | the floor's sine / the landing ground speed | S3&K's landing by angle (walls and ceilings, beyond 0x3F, keep the game's) |
| `$88F4E0` / `$88F4EE` | the sine / the slope factor, rolling only (state 06) | 0x50 downhill, 0x14 uphill |
| `$88A226`, `$88A234` | rolling friction and its compare | half the acceleration (characters with no rolling friction in their record keep the game's) |
| `$88A2A4` | the new rolling speed | 0 below 0.5 px, so the roll ends next frame (not in a forced roll, object `+24` bit 0) |
| `$88A8FE`, `$88A908` / `$88A918`, `$88A940` | the charge's decay, the press, the release | the decay is 1/32 of the charge above the minimum; the press adds the step to the charge, not to the sound's id; the release is rounded down to S3&K's half pixels |

### Each character

S3&K has one set of numbers for Sonic, Tails and Knuckles; Chaotix has a
record for each of its seven, and their differences (Heavy slow and heavy,
Charmy quick, Vector a slow starter) are what the characters are. So the
option takes S3&K's **rules** and keeps each character's own **numbers**:

- its acceleration, deceleration, gravity and jump strength are its record's
  (a character mod's `[Stats]` included, [CHARACTER_MODS.md](CHARACTER_MODS.md));
- the numbers S3&K derives from them are derived the same way: air
  acceleration twice the ground's, rolling friction half of it;
- the top speed is S3&K's 6 px scaled by the character's speed cap against
  Mighty's and Espio's 16 px (`physics::top_speed`), so the slow ones stay
  slow;
- the jump-release cap is S3&K's 4 px for every jump of 6 px or more (S3&K's
  Sonic and Knuckles both), and scaled down with weaker jumps
  (`physics::jump_release`), so it still cuts a short hop.

| | Mighty | Knuckles | Charmy | Vector | Bomb | Heavy | Espio |
| --- | --- | --- | --- | --- | --- | --- | --- |
| top speed | 0x600 | 0x540 | 0x480 | 0x480 | 0x300 | 0x240 | 0x600 |
| air acceleration (Chaotix: 0x10) | 0x18 | 0x14 | 0x1C | 0x0E | 0x18 | 0x08 | 0x18 |
| jump release (Chaotix) | 0x400 (0x380) | 0x400 (0x380) | 0x400 (0x600) | 0x3AA (0x400) | 0x400 (0x500) | 0x255 (0x200) | 0x400 (0x380) |
| rolling friction (Chaotix: 0x04) | 0x06 | 0x05 | - | 0x03 | - | - | 0x06 |

Mighty, Bomb and Espio are then S3&K's Sonic, number for number, on the
ground and in the air (Bomb with a lower top speed); Knuckles has S3&K
Knuckles' jump, with his own heavier gravity and slower acceleration.
Charmy's jump is his flight (state 2A), which the option does not touch.

### What it leaves alone, and why

- **Each character's own moves**: Knuckles' glide and climb, Charmy's
  flight, Vector's air dash, Mighty's and Espio's clinging, Bomb's and
  Heavy's moves. They have states of their own and their own numbers; S3&K
  has no equivalent for most of them (Knuckles' glide is close already).
- **The skid**: Chaotix's skid runs until the character stops; S3&K
  decelerates only while the direction is held. Both slow by 0x80, and the
  skid's animation and sound belong to it, so it is kept.
- **Starting a roll** (down pressed, faster than the acceleration) and
  **rolling against the motion** (0x24 against S3&K's 0x26): near enough.
- **The roll jump's locked air control** (S3&K takes air control away after
  jumping out of a roll): not done; Chaotix has none of the state for it.
- **The tiny X speed the game clears in the air** (below 1/32 px with
  nothing held, `$88A614`/`$88A750`/`$88A7DA`): an instruction the hooks
  cannot skip; it is less than a pixel a second.
- **The speed cap** of each record (16 px for Mighty): S3&K's cap is the
  same 16 px.
- **Everything that sets a speed itself**: springs, boosters, the
  slingshot, the tether's pull, Speed Slider's rails, the bosses, the
  attractions' scripted sections, Combi Catcher. None of them goes through
  the hooked instructions, so they work as they did; and the top speed only
  stops the held direction from adding more, so a speed they give is kept.
- **The tether**: its force and limit are the tether's (RING_TETHER.md);
  NORMAL, FOLLOW and SOLO behave as before, the characters they pull just
  move by S3&K's rules.
- **Where it applies**: the five attractions' levels (bosses included), as
  the tether options (`tether::in_scope`: game mode 0x18, zones 0-4). Not
  the lobby, TRAINING, INTRODUCTION, the bonus stage or the special stages,
  which keep the game's physics.

## 3. Fairness, records, other modes

- **TIME ATTACK** runs and their ghosts play with ORIGINAL, whatever the
  setting says (`physics::in_force`), as with the tether options: times and
  ghosts compare like with like, and a record is always the game's.
- **VS RACE** plays with ORIGINAL too: the online ghost plays the other
  side's game without its options (as the tether's, issue #203), so neither
  side has any, and the races are fair.
- **Netplay**: the host's setting, sent with its other settings
  (`physics=` in `NetSettings`; a host from before the option sends none,
  which is ORIGINAL).
- **RetroAchievements** are not earned while it is on ("PHYSICS CHANGED"),
  nor the program's own achievements, as with the tether options; a speedrun
  with it on is not kept as a best.
- **Recorded sessions** (`--record-input`) keep each change (`physics FRAME
  MODE` lines) and replay with them.
- **Save states** do not hold the setting (it is given before every frame,
  like the tether's), and nothing the hooks keep lasts beyond the routine
  they are in.

## 4. Settings and tests

- OPTIONS > GAMEPLAY > PHYSICS (also from the pause menu): ORIGINAL or S3K
  (the row's hint says "S3K: run, jump and roll as in Sonic 3 and Knuckles";
  "SONIC 3 AND KNUCKLES" does not fit a value on a phone held upright, and the
  menu's font has no "&"); a change applies from the next frame.
- `Config/chaotix.ini`: `[Physics]` `Mode = Original` or `S3K`.
- `chaotix_headless --physics original|s3k` and `--physics-at FRAME:MODE`.

The tests (`tests/CMakeLists.txt`, `physics_*`) measure the rows of the table
in section 1 with both settings, in lockstep; play BOTANIC BASE 1 with
random input to the golden frames of the build before the option with
`--physics original`; play two levels with random input with the option on
in lockstep; and play BOTANIC BASE 1 to its goal, Knuckles and Espio with
the tether as the game has it, with S3&K's physics, from a scripted input
(`tests/recordings/s3k_physics_bb1.txt`, found by a search that followed
the recorded run's path) -- the run hands over to the lobby.

## 5. Not determined

- Whether other code than the shared player code (the per-character routines
  at `$889CEE`/`$889D66`) moves a character on the ground or in the air in a
  way the hooks miss; the levels played with the option on showed none.
- Water: none of the attractions' levels was found to have any, and S3&K's
  underwater numbers are not used.
