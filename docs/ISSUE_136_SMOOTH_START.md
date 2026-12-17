# The glide into a level's start (issue #136)

As a level begins, the two characters circle a purple whirlwind. On one frame
the whirlwind is gone and the game puts both at their start point. The 32X
original does the same, and it does it at every aspect ratio, not only in
widescreen. With OPTIONS > VIDEO > SMOOTH START on (the default), the picture
shows them sliding there over 16 pictures instead, about a quarter of a
second.

![Botanic Base 1 from the frame the whirlwind goes, every second frame: SMOOTH START off (top) and on (bottom)](images/issue-136-smooth-start.png)

## What the game does

Measured in Botanic Base 1 with Knuckles and Espio (`chaotix_headless --stage
300:0:1:0:2:7:0 --sprites-log ...`):

- **While circling,** the characters are drawn by the scaled blitter, their
  depth shown as their scale. A scale is a step in 8.8, so a larger number
  draws smaller. On the last picture Knuckles is at (198, 72) with scale
  0x176, about two thirds of his size, and Espio is at (122, 88) with scale
  0x8A, nearly twice his size.
- **On the next picture** both are drawn unscaled on the ground: Knuckles at
  (184, 112), Espio at (136, 101). That is 40 pixels down for Knuckles.
  - In the game's objects (`FFAD48`, `FFAE08`, +8 X and +C Y) the positions
    are set in one frame.
  - The interpreter and the recompiled code agree, so this is the game's own
    code, not the port.
- **Other levels** are the same, with other places. In Marina Madness 1 the
  characters jump from the screen's edges to its middle, 118 pixels. Some
  levels (the fourth of the first zones) start the characters where they
  land, and nothing jumps.

## How the glide is drawn

The 32X sprite recorder (`runtime/sprite_record.*`, docs/SPRITES_32X.md)
already lists every draw of a picture. The sprite replacement composes a
picture again from that list (`SpriteLayer::compose`). The glide uses the
same path, with the characters' draws put elsewhere
(`runtime/start_glide.*`):

1. **Finding the characters.** They are the draws with a colour offset:
   0x12 for the player's, 0x24 for the partner's. A character's place is its
   first draw's hotspot and scale. Its other draws (Espio is two graphics at
   one hotspot, a second set) move and scale with it.
2. **Finding a jump.** A jump is a picture where a character drawn scaled in
   the picture before is now drawn unscaled. Its scale must have changed by
   at least 0x10, and its place by at least 6 pixels.
   - In play the partner is scaled too, as it comes back from the
     background, but its scale steps by 2 to 4 a frame to 0x100.
   - Random play through all five zones, levels 1 to 5, at 4:3 and
     widescreen: every level start found once per character, and nothing in
     play.
3. **Drawing the glide.** For the next 16 pictures each character is drawn
   at a mix of where it was and where the game has it. The mix eases in and
   out (smoothstep).
   - The scale is mixed too: Knuckles grows from his far size as he lands.
   - A character drawn larger than life was nearer than the whirlwind, and
     hidden in it. Espio, in Botanic Base, starts at his own size rather
     than as a giant popping out of the whirlwind.
   - A character that was falling (drawn scaled at one X for 4 pictures or
     more, never rising or growing larger) keeps the size it was drawn at
     and goes on falling: ISOLATED ISLAND, below.
4. **Composing.** Each moved draw is composed like a replaced one.
   - Its original pixels are taken away, and what lay under them shows.
   - It is drawn again at the new hotspot and scale by the host-side
     blitters, in its place in the list.

The recorder follows frame buffer writes, which composing needs, only while
a glide can come. That is from a picture with a character drawn scaled to
the end of a glide. The rest of the time the option costs only the
recording, about 2% of a frame.

## What it does not change

The machine never sees the glide. Its frame buffers, registers, the
characters' positions and the timing are the original ones:

- With and without SMOOTH START, `--state-hash-every 1` gives the same hash
  on every frame except the 15 pictures of the glide. That hash includes the
  output picture, and it agrees again from the first frame after the glide.
  A difference in the machine would have carried on.
- `--lockstep` stays bit-identical with the glide on.

Replays, ghosts, netplay and speedrun timing are therefore unaffected. A
netplay peer with the option off sees the original jump.

`chaotix_headless --start-glide` turns it on for tests. The run ends with
`start glide: N glide(s), M pictures composed`.

## WORLD ENTRANCE

Reported on 0.16.2: the entrances in levels looked better, but in WORLD
ENTRANCE the character still jumped a bit.

![Back in WORLD ENTRANCE after the finished-run recording's level, one character, every second frame from 4862: SMOOTH START off (top) and on (bottom)](images/issue-136-world-entrance.png)

### The ways into the lobby

Each was run headless with SMOOTH START on, at 4:3 and widened (53 px):

- **Two characters** (a new lobby, `--stage 300:7:0:0:2:7:0`; back after a
  level, the finished-run recording with Charmy as partner; after losing
  every life in a level; a widened lobby): the whirlwind, as at a level's
  start. The game puts the pair down in the air at (184, 112) and (136, 104)
  and they fall about 60 px to the floor. This already glided on 0.16.2, and
  its frames are unchanged. The fall and the landing after it are the
  game's own, as they are after any jump.
- **One character** (back after the finished-run recording's level, where
  player and partner are the same character, Bomb): it falls from the sky,
  drawn scaled from 0x2A (far above, large) to 0xE6, and is put down at
  full size 30 px lower (frame 4864, (160, 82) to (168, 112)). This is the
  one that jumped.

### Why the single character jumped

The picture it is put down in (frame 4863) holds its draws twice: at the
place where it lands, and at Y 512 scaled 0x10, the end of its fall
projected far below the screen (clipped away, bar a stripe at the left
edge for one picture, as in the original). The glide took the first draw as
the character's place:

- in that picture, the place at Y 512 was scaled, so no jump was seen;
- in the next, the jump was from Y 512 at full size, so the character was
  drawn below the screen for most of a quarter second and then came up
  from the bottom. With SMOOTH START off it jumps 30 px, as the 32X does.

### The repair

A draw whose hotspot is far off the screen (over 160 px left or right of
the 4:3 screen, or 128 px above or below it) is no character's place, and
the glide leaves it as the game drew it (`near_screen` in
`runtime/start_glide.cpp`). The whirlwind's circle (Y -31 to 35) and the
widened margins are well inside. The character now glides from (160, 82)
down to where the game has it, falling.

Checked against 0.16.2 with `--hash-every 1 --state-hash-every 1`:

- Off, every frame of the finished-run recording (to 4890) is 0.16.2's, at
  4:3 and widened.
- On, only frames 4864 to 4879 differ from 0.16.2 in the lobby. The level's
  glides and the two-character entrances (a new lobby at 4:3 and widened,
  the Charmy run, BOTANIC BASE 1's start) are frame for frame 0.16.2's.
- On against off, the state hash differs on exactly the frames the picture
  differs (60, the three glides): the machine is the same.
- `--lockstep --start-glide` over the recording: 4900 frames bit-identical.

Tests: `start_glide.a_draw_far_off_the_screen_is_no_place_to_glide_from`,
`smooth_start_world_entrance_alone_glides_down` (and `_widescreen`),
`smooth_start_off_world_entrance_unchanged`,
`smooth_start_world_entrance_whirlwind`,
`lockstep_smooth_start_world_entrance`.

### Left as it is

When player and partner are the same character they share a colour offset
(CHARACTERS.md), so the glide cannot tell them apart. While they circle the
whirlwind at a level's start, a picture can take one for the other and
glide it across the circle (frame 1183 of the recording, as on 0.16.2).

## ISOLATED ISLAND

Reported on 0.16.4: WORLD ENTRANCE was fixed, but the start of ISOLATED
ISLAND (the first level of a new game, Knuckles alone) still jumped.

![The start of ISOLATED ISLAND from frame 545, every second frame: SMOOTH START off (top) and on (bottom)](images/issue-136-isolated-island.png)

### What the game does

Measured as a new game starts the island (`chaotix_headless --zone-tour 0
--sprites-log ...`; ZONE TOUR starts it as START on an empty slot of DATA
LOAD does, $8BEF6C). LEVEL SELECT and TIME ATTACK do not offer the island.

- Knuckles falls into the level as a ball from the top of the screen, at
  X 160. He is drawn scaled from 0x22 (very near, many times his size) to
  0xB0 (about one and a half times his size), at Y 55 on the last picture.
- On the next picture (frame 546, 547 widened) he is drawn unscaled at
  (168, 112), on the ground: 57 px lower, a third smaller. The 32X does the
  same.

### Why it still jumped

The glide saw the jump and glided him down, as in a level. But it started
him at his own size, the rule for a character hidden in the whirlwind
(Espio, larger than life at the end of his circle, starts at his own size).
The ball Knuckles falls in at 0xB0 lost a third of its width in one
picture, and that was the jump the player saw. The lone character in WORLD
ENTRANCE falls the same way, but ends its fall at 0xE6: its size changed
by a tenth there and it was barely seen.

### The repair

A character falling (drawn scaled at one X for at least 4 pictures, never
rising and never drawn larger than the picture before) is not in a
whirlwind: the glide starts at the size it was drawn and the scale is mixed
to its own size on the way (`fall_` in `runtime/start_glide.cpp`). The
characters circling a whirlwind move across the screen, 13 to 14 px a
picture, so they are never falling.

Checked against 0.16.4 with `--hash-every 1 --state-hash-every 1`:

- Off, every frame is 0.16.4's: the island to frame 700 (4:3 and widened),
  BOTANIC BASE 1, MARINA MADNESS 1, a new lobby (4:3 and widened), the
  finished-run recording to 4900 (4:3 and widened).
- On, the island differs from 0.16.4 on frames 546 to 560 only, the glide.
  The lone character into WORLD ENTRANCE differs on its glide, 4864 to
  4877: it now keeps its falling size too (the image above that section is
  0.16.4's). Every other entrance (the levels' whirlwinds, the
  two-character lobby, the recording's other glides) is frame for frame
  0.16.4's.
- On against off, the state hash differs on exactly the frames the picture
  differs: the machine is the same.
- `--lockstep --start-glide` from a new game to frame 600: bit-identical.

Tests: `start_glide.a_falling_character_keeps_its_size_and_goes_on_falling`,
`smooth_start_isolated_island_falls_into_place` (and `_widescreen`),
`smooth_start_off_isolated_island_unchanged`,
`lockstep_smooth_start_isolated_island`; the WORLD ENTRANCE tests' hashes
for the lone character are the new ones.

## Holograms and GROW (issue #5)

Reported on 0.17.1: in ISOLATED ISLAND, with GROW on, the projectors'
holograms (object $F8, the character's own graphic in its colour, unscaled)
grew and moved about, at 4:3 and widened. A grown player is drawn scaled
0x80; the hologram, drawn before him and coming back every second picture,
was taken for the player put down, and the giant player and the hologram
were glided between the two. A jump now also needs no draw of that colour
near the screen still scaled, and, where the game's object was at the
character's place the picture before, that the object went with it. See
[ISSUE_5_WIDESCREEN_FIXES.md](ISSUE_5_WIDESCREEN_FIXES.md), item 12.


## The ball's sideways jump in widescreen (0.18.0)

Reported on 0.18.0: in ISOLATED ISLAND the ball Knuckles falls in "makes
sudden sideways jumps before returning to its original position", and
"once it lands on the ground, its position suddenly snaps again". The
videos are widened (about 61 px a side).

![ISOLATED ISLAND from DATA LOAD, widened 61 px, frames 2442 to 2452, every second frame; the dotted line is X 160 of the 4:3 picture: 0.18.0 (top) and now (bottom)](images/issue-136-ball-jumps.png)

### The sideways jump

It is not SMOOTH START: it comes with SMOOTH START off, and only widened.
It comes as a new game starts from DATA LOAD (title, DATA LOAD, an empty
slot), not from ZONE TOUR, which loads the level a frame apart; the tests
before only used ZONE TOUR.

Measured with `--peek-every` (the camera at `$FFDFE8`, the player's object
at `$FFAD88`: +8 its X, +$14 its screen X):

- While the ball falls the camera is at X 0, the level's left edge. The ball
  is fixed on the screen: its object's X is 160 and its screen X 160.
- As the level loads (frame 2443) the camera clamp runs for the first time.
  Widened, it keeps the camera E px inside the level's edges
  (`kCamClampMin`, patches.h), so the camera goes from 0 to 61 in one frame.
  The 32X never moves it there (its clamp's bound is 0).
- The object follows the camera a frame later (frame 2444: X 160 + 61 =
  221), but works its screen X out only every fourth frame. On frame 2444 it
  did so before following: 160 - 61 = 99.
- The next picture drew the ball at X 99, 61 px to the left, for four
  frames, until the screen X was worked out again (frame 2448: 160).

Whether the fourth frame falls there depends on the frame the level loads
on, hence "occasionally".

### The repair

The jump is ours: the 32X's camera never makes it. The level puts its camera
(and the camera's target, `$FFDFE8` and `$FFDFEC`) at its start X as it
loads (ROM `0x8893BE`); here X 0. Widened, the clamp then holds it E px
inside the level's edges, but it first runs when the level engine starts,
about 120 frames later as a new game starts from DATA LOAD. The camera is now put
inside those bounds where the level puts it (`kCamStart`, a hook at ROM
`0x8893C8` in `runtime/patches.cpp`): the start X is clamped to the
widened bounds the way `kCamClampMin`/`kCamClampMax` clamp it, so the clamp
finds the camera where it holds it already and nothing jumps. The ball's
object is fixed on the screen while it falls, so it stays at screen X 160
throughout.

- Only widened, and only where the clamp is (not WORLD ENTRANCE, the special
  stages or anything else `wide_zone` leaves alone). At 4:3 the hook does
  nothing and the machine is 0.18.0's, bit for bit.
- As a new game starts from DATA LOAD, every picture is 0.18.0's except
  frames 2446 to 2449 (`--hash-every 1`): the ball stays at X 160 + 61.
- From ZONE TOUR, every stop (0 to 16), widened 61 px, puts the camera at
  its place in the first frame of the level and moves it no more than 16 px
  a frame for 900 frames after; where 4:3 starts at X 0 (or 48), widened
  starts at 61.
- The same jump came under the level's title card wherever a level starts
  at its left edge: in MARINA MADNESS 1 widened 64 px the camera went from
  0 to 64 at frame 544, as the card came in, and the card's pieces were
  laid out 64 px to the left of where 4:3 has them. It is now laid out as
  at 4:3 (`widescreen_title_card_leaves_the_margin_64`, new golden).
- `--lockstep` from boot to frame 2700 (SMOOTH START on) is bit-identical.

Tests: `widescreen_isolated_island_camera_starts_inside` (camera X 61 at
frame 2442; 0.18.0: 0), `widescreen_isolated_island_ball_stays_put` (and
`_smooth_start`; 0.18.0's frame 2446 is `865aa6b7d1bf0411`),
`lockstep_widescreen_isolated_island_from_data_load`.

### The snap after landing

That one is the game's own. About half a second after Knuckles lands
(frame 578 from ZONE TOUR), the 32X moves the camera 16 px right and down a
little in one frame, and the level jumps under him; at 4:3 too (camera X 0
to 16; widened 61 to 77). The port shows it as the 32X does.
