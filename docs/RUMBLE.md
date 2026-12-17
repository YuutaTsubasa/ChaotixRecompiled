# Controller rumble (issue #194)

The original game never rumbles a controller. OPTIONS > INPUT > RUMBLE adds
it from the outside: OFF (the default), LIGHT or STRONG, kept as `Rumble =
Off | Light | Strong` in `[Input]` of `chaotix.ini` (a file from before has
no such line and is OFF).

![OPTIONS > INPUT with RUMBLE](images/issue-194-rumble.png)

Once a pass round the main loop, after the frames it ran, the front end shows
`rumble::Detector` (`src/frontend/rumble.h`) the 68K's work RAM and the sound
requests the game made in those frames; the detector says what happened since
the last time it looked, and the front end calls `SDL_RumbleGamepad` on the
pads of the player it happened to. The detector only reads. Nothing is written
to the machine, so the game, its timing, save data, recordings, netplay and
the interpreter/recompiled lockstep are the same with rumble on or off (the
`rumble_*` tests below check this).

The sound requests: every sound or music the 68K asks for goes through one
routine, `$8F6E76`, which the runtime already hooks at `$8F6E8A`
(`patches::kSoundRequest`, the same in the interpreter and the recompiled
code). While RUMBLE is on the hook also notes, in `Machine::sound_calls` (on
the host, not in the machine or its save states), the id with the address the
call returns to and the caller's `a0` and `a6`. The front end drains it every
pass; a save state loaded, a rewind step and a netplay resimulation empty it.
With RUMBLE OFF nothing is noted. `chaotix_headless --sound-log` prints them
(`soundcall FRAME ID from ADDR a0 .. a6 ..`), which is how the events below
were found.

## What is felt

| Event | How it is seen | LIGHT (low, high motor; length) |
| --- | --- | --- |
| An enemy defeated | the score (`FFE00A`, long) goes up | 0x2400, 0x6000; 90 ms (a little stronger for several at once) |
| A boss defeated | the score goes up by 10000 or more | 0x9000, 0xB000; 450 ms |
| Hurt | a character's state (object byte `+7`) becomes `0x12` | 0x7000, 0x5000; 220 ms |
| Rings lost | the ring count (`FFE008`) goes down while a character is hurt | 0x3000 + 0x100 per ring, 0x8000; 180 ms + 4 ms per ring (up to 50 rings) |
| The tether pulled hard | the tether's force (`FFFCE2`) rises into a band | band 1: 0x1600, 0; 50 ms. Band 2: 0x2400, 0x1000; 70 ms. Past the limit: 0x4000, 0x2800; 110 ms |
| Towards the screen (`approach`) | a character's state becomes `0x14` with a return to come | 0x5000, 0x2400; 400 ms |
| A spring (`spring`) | sound 0x2F from a spring | 0x2000, 0x5800; 80 ms |
| A monitor broken (`monitor`) | sound 0x2E from a monitor's contents | 0x2C00, 0x4000; 70 ms |
| Into a giant or bonus ring (`warp`) | sound 0x33 from the jump into the goal's giant ring, 0x6D from the warp to the special stage, 0x46 from the bonus stage's ring | 0x5800, 0x3800; 420 ms |
| The partner thrown (`throw`) | sound 0x43 from the throw | 0x3400, 0x2000; 110 ms |
| A spin dash revved (`spindash`) | sound 0x6C from a rev | 0x1000, 0x2400; 60 ms |
| A boss's explosions (`explosion`) | sound 0x40 from the explosion object, 0x41 from the final battle's | 0x6800, 0x7800; 130 ms, at most one every 12 frames |
| The Combi Catcher's capsule exploding (`capsule`) | sound 0x38 from the capsule | 0x4400, 0x5800; 110 ms |
| A bumper (`bumper`) | sound 0x3A from the special stage or the lobby's selector, 0x58 from the bonus stage's blocks | 0x2800, 0x6000; 90 ms |
| A mine (`mine`) | sound 0x2E (bomb) or 0x2C (spiked ball) from the special stage, 0x2C from the bonus stage's spikes | 0x7000, 0x4800; 200 ms |
| Leaving a stage (`leave`) | sound 0x47 (COURSE OUT) from the special stage, 0x6D from the bonus stage's EXIT | 0x4000, 0x2000; 350 ms |
| The lobby's dash panel (`dash`, `launch`) | sound 0x4D as it starts to carry the two, 0x3C as it throws them | held: 0x1800, 0x0C00; 150 ms every 4 frames. Launch: 0x6000, 0x5000; 300 ms |
| TECHNO TOWER's driller drilling a wall (`drill`) | the drill car's state (object word `+2A`) is 0x10 | held: 0x2400, 0x3400; 150 ms every 4 frames |
| The driller blowing up (`drillblast`, then `explosion`) | sound 0x3B from the explosion object while the drill car breaks down (state 0x14) | the first: 0x9000, 0xA000; 400 ms. The rest as a boss's explosions |
| TECHNO TOWER's lift moving (`lift`) | the lift's state (object 0x84, word `+2A`) is 0xC or 0x24 | held: 0x1400, 0x0C00; 150 ms every 4 frames |
| MARINA MADNESS's ships lowered (`ships`) | the switch's state (object 0x234, word `+2C`) is 0x14 or 0x18 | held: 0x1C00, 0x1000; 150 ms every 4 frames |
| AMAZING ARENA's weighted spring pressed (`press`, then `launch`) | its state (object 0x38, word `+2A`) is 4 with both on it (byte `+2D` = 2); sound 0x52 as it throws them | held: 0x1800, 0x2000; 150 ms every 4 frames. Launch: as the dash panel's |
| AMAZING ARENA's saucer carrying the two (`saucer`) | its state (object 0x1C, word `+2A`) is 8 or 0x18 | held: 0x1000, 0x0C00; 150 ms every 4 frames |
| A switch pressed (`switch`) | sound 0x4A from a switch | 0x1800, 0x2800; 60 ms, once a press |
| A small bridge giving way (`crumble`) | sound 0x31 from the bridge (object 0x9C) as it breaks | 0x2800, 0x3800; 90 ms |
| Bouncing on the tether below the other (`bounce`) | one of the two in the air below the other, who holds on, as the tether's force rises to 0x18 | 0x1C00, 0x0800; 60 ms |

STRONG is 1.75 times as strong (up to the motors' maximum) and 1.25 times as
long. A hit that also loses rings is one pulse, the stronger of each motor and
the longer of the two. No pulse is longer than 525 ms (a warp at STRONG).

The same event for the same character is not felt again within a few frames
(`rumble::cooldown`): 8 for springs, bumpers, mines and the capsule, 4 for
monitors and spin dash revs, 8 for a bridge giving way, 16 for a bounce, 12 for explosions, 30 for warps, leaving, the
launch, the driller blowing up and towards the screen. Two springs at once (both characters) are one
pulse each, and a boss's chain of explosions, one every 8 frames, is a beat
of one every 16 rather than a buzz.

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

### Towards the screen: state 0x14

State `0x14` is "away": out of play, at `$88FECE`, with the object's word
`+32` how fast it comes back (`0x400 / d0`). When a character is hit with no
rings to lose, the other one is sent away (`$88FCB2`) and drawn larger and
larger as it falls towards the camera (its scale byte goes 0xFC, 0xD8, 0xB0,
0x88 over a second) before it comes back from the top of the screen. That is
felt, by the player of the character sent away. The Combi Catcher's and
SOLO's away for good (`+32` = 0xFFFF) and the jump into a giant ring (`+32` =
0, felt as a warp) are not. Random play in BOTANIC BASE 1 (seed 3): the
player is hit at 3629 and the partner sent towards the screen.

### Told by their sound

The rest are told by the sound the game asks for and where it asks from
(`rumble::kSites`): the id alone is not enough (0x2F is a spring and a jump,
0x2E a monitor and the bonus stage's speed signs). For a character's event
the caller's `a0` or `a6` is that character's object, so it is felt by that
character's player; anything else is everyone's.

| Event | Id at return address | Code | Seen at |
| --- | --- | --- | --- |
| spring | 0x2F at `$89AF4C`, `$8A3A0E`, `$8A4CD2` (`a0` the character) | the springs, then `$88FB26` launches `a0` | recorded run: 1704 player, 1712 partner, 2297, 2301 |
| monitor | 0x2E at `$894B72`, `$894B94`, `$894BB4`, `$894BD4`, `$894BF4`, `$894C14`, `$894C32`, `$894C52`, `$894C5E`, `$894C6A`, `$894C8A` (`a0` the breaker) | the contents of each kind of monitor, `$894B68`-`$894C84` | recorded run: 2643 |
| warp | 0x33 at `$8907FC` (`a0` the character) | the jump into the goal's giant ring, `$8907F4`; then state 0x14 | recorded run with 50 rings (`--poke 3100:E009:32`): 3425 |
| warp | 0x6D at `$890DD8` | after the tally, the warp to the special stage (`$890DD2`, when `$2E` is set; otherwise music 0x13 at `$890DFC`) | the same: 4048, white flash at 4114 |
| warp | 0x46 at `$89296E` | the bonus stage's ring (`$892968`, then `jsr $8BCC9A`) | `bonus_stage_from_a_level` run: 1001 |
| throw | 0x43 at `$88BD9C` (`a6` the thrower) | `$88BD94`: the held one (`[FFFCEC]`) is given the thrower's speed, state 8, animation 0x36 | random play (seed 3): 1142 |
| spindash | 0x6C at `$88A122` (first rev), `$88A918` (each more) (`a6` the character) | the spin dash | random play (seed 3): 2873; the INTRODUCTION: 2981 |
| explosion | 0x40 at `$8BCBDA` | the explosion object (`$8BCB82`, its sound from `$25(a6)`), BOTANIC BASE 5's boss beaten | 4405-4696, every 16 then every 8 frames |
| explosion | 0x41 at `$894498` | the final battle's boss beaten (`$894492`) | `--zone-tour 16:0:2:7:6 --poke 2400:B1EF:28`: 2432-2655, every 32 frames |
| capsule | 0x38 at `$8A96E2` | the Combi Catcher's capsule (`$8A96DC`), every 16 frames before it opens (0x65 at `$8A96C6`) and lets its character out | the INTRODUCTION: 3648-3712, Espio out at 3952; the lobby: 2711-2807 |
| bumper | 0x3A at `$885BA2` | the special stage's bumpers | stage 0 (seed 1): 2736; stage 5: 1192 |
| bumper | 0x3A at `$8A7C24` | the lobby's selector, the star the two hit to spin the attraction screens (`$8A7C1E`); its roulette's ticks (0x39 at `$8A7E0A`, `$8A7EBA`) are not felt | walking right in the lobby: 1326 |
| bumper | 0x58 at `$8BDB44`, `$8BDB8C`, `$8BDC14`, `$8BDC3C`, `$8BDC60` | the bonus stage's blocks that throw the character back (`$30(a2)` = -4) | from a level: 1517; stage select (seed 1): 678 |
| mine | 0x2E, 0x2C at `$885BA2` | the special stage's bombs (they explode) and spiked balls (rings lost) | stage 0: 2362 (bomb); stage 5: 1696 (spiked ball) |
| mine | 0x2C at `$8BDA60` | the bonus stage's spikes, 10 rings lost (`$8BDA58`) | stage select (seed 1): 796 |
| leave | 0x47 at `$885BA2` | the special stage's COURSE OUT | stage 0: 3165 |
| leave | 0x6D at `$8BE0FA` | the bonus stage's EXIT | from a level: 2153 |
| dash | 0x4D at `$8A8EBE` | the lobby's dash panel starts to carry the two (`$8A8EB6`; 0x6C at `$8A8E8E` 60 frames before, as they land on it, is not felt) | walking right in the lobby: 1792 |
| launch | 0x3C at `$8A8F16` | at the end of its run (x 0x1158) it throws them into the sky (`$8A8F0E`) | the same: 1898; they land in SPEED SLIDER at 1989 |

The special stage asks for all of its sounds from one place: the SH-2 runs
it and the 68K passes its requests on at `$885B9C`, so they all return to
`$885BA2` and there the id tells them apart. Its rings (0x2D, 0x69), jumps
(0x44, 0x5F), start count (0x56), time-out (0x58) and low-ring warning (0x36)
are not felt.

The bonus stage's score item adds 500 (`$8BDAE6`, right after 0x2E at
`$8BDADE`): a rise of the score that is not an enemy, so it is taken off the
score's rise.

The dash panel is held: after 0x4D a `dash` pulse every 4 frames, each 150 ms
(so the next comes before it ends), until the launch, which is one stronger
pulse. It stops with the launch, a new scene, the game paused, the menu, the
music player, rewind, the window losing the focus, or after 300 frames
whatever happens (the panel's run takes 106).

Spin dash and throw are felt only by the person playing that character: in
a one-player game the computer's partner copies the player's buttons 16
frames late, and its spin dash would be the player's felt a second time
(`Hit::own_only`).

### TECHNO TOWER's driller

Issue #194's third list: the drill car in TECHNO TOWER 5 (`--stage
300:3:5:...`, inside the tower, at x 0x1B1, y 0xEE3 in its object layout),
which the two climb on and ride through a wall of four blocks. It is object
0x128 (`$8994CC`; the object table at `$891D72`, the level's objects in the
list that starts at `FFE02C`, next at `+0`, id at `+6`, run by `$891D2A`).
Its state is the word `+2A`:

| State | What it does | Sound |
| --- | --- | --- |
| 0 | waits for the player to land on it | 0x4E at `$89958E` as they do |
| 4, 8 | waits for the partner, then starts | |
| 0xC | drives right (4 px a frame) | |
| 0x10 | drills the wall: within 0x40 px of it, it stops, shakes and throws up debris until its four blocks are gone (some 510 frames) | 0x4F at `$899724` once as it starts; nothing more |
| 0x14 | breaks down: the wall falls, it shakes and burns, an explosion beside it every 30 frames, for 180 frames | 0x6A at `$8997DA` every frame; 0x3B at `$8BCBDA` from each explosion |
| 0x18 | a wreck, for good | |

Drilling asks for no sound to go by, so it is read from the state: the
detector looks for the object with id 0x128 in the list every frame (at most
256 steps, objects only in the upper half of work RAM) and while its state is
0x10 a `drill` pulse comes every 4 frames, each 150 ms, as the dash panel's.
It stops as soon as the state changes (the pulse going ends within 150 ms),
the drill car is gone from the list, a new scene, a pause and the rest above,
or after 900 frames whatever happens; it is held again only once the drill
car has stopped drilling and started again.

Blowing up is told by the explosion object's sound 0x3B from `$8BCBDA` while
the drill car is in state 0x14 (or was on the frame before: its last
explosion comes as it turns into a wreck): the first is `drillblast`, the rest
are `explosion` beats (12 frames apart at least, so two at once are one). The
same sound from the same place without a drill car breaking down is not felt:
TECHNO TOWER 4's missile turret (object 0x2B0, "LOCK ON") asks for it too.

The two both ride it, so both feel it, in two-player games and netplay too
(`Who::Both`, as the dash panel). Riding it to the wall is not felt. With the
two put beside it at x 0x170, y 0xEC0 on frame 1000 and a jump onto it
(`rumble_techno_towers_driller_drills_and_blows_up`): on at 1096, drilling
from 1602 to 2114, breaking down from 2115, explosions at 2145 (felt as
`drillblast`), 2175, 2205, 2235, 2265 and 2295, a wreck from 2295 (its last explosion on that frame).

### Issue #194's third list

Felt by both (`Who::Both`): the two ride the machines together, and the
switches and the tether are the pair's.

Machines that carry the two are held as the driller is (`kHeldObjects`,
found in the same list of objects): a pulse every 4 frames, each 150 ms, while
the machine's state says it moves; it stops when the state changes, a new
scene, a pause and the rest above, or after 600 frames whatever happens.

| Event | Object | States held | Sounds (not what is read) |
| --- | --- | --- | --- |
| lift | 0x84 (`$898B42`), TECHNO TOWER's capsule lift, at x 0x620, y 0xC65 in levels 1-5 | `+2A` 0xC (going one way) and 0x24 (the other) | 0x66 every frame at `$898CFE`, `$898F1E` while it moves; 0x6A as it stops (`$898DA0`, `$898FC0`) |
| ships | 0x234 (`$8A5720`), MARINA MADNESS's switch that lowers the ships | `+2C` 0x14 and 0x18, from its sound 0x64 (`$8A591A`) until 0x68 (`$8A59E6`), some 130 frames; 8 is waiting, 0xC-0x10 the switch going down, 0x1C-0x20 done | 0x4A as it is pressed (`$8A5870`, felt as a switch) |
| press | 0x38 (`$89DAE0`, put up by 0x34), AMAZING ARENA's weighted spring | `+2A` 4 (pressed) while its count, byte `+2D`, is 2: it sinks under the two (32 frames) and throws them (`$89DCBC`, sound 0x52 at `$89DCF2`, felt as `launch`); with one it rises back to 0, not felt | 0x51 every frame in state 4 (`$89DC02`), sinking or rising |
| saucer | 0x1C (`$89DD98`), AMAZING ARENA's floating saucer | `+2A` 8 (carrying the two along its track) and 0x18 (carrying them back); 4 and 0x14 are its 120 frames at each end, 0, 0xC, 0x10, 0x1C waiting | 0x53 every 60 frames while it moves (`$89DEE2`, `$89E0C0`) |

Switches all ask for sound 0x4A: the floor switches that stay down (objects
0x6C, 0x70: `$8982BC`, `$8983EC`), the wall buttons (0x148-0x154: `$89BD4C`,
`$89BE20`, `$89BEF4`, `$89BFC8`; AMAZING ARENA's light switches 0x23C-0x248,
which object 0xC puts up and which set `FFC21D` bit 5: `$89FB60`, `$89FC34`,
`$89FD08`, `$89FDDC`), the toggle (0x188: `$89C604`, `$89C668`) and MARINA
MADNESS's ship switch (`$8A5870`). A wall button sounds every frame it is
pushed, so a switch is felt once and again only after 8 frames without its
sound (the cooldown starts again with each). 0x4A from object 0x10
(`$89357A`, every 8 frames, no switch) and from the lobby's choice
(`$8A8C1A`, `$8A8C30`) are not felt.

The bonus stage's items (`$8BD918`, by their kind `$24(a6)`): its springs
(0x2F at `$8BD9B0`) are springs; its monitors -- ten rings (0x2D at
`$8BDAB0`), 500 points (0x2E at `$8BDADE`) and the two pictures that set
`FFFDD6` and `FFFDD7` (0x5E at `$8BDB70`, `$8BDBA0`) -- are monitors. Its
UP and DOWN signs (0x2E at `$8BDAFE`, `$8BDB1A`) and blue blocks (0x31 at
`$8BDB58`) are not felt.

In play (the ROM tests): the lift held from 1289 to 1417 (its sound
1290-1418), the ships from 1234 to 1362 (0x64 at 1236, 0x68 at 1365), the
weighted spring from 1061 to 1089 and its launch at 1093, the saucer from
1106 to 1366, a light switch pushed for 40 frames (its sound 1301-1340)
felt once at 1301.

The small bridge that gives way (issue #194's third list, "the tutorial
stage"): object 0x9C (`$89AD3C`), a short bridge between two rock walls in
ISOLATED ISLAND (`--stage 300:6:2:...`, x 0x830, y 0x270; TRAINING has it
too). While a character stands on it curled up (its status word `+24` bit 4)
it breaks (state 4, `$89ADF6`): its picture goes, pieces fall, and it asks
for sound 0x31, returning to `$89AE06`; that is felt as `crumble`, a short
crack. 0x31 is also the bonus stage's blue blocks' sound (`$8BDB58`) and the
falling platforms' elsewhere (objects 0x140, 0xB8, 0x144), which are not
felt. With the two held beside it until it is loaded and then put on it
curled up (`rumble_isolated_islands_bridge_gives_way`), it gives way at 1246.

A bounce on the tether: when one of the two hangs below the other -- the
partner below Knuckles climbing a wall, or below a character standing on a
ledge -- it bobs on the ring, and the tether's force (`FFFCE2`) goes from 0
up to 0x19-0x3D about every 37 frames as it catches it. A `bounce` is felt
as the force rises to 0x18 while one of the two is in the air (state 8) more
than 0x20 px below the other, who stands, clings or climbs (states 2, 0x20,
0x26, 0x28, 0x32), at most one every 16 frames. Far below the tether's own
bands (0xC1 and up), so the two are not felt together. Random play in
BOTANIC BASE, SPEED SLIDER, AMAZING ARENA, TECHNO TOWER and MARINA MADNESS
(27 runs of 2800 frames) gave 11 bounces besides, every one a character
caught by the tether in the air below the other (pictures checked); the
BOTANIC BASE 1 run with Knuckles climbing gives one every 34-40 frames for
as long as Espio hangs (1879-2288).

### Looked for and left out

- The special stage's goal or a warp ring out of it: the stage is cleared
  when its LIMITS count reaches the target (SDRAM `0x7DF1`, `0x7DF2`), and no
  sound of its own was found for it in random play with the count set one
  short (stages 0, 1, 3 and 5, seeds 1-6); only the results screen's sounds
  (0x5C, 0x6D) after it, which are not play. Leaving it by COURSE OUT is felt.
  An unidentified 0x42 from `$885BA2` (stage 0 seed 3 at 1510, stage 1 at
  1302) is not felt.
- The other bosses' explosions: BOTANIC BASE 5's and the final battle's are
  checked; the other attractions' bosses use the same explosion object
  (0x40 at `$8BCBDA`), so they should be felt the same, but were not played.
  Their 10000 points are felt as before.

## When nothing is felt

The detector looks only while a level, the lobby, a special or bonus stage
or the INTRODUCTION is being played: game mode (`FFDFDE`) 0x18 or 0x58 (and
0x20 and 0x50, the special and bonus stages from the stage select, for their
sounds only), not the attract demo (mode 0x38, or
`FFFCEA` bit 7, the demo's scripted buttons), and not paused -- the sound
driver's pause flag, Z80 RAM `1C10`, is non-zero while the game is paused
(`patches::kZ80Paused`). Outside that, and on the first frame of a new scene
(mode, zone or level changed), it only notes the values the next frame is
compared with, so nothing that changed meanwhile is felt: the score and rings
a level starts with, a ring already taut, the sounds of that frame.

The front end adds its own: nothing with the menu open, the music player,
during rewind, or when the window has lost the focus (a pulse going is
stopped); and a save state loaded, a rewind step or a netplay session's start
or end makes the detector start again.

## Whose controller

The pads that drive a player are the ones CONTROLS gives them (a pad by
number, or with AUTO every pad the other player has not claimed).

- One player: every event on player 1's pads.
- Two players (`FFE05C` = 0x10): each character's hit, rings, spring,
  monitor, jump into the giant ring, throw, spin dash and trip towards the
  screen on its own player's pads (the character in the call's `a0` or `a6`,
  or whose state changed); enemies, the tether, explosions, the capsule, the
  warp to the special stage, the bonus stage's ring and everything in the
  special and bonus stages and the lobby (bumpers, mines, leaving, the dash
  panel), and TECHNO TOWER's driller, on both (the score and the ring are
  shared, and the stages, the lobby and the driller move the two together).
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
  every frame; sounds told by where they come from and whose they are, and
  not on the first frame; the computer's partner's spin dash not felt;
  explosions a beat, not a buzz; the dash panel held to its launch and
  stopped by a pause, a new scene, `reset` or its time; towards the screen
  felt, away for good and into the giant ring not; the special and bonus
  stages felt in any mode, never in the demo, menus or paused; the bonus
  stage's 500 points not an enemy; nothing while paused, in the demo, on the title, selection or
  special stages, on a new scene, or after `reset`; the results tally is not
  an enemy, CALL's rings are not lost, a new partner is not hurt; the tether's
  bands and cooldown; OFF asks for nothing and STRONG for more; which
  player's pads feel what, netplay included; the device's vibrator only for
  player 1 on Android when none of their pads took the pulse; the menu's
  sample; the driller held while it drills (found wherever it is in the
  object list) and stopped at once when it stops, when it leaves the list or
  its slot is another object's, by a pause, a new scene, `reset` or its
  time, and held again after; its first explosion a heavy knock, the rest a
  beat, two at once one, the last as it turns into a wreck, and the same
  sound without a driller breaking down nothing; a list that loops does not
  hold the detector up; both who ride it feel it. The third list: TECHNO
  TOWER's lift, MARINA MADNESS's ships, AMAZING ARENA's saucer held while
  their state says they move (no stronger than the driller), stopped by a
  new scene, a pause or their time, and not by another object in that
  state; the weighted spring held only while both press it, then its
  launch; a switch held down felt once, pressed again felt again, 0x4A from
  what is no switch not; the bonus stage's springs and monitors, not its
  signs or blocks; a bounce on the tether felt each time it catches the one
  below (either of the two), not too soon after, and not side by side,
  jumping, both in the air or without the tether; the small bridge giving
  way, and 0x31 from anything else not.
- `tests/test_menu.cpp`: the RUMBLE row cycles OFF, LIGHT, STRONG; the setting
  is kept, and a file without it, or with a value it does not know, is OFF;
  LIGHT and STRONG picked send a sample, OFF none.
- ROM tests (`rumble_*` in `tests/CMakeLists.txt`): the recorded run's three
  enemies, two hits and their 40 and 6 rings at the frames above, lockstep
  bit-identical; STRONG and OFF; the partner's hit felt by player 2 in a
  two-player game; the tether pulled hard and past its limit; the attract demo
  pulling the tether hard and nothing felt; a score that rises while paused
  not felt (and felt unpaused); and with rumble on, random play gives exactly
  the frames of the golden hashes recorded before rumble existed. Then the
  second list, each at the frames in the table above: springs and a monitor
  (the recorded run), the giant ring and its warp, a throw, a spin dash and
  the partner towards the screen, BOTANIC BASE 5's and the final battle's
  explosions, the special stage's bomb, bumper, COURSE OUT and spiked ball,
  the bonus stage's ring, block, EXIT and spikes, the lobby's selector and
  dash panel (and nothing after the launch), the lobby's and the
  INTRODUCTION's capsule; most with lockstep. The third list: TECHNO TOWER
  5's driller drilling from 1602 to 2114 and blowing up from 2145 (exactly
  135 pulses, nothing while it is ridden to the wall; lockstep), and nothing
  of it from TECHNO TOWER 1's lift with Knuckles running into its walls, nor
  from TECHNO TOWER 4's missile turret's explosions (the same sound from the
  same place). Issue #194's third list: TECHNO TOWER 1's lift held from
  1289 to 1417 (33 pulses, lockstep); MARINA MADNESS 4's switch at 1112 and
  its ships from 1234 to 1362 (34); AMAZING ARENA 5's weighted spring
  pressed from 1061 and thrown at 1093, three times (27); its saucer from
  1106 to 1366 (67); AMAZING ARENA 1's light switch pushed 40 frames, felt
  once at 1301; the bonus stage's springs (1898, 2098), its picture (2590),
  ten rings (2904) and 500 points (830); Espio bouncing below Knuckles in
  BOTANIC BASE 1 from 1879 to 2288 (12 bounces), and in the tether test
  two bounces around its pulls; ISOLATED ISLAND's bridge giving way at 1246,
  and the bonus stage's blue block (the same sound) not felt.
  `rumble_on_and_off_play_the_same_*` runs the
  lobby, a special stage, the INTRODUCTION, the driller, the lift, the
  ships, the weighted spring, the saucer, the light switch, the bounces and
  the bridge with rumble STRONG and with it off, and compares the whole machine's
  fingerprint every 50 frames.
