# Controller rumble (issue #194)

The original game never rumbles a controller. OPTIONS > INPUT > RUMBLE adds
it from the outside: OFF (the default), LIGHT or STRONG, kept as `Rumble =
Off | Light | Strong` in `[Input]` of `chaotix.ini` (a file from before has
no such line and is OFF).

![OPTIONS > INPUT with RUMBLE](images/issue-194-rumble.png)

Once a pass round the main loop, after the frames it ran, the front end shows
`rumble::Detector` (`src/frontend/rumble.h`) the 68K's work RAM; the detector
says what happened since the last time it looked, and the front end calls
`SDL_RumbleGamepad` on the pads of the player it happened to. The detector
only reads. Nothing is written to the machine, so the game, its timing, save
data, recordings, netplay and the interpreter/recompiled lockstep are the same
with rumble on or off (the `rumble_*` tests below check this).

## What is felt

| Event | How it is seen | LIGHT (low, high motor; length) |
| --- | --- | --- |
| An enemy defeated | the score (`FFE00A`, long) goes up | 0x2400, 0x6000; 90 ms (a little stronger for several at once) |
| A boss defeated | the score goes up by 10000 or more | 0x9000, 0xB000; 450 ms |
| Hurt | a character's state (object byte `+7`) becomes `0x12` | 0x7000, 0x5000; 220 ms |
| Rings lost | the ring count (`FFE008`) goes down while a character is hurt | 0x3000 + 0x100 per ring, 0x8000; 180 ms + 4 ms per ring (up to 50 rings) |
| The tether pulled hard | the tether's force (`FFFCE2`) rises into a band | band 1: 0x1600, 0; 50 ms. Band 2: 0x2400, 0x1000; 70 ms. Past the limit: 0x4000, 0x2800; 110 ms |

STRONG is 1.75 times as strong (up to the motors' maximum) and 1.25 times as
long. A hit that also loses rings is one pulse, the stronger of each motor and
the longer of the two.

### Enemies: the score

Every badnik, when it is destroyed, adds 100 to the score and plays the
explosion: `addi.l #100,$FFE00A` followed by `move.b #$3F,d0` (or `#$AA`) and
the sound call, at some thirty places in the 68K code (`$894D76`, `$89C722`,
`$8A055C`, ...; found by searching the ROM for the instruction). Bosses add
10000 (`addi.l #$2710,$FFE00A` at `$8B284A`, `$8B3F64`, `$8B4C50`, `$8B64B2`,
`$8B8F90`) and one object 5000 (`$8A5D0E`). The only other writers are the
results screen's tally (`$8AAFF0`, `$8AB5AA`), which runs after the goal
(`FFFDC5` = 0xFF, left out), and the score being set when a game is loaded or a
stage started (a new scene, left out, below). So while a level is played a
rise of the score is enemies: 100 each, and 10000 or more is a boss.

Seen in the recorded run (`tests/recordings/finished_run_giant_ring.txt`):
three enemies at frames 2257, 2656 and 2773.

### Hurt: state 0x12

Both characters are objects, the player's at `[FFE034]`, the partner's at
`[FFE036]`, and byte `+7` is their state ([CHARACTERS.md](CHARACTERS.md),
[RING_TETHER.md](RING_TETHER.md)). Whatever hurts a character -- an enemy,
spikes, a boss -- calls the one routine at `$88FBB2` (52 calls in the ROM),
which ends at `$88FD28` with `move.b #$12,7(a0)`. So spikes are felt as any
other hit; telling them apart would mean following each caller, which is not
worth it. A character whose object changes (the Combi Catcher puts a new
partner in play) is a new character, not a hit.

### Rings lost

The ring count `FFE008` is a signed word. It goes down for other reasons too:
CALL (A) costs 10 rings and may take it below zero, CHAOS FORMS take one a
second, and a new level starts it at 0. None of those hurt anyone, so only a
fall while a character is in state 0x12 counts. In the recorded run, standing
still in the next level with 40 rings, the characters are hit and the count
goes from 40 to 0 on the same frame the state becomes 0x12 (frame 7780), and
later from 6 to 0 (frame 8504).

### The ring tether

`FFFCE2` is the tether's force: `4 x stretch + 1` (stretch in pixels past the
ring's 100 px rest length) up to 0x100, and -1 (0xFFFF) once it is past its
limit and one of the two is put back on the circle
([RING_TETHER.md](RING_TETHER.md)). It counts only with both characters in
play and the tether on (`FFFCEA` bits 0 and 2). The value 0x80 that the game
writes while the characters fall into a level, and the pulls of walking with
the partner a little behind (up to about 0xB0 in BOTANIC BASE 1), are below
the first band, so ordinary running is not felt:

| Band | `FFFCE2` | Stretch |
| --- | --- | --- |
| 1 | 0xC1-0xF0 | 48-59 px |
| 2 | 0xF1-0x100 | 60 px and more |
| 3 | 0xFFFF | past the limit |

A band is felt on the way up into it, once: the ring held taut is not felt
again until it has eased below that band, and the same band not again within
20 frames of the last pulse (a higher one at once, so a pull that keeps
growing gets stronger). In random play in BOTANIC BASE 1 (seed 7) the force
goes 0xD9, 0x100, 0xFFFF on frames 1824-1826, felt as bands 1, 2 and 3.

## When nothing is felt

The detector looks only while a level or the INTRODUCTION is being played:
game mode (`FFDFDE`) 0x18 or 0x58, not the attract demo (mode 0x38, or
`FFFCEA` bit 7, the demo's scripted buttons), and not paused -- the sound
driver's pause flag, Z80 RAM `1C10`, is non-zero while the game is paused
(`patches::kZ80Paused`). Outside that, and on the first frame of a new scene
(mode, zone or level changed), it only notes the values the next frame is
compared with, so nothing that changed meanwhile is felt: the score and rings
a level starts with, a ring already taut.

The front end adds its own: nothing with the menu open, the music player,
during rewind, or when the window has lost the focus (a pulse going is
stopped); and a save state loaded, a rewind step or a netplay session's start
or end makes the detector start again.

## Whose controller

The pads that drive a player are the ones CONTROLS gives them (a pad by
number, or with AUTO every pad the other player has not claimed).

- One player: every event on player 1's pads.
- Two players (`FFE05C` = 0x10): each character's hit and rings on its own
  player's pads, enemies and the tether on both (the score and the ring are
  shared, so who did it is not known).
- Netplay: each machine rumbles only its own pads, for its own character
  (host: the player's, joiner: the partner's) and the shared events. The
  detector looks at the game after each pass of the session, which may still
  be a prediction; a wrong guess may at worst be felt.

On Android, player 1's pulses go to the device's own vibrator when none of
their pads took them: a phone played on the touch screen (no pad at all), and
a handheld whose built-in controls are a pad without motors of its own. The
AYN Thor is one (issue #194, reported on 0.17.1, where nothing vibrated):
Android lists its controls as an "Xbox Wireless Controller" (vendor 0x2020,
product 0x0112) with no vibrator (`dumpsys input` gives it no `VIBRATOR`
class, so SDL's `InputDevice.getVibratorManager()` has no ids), SDL reports no
rumble for it (`SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN` false; `SDL_RumbleGamepad`
fails as unsupported), and the handheld's one motor is the device's vibrator
(`dumpsys vibrator_manager`, vibrator 0 with amplitude control). 0.17.1 only
used the vibrator with no pad at all, so the Thor felt nothing.

A pad counts as taking a pulse when SDL says it has motors and
`SDL_RumbleGamepad` accepts it. A pad with motors keeps its pulses to itself
(a Thor with an Xbox pad plugged in rumbles the Xbox pad, not the handheld),
and player 2 never gets the device's vibrator, which is player 1's
(`rumble::use_device_vibrator`). The vibrator is SDL's haptic device of its
own (`VIBRATOR_SERVICE`, in SDL's `SDLControllerManager.java`), opened the
first time it is wanted and driven with `SDL_PlayHapticRumble` at the stronger
motor's strength (a one-shot `VibrationEffect` of that amplitude); the app asks
for the `VIBRATE` permission, which is granted at install. Where a player's
pulses go is logged when it changes (`[rumble] player 1: pad "Xbox Wireless
Controller" has no motors, device vibrator`; on Android in `adb logcat`). iOS has
no such device in SDL (only controllers' own haptics), so on an iPhone or iPad
only controllers rumble. A computer's pads are only ever rumbled through
`SDL_RumbleGamepad`, as before.

Picking LIGHT or STRONG in the menu sends one sample pulse (a hit's) the same
way, so the strength can be felt and a controller that cannot rumble is found
out there and then; OFF sends nothing.

An autotest of the app (`--autotest`) never sends a pulse: it logs what it
would send (`[rumble] frame N: player P low .. high .. N ms (autotest: not
sent)`), so tests never shake a controller someone has plugged in.

## Tests

`--rumble-log` on `chaotix_headless` prints each event as
`rumble FRAME EVENT WHO AMOUNT low LOW high HIGH ms MS` and the number of
pulses at the end; `--rumble off|light|strong` (LIGHT by default) is the
setting.

- `tests/test_rumble.cpp` (no ROM): each event once per occurrence and not
  every frame; nothing while paused, in the demo, on the title, selection or
  special stages, on a new scene, or after `reset`; the results tally is not
  an enemy, CALL's rings are not lost, a new partner is not hurt; the tether's
  bands and cooldown; OFF asks for nothing and STRONG for more; which
  player's pads feel what, netplay included; the device's vibrator only for
  player 1 on Android when none of their pads took the pulse; the menu's
  sample.
- `tests/test_menu.cpp`: the RUMBLE row cycles OFF, LIGHT, STRONG; the setting
  is kept, and a file without it, or with a value it does not know, is OFF;
  LIGHT and STRONG picked send a sample, OFF none.
- ROM tests (`rumble_*` in `tests/CMakeLists.txt`): the recorded run's three
  enemies, two hits and their 40 and 6 rings at the frames above, lockstep
  bit-identical; STRONG and OFF; the partner's hit felt by player 2 in a
  two-player game; the tether pulled hard and past its limit; the attract demo
  pulling the tether hard and nothing felt; a score that rises while paused
  not felt (and felt unpaused); and with rumble on, random play gives exactly
  the frames of the golden hashes recorded before rumble existed.
