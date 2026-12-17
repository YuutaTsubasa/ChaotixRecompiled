# Issue #5: widescreen fixes (special stage, lobby entrance, arena clock, title cards, final boss, ending, introduction, capsule flash, GROW holograms, TECHNO TOWER 5's boss)

A list of widescreen problems was reported on issue #5 (2026-11-24). All of
them were reproduced on 0.15.24 with `chaotix_headless --wide 53` (16:9).
0.15.25 fixed four that are plain bugs in a widened scene (1, 5, 6, 8).
Three were left for the owner, who then asked for all three to be widescreen:
the black strip at the lobby's outdoor entrance (2), the Combi Catcher and
roulette room in 4:3 (4, the margins now show what is beside the room) and the white
ending in 4:3 (9); all three are done. Not reproduced, and not touched: the
Combi Catcher's sky (3) and the launcher (7). Asked for afterwards: the
INTRODUCTION Eggman scene in 4:3 (10), done. Reported on 0.16.1: the
flash as Espio breaks out of his capsule there was 4:3 (11), fixed. Reported
on 0.16.4: a thin pole in the lobby entrance's left margin while walking (2,
issue #179), fixed. Reported on 0.17.1 (Android, 1920x1080): with GROW on,
ISOLATED ISLAND's holograms grew and moved about (12): not a widescreen
problem but SMOOTH START's, at 4:3 too; fixed. Reported on 0.18.1: at
TECHNO TOWER 5's boss the boss and the HUD's words went missing past the
4:3 picture, in one player and in VS RACE (13); fixed.

In every case the game runs exactly as before: the 4:3 picture, the 68K work
RAM and the timing are unchanged, and the interpreter and the recompiled code
agree frame for frame. Only what the margins show changes.

Screenshots: left or top before (0.15.24 for 1, 5, 6, 8; 0.15.25 for 2,
4 and 9; 0.16.0 for 10; 0.16.1 for 11; 0.17.1 for 12; 0.18.2 for 13), right or bottom after.

## 1. Special stage: rings, spheres and stars stop at the 4:3 picture

![special stage](images/issue-5-special-stage.png)

**Cause.** The stage's tube is widened (issue #18), but its objects are
sprites: projected by the add at `$06004BE0`, then blitted scaled
(`$06001F18`). The blitters clip them to the rectangle at SDRAM `$06003834`,
which the stage sets to its own 288 px picture, [16, 304). Anything outside
it was never drawn, so the rows of rings ended at the 4:3 edges while the
tube went on.

**Fix.** While the stage is widened that clip is [-C, 320 + C), as in the
bonus stage (C: the margin rounded up to 8), and it is put back to [16, 304)
when the stage ends. Sprites are drawn where the game puts them; what lands
outside the native columns goes to the margin shadow as before
(`patches::begin_frame`, `kSpecialSpriteClip`).

**Verification.** `widescreen_special_stage_objects_in_the_margins` (frame
1200 of the reproduction, rings and spheres in both margins; 0.15.24's hash
differs). `special_stage_objects_centre_and_ram_match_4_3`: over 2400
frames the stage's picture matches a 4:3 run (polygon edges as before) and
the 68K work RAM is identical on every frame (`--compare-ram`, new).

## 2. The lobby's entrance: a black strip on the left

![lobby entrance](images/issue-5-lobby-entrance.png)

(Frame 600 of `--stage 300:7:0:0:2:7:0 --press 600:right:2600 --wide 53`.)

**Cause.** In WORLD ENTRANCE the camera is not clamped (issue #61: the
lobby's events follow it, so the run must be the 4:3 one), and at the
outdoor entrance it is at X 0..12. `margin_cut` blacked out the margin
columns left of the layout's origin, since the plane ring holds no layout
there: the part of the left margin left of world X 0 was black.

**What the game has there.** Plane A, the towers, signs and pillars, has no
layout left of X 0 (streamed there, it is whatever the ring last held:
pieces of the lobby further right). Plane B is not the layout: in the lobby
it is one 512 px picture per part, and the outdoor part's picture is the
sky, the trees, the rail and the floor the characters walk on. Its rows are
line-scrolled, the floor's with the camera, so the game itself wraps that
picture round its 512 px as the player walks: the columns left of X 0 are
the same picture, drawn the same way.

**Fix.** Left of the origin the lobby's margin shows plane B and leaves
plane A out (`MarginCut::backdrop`, drawn with `Vdp::plane_a_hide_*` like the
final boss's plane A). Render only: the machine state is identical to
0.15.25's on every frame checked (`--state-hash-every`). A level keeps its
black columns there (its camera clamp keeps them out of view in any case);
the lobby's own black columns (a room, a fade) stay black.

**Verification.** `widescreen_lobby_entrance_left_of_the_origin` (frame
600; 0.15.25's hash differs), the unit test
`widescreen_render.the_lobby_entrance_shows_plane_b_left_of_the_origin`,
and the lobby's existing centre, palette and lockstep tests. The return to
the lobby after a level (`finished_run.txt`, frames 4850-5600, at NIGHT)
shows the same picture in its own colours.

### A pole beside the entrance while walking (issue #179)

![a pole in the left margin](images/issue-179-world-entrance.png)

(Frame 650 of the walk above; top 0.16.4, bottom the fix; right, the left
margin enlarged.)

**Reported** on 0.16.4: in WORLD ENTRANCE, widened, a thin vertical line
in the left margin from the sky down to the floor, next to the EXIT sign,
coming and going as the player moves.

**Cause.** The game moves the camera in RAM during the frame, a few dozen
lines down; the picture keeps the scroll the VBlank gave it until the next
one. `margin_cut` read the camera from RAM for every line, so on the lines
drawn after the move it put the origin a pixel (or more) right of where the
picture has it. Walking right, the plane-B-only columns then stopped a
column short, and one column of plane A at world X -1 showed: the ring's
stale tiles there, a one-pixel pole from the line of the move down to the
floor band (plane A has nothing in front of the floor's rows). It moves
with the camera, one pixel a frame left as the player walks right, and is
gone when the camera stands still, which is why it flickered. Walking left
the opposite happened: column 0 of the layout was hidden on those lines.
Reproduced at 53 px (MORNING, EVENING, NIGHT), 64 and 80 px: walking right
for 40 frames and back for 30 at the entrance, 0.16.4 shows it on 32 of 161
frames at 64 and 80 px, the fix on none.

**Fix.** Given the line, `margin_cut` takes the origin from that line's
plane A scroll (`patches::shown_camera_x`: the VDP's 10-bit scroll,
negated, placed next to the RAM camera). Render only; nothing the game sees
changes. The rest of the lobby's margins (the rooms, the palette areas) are
worked out once a frame at its start, when RAM and the picture agree.

**Verification.** `widescreen_lobby_entrance_no_pole_while_walking` (frame
650; 0.16.4: 4fb981be4b6c9901), the unit test
`widescreen_render.the_lobby_entrance_origin_follows_the_line_scroll`. The
walk across the whole lobby (every other frame, 560-2000, MORNING and
NIGHT) differs from 0.16.4 only on 15 frames at the entrance, only in
columns 1-52 of the left margin, and the 4:3 centre checks still pass.

## 4. The Combi Catcher and the roulette room in 4:3

![rooms](images/issue-5-rooms.png)

Left 0.15.25, right this change. Top two rows show the Combi Catcher, frames
1450 (going down) and 2000 (the bottom of its pit), from `--stage
300:7:0:0:2:7:0 --press 600:right:200 --press 1100:left:35 --press
1300:down:10 --wide 53`. The bottom row shows the stage select (roulette)
room at its console, frame 1300 of `--stage 300:7:0:0:2:7:0 --press
600:right:2600 --wide 53`.

**Cause.** Both rooms hold the camera at one point (1552, 2816). Issue
#61 blacked out the whole of both margins for any room narrower than the
widened view.

**What the game has there.** Both rooms are exactly one 4:3 screen wide,
and both are reached along the corridor with the camera at Y 0. On the way
in and out, the 4:3 view shows what is beside them down to world row 224:

- **The Combi Catcher.** On the left is the corridor (its purple
  background columns, rail and floor). On the right is the next part of the
  lobby (a diamond-panel wall over a pink and teal floor band).
- **The roulette room.** A pink and teal pillar of the corridor's doorways
  stands at each side. On the right there is 8 px of the drum's dark
  edge before it.

Below world row 224, as the rooms scroll down, the layout beside them is
empty (the backdrop), except for the ring's last columns on the right.
The engine's row fills reach only about 368 px right of the camera, so at
E = 53 the last 5 columns of the right margin are never redrawn as the
camera goes down. They still hold tiles of another place: the pink, teal
and purple fragments that showed below the floor at the Combi Catcher's
lower right.

**Fix (the owner's choice).**

- **Above world row 224** (`patches::kRoomFloorY`) the margins show the
  planes as they are: what the corridor shows beside the room, fully drawn.
- **Below that row** they are black, the stale columns included, except for
  the pillars beside the room, which carry on straight down to the bottom
  of the screen (`patches::kRoomPillars`, columns from the room's left
  edge):
  - **The Combi Catcher's traffic-light pillars**, 32 px wide, stand
    astride the 4:3 edges at [-16, 16) and [304, 336). Each is its own
    mirror image about the edge (99.4% of the pixels above the floor row
    match). So their outer half is drawn as the mirror of the inner half,
    which the game draws the whole way down the pit, Eggman heads included.
  - **Beside the roulette room** are the corridor's doorways, the same on
    either side, out to the widest margin (80 px). On the left they are a
    pink and teal pillar [-32, 0), an arch [-72, -32) whose purple posts go
    down to the floor and whose inside is black, then the edge of the next
    pillar [-80, -72); on the right they are [328, 344), [344, 384) and
    [384, 400). The thin pillar at the far right edge at 53 px margins is
    the arch's post. All of them carry on down, repeated from rows above the
    floor band: the pillars' 80 px pattern from world rows 96-175, the
    arch's from rows 104-175, below its capitals. The 8 px of the drum's
    dark edge before the right pillar, [320, 328), stays black.
  - The repeated rows are kept as they are drawn on the way in
    (`Vdp::room_ext_*`). Once the room has scrolled down, the plane's
    256 px ring holds other rows there. A room entered from a save state
    already scrolled down has black there until the camera comes back up.
    So do the columns a narrower view never drew, if the window is widened
    once the room has scrolled down (each pixel is kept on its own).
  - The next part of the lobby on the Combi Catcher's right has a purple
    pipe, but it stands on that part's floor band, above row 224, so
    nothing of it continues below.
- **No sprites and no 32X** are drawn beside a room. The claw, the
  capsules, the signs, the monitors and the characters are the room's own.

The margins are black while the lobby fades, as before, and the SH-2's
clip stays native in the rooms. This is render only: the machine state
matches 0.15.25's, and the 4:3 centre matches a 4:3 run on every widened
frame.

**Verification.**

- Golden-frame tests (all three hashes differ on 0.15.25):
  - `widescreen_lobby_combi_catcher_beside_the_room` (frame 1450)
  - `widescreen_lobby_combi_catcher_pit_black_below_the_floor` (frame 2000)
  - `widescreen_lobby_stage_select_room_pillars_carry_down` (frame 1300)
  - `widescreen_lobby_combi_catcher_pit_black_below_the_floor` and
    `..._beside_the_room` also check the Combi Catcher's pillars
  - `widescreen_lobby_stage_select_room_widened_after_scrolling` (16 px
    margins widened to 53 after the room has scrolled down)
- The existing centre checks, with 2740 and 1643 widened frames identical
  to 4:3.
- The unit test
  `widescreen_render.a_lobby_room_shows_its_surroundings_above_the_floor`
  (formerly `..._is_black_outside_its_range`).

**Left as it is.** Around frames 1317-1320, before the Combi Catcher's
camera locks, the margins still have the corridor-streaming transient
described in item 3 of the reproduction notes (a dark block at the bottom
right for about four frames).

## 5. AMAZING ARENA: the clocks have no hands in the margins

![AMAZING ARENA clock](images/issue-5-arena-clock.png)

**Cause.** The dial is plane tiles; the hand is a polygon object. The 68K
asks for it with command `0x0C` on its 32X command list (`$881118`, X and Y
from the screen's centre). The master SH-2 projects it with the special
stage's projection code, which the boot code's SDRAM image holds too, and
its rasterizer (`$06004858`) clips each polygon to the rectangle at SDRAM
`$06003844`, the full 4:3 screen in a level. The object itself is kept by
the 68K (its on-screen test is [-64, 384)), so only the clip was in the way.

Widening the game's own drawing, as the special stage's is, would change the
4:3 picture: the rasterizer cuts a polygon at the rectangle with integer
maths, and a polygon cut at another point has its slanted edge a pixel apart
inside the picture too. It showed on the title card's polygons (7 pixels at
frame 543 of AMAZING ARENA).

**Fix.** The game's drawing is left as it is. A hook at the rasterizer's
entry, run before the same instruction by the interpreter and the recompiled
code, reads the polygon (vertex count, vertices, fill word) and the host
draws the part outside the native columns, and on the rows below the screen,
into the margin shadow, in the order the game draws
(`patches::level_polygon_margins`). Nothing the machine reads changes. The
sprite recorder and the replacement layer are told those bytes are not
sprites'.

**Verification.** `widescreen_amazing_arena_clock_hands_in_the_margins`
(frame 1220, the clock wholly in the right margin, now with its hand),
`widescreen_amazing_arena_centre_matches_4_3` (the 4:3 picture identical on
every widened frame) and `lockstep_widescreen_amazing_arena_polygons`. A
level's work RAM is not identical to a 4:3 run's in any case (the plane ring
shift and the ring cull, issue #7), so the RAM check is not used there.

At the widest margin (80 px) an object more than 384 px right of the camera
is still not drawn: that is the 68K's own test, and moving it would change
the game.

## 6. Title cards stop just past the 4:3 edge

![title card](images/issue-5-title-card.png)

**Cause.** A widened level's margins are in the host-side shadow, which the
game never clears. They were cleared, with the fill's colour, whenever an
auto fill started at a line's first column: meant for the game's per-frame
clear (161 words from column 0). The title card's black bar, though, is a
polygon whose rows begin at the screen's left edge, filled from column 0 by
the rasterizer. On its rows it painted the whole of both margins: a black
box stayed in the right margin, the left margin was black whatever the bar's
length, and when the bar's right end passed the 4:3 edge it all went at once,
leaving the card's pieces standing in the margin.

**Fix.** Only a fill that covers the whole native line from its first column
clears the margins (`patches::fill_clears_margins`), in the machine, the
sprite recorder and the replacement layer alike. In every zone, the shorter
fills from column 0 all come from the rasterizer, and the game's clears are
161 or 256 words. The rasterizer clips at x 319, so a polygon's span is at
most 160 words; a 160-word fill is still a clear (a full-screen flash is one)
unless it is on a row of the polygon being drawn, in its fill word. The bar's part in the margin is
then drawn by the host like any level polygon (item 5), so it slides on into
the left margin with its text.

**Verification.** `widescreen_title_card_slides_into_the_margin` (frames 2420
and 2438 of the SPEED SLIDER landing; both hashes differ on 0.15.24). The
lobby walk's centre check (`widescreen_lobby_centre_matches_4_3`, which
lands in SPEED SLIDER and shows its card) still passes.

### The card leaving the margins

![title card leaving](images/issue-5-title-card-exit.png)

Left 0.15.27, right after. The left margin at frames 2438, 2440, 2442 and
2444 of the same landing, then the right margin at 2412 and 2426 (all 2x).

**Cause.** The card's pieces are removed on a timer (each piece's routine
counts down at `$28` of its object, then deletes itself, `$8AC8E4`), not
when they leave the screen. On a 4:3 screen they are off it by then; in a
widened level they are still in the margins. The bar's last strip, about
20 px of a 53 px margin, vanished at once (at frame 2442, drawn in the
level's colours for a picture, since the card's palette entries are put
back as it ends), and the act's plaque vanished whole from the right margin
about 30 frames earlier. Other zones and starts are the same: in BOTANIC
BASE, AMAZING ARENA and TECHNO TOWER started from TIME ATTACK, the plaque
and a black box beside it go from the right margin, and in MARINA MADNESS
the bar's last strip from the left one.

**Fix, host-side.** Keeping the pieces longer or moving them faster would
change the game's objects, so the game is left as it is: its timers, its
68K work RAM and its frame buffers are its own, and a widened run stays the
4:3 one. The host follows the card's draws instead (`runtime/card_exit.h`):
while the card is on (`$FFFDC0` clear in a widened level), the sprites of
the card's graphics bank and the rectangles the polygon rasterizer draws,
and which margin bytes each of them wrote. At each new picture each piece is
matched with the one before, which gives its step. A piece missing from the
new picture was deleted by the game; if it was moving, and its next step
would have taken it wholly out of the 4:3 picture (so the 4:3 screen does
not see it go), its last margin pixels are kept, in the colours they were
drawn in, and moved on by that step at each picture until nothing of them is
left on the widened screen. Pieces deleted together that moved together
(the box, its frame and the zone's name) go on as one. The compositor draws
them over the margins (`render_line32x`). Nothing of this is in the machine
the game runs on, so it is not in save states either (the format is
unchanged); loading a state forgets it, as it does the sprite recorder's
lists. In 4:3 nothing is followed.

What it relies on, and where it stops:

- Pieces are matched by their graphic (a rectangle by its fill word and
  size), the nearest to where the last step would have taken them, so two
  identical pieces (the plaque's two edges) are not swapped. A piece whose
  graphic changes is still the same piece if one of its kind is drawn within
  8 px of there; it is not taken for deleted and copied.
- A rectangle is the card's only by being drawn while the card is on. It is
  carried only if it is filled from the palette block the card's sprites
  draw with (0x3C to 0x5F in every zone), so a level polygon that is an
  axis-aligned rectangle at that moment is not. In a widened WORLD ENTRANCE
  (the lobby walk and a LEVEL SELECT start at 80 px) nothing is carried.
- Only the master SH-2's writes are counted, and a polygon, even one the
  hook does not draw, ends the last sprite's run, so nothing is put down to
  a piece that did not draw it.
- What is carried is taken from the margins as the picture shows them:
  with replacement graphics (or the start glide) that is the sprite layer's
  picture, so a replaced card goes on in its replacement's art, inside the
  bytes the game's own card drew. A carried pixel whose palette entry the
  game has not changed since is shown through the displayed palette, so
  character mods' and Chaos Forms' colours apply to it as to the rest of
  the picture.
- A rewind or a netplay rollback in the middle of a card loads a state,
  which forgets what is followed: that card's pieces vanish as before.
  Nothing wrong is drawn.

**Verification.** `widescreen_title_card_leaves_the_margin` (SPEED SLIDER
at 53 px: the plaque at 2430, the bar's strip at 2442, nothing left at 2444,
which is 0.15.27's picture) and `widescreen_title_card_leaves_the_margin_64`
(MARINA MADNESS at 64 px: the strip at 799 and 801, gone at 803).
`widescreen_title_card_slides_into_the_margin`'s frame 2420 now has the
plaque in the right margin (its only change). Checked by eye at 53, 64 and
80 px and with 16 rows below the screen, in all five zones; the 4:3 picture
is unchanged, and `lockstep_widescreen_hud_flies_in` and the lockstep sweep
still agree bit for bit.

## 8. Final boss: red Metal Sonic on both sides at once

![final boss](images/issue-5-final-boss.png)

**Cause.** Part of red Metal Sonic is a 128 x 128 px picture in plane A
(16 x 16 cells), which the boss moves by scrolling the plane, and parks at
screen X -128 (horizontal scroll -640), just off the 4:3 screen. A 512 px
ring seen 320 px wide leaves a 64 px gap in which a 128 px picture is hidden
however it is taken; seen 426 px wide there is no such gap. So the parked
picture showed in the left margin while the boss's body came in on the
right.

**Fix.** In the widened final boss, plane A's picture (what the longest run
of empty name table columns leaves) is drawn in the margins only where that
placement of it also reaches into the native columns, i.e. where it carries
on what the 4:3 picture shows. When it flies across the screen it still
continues into the margins. This is render-only
(`patches::boss_plane_a_margins`, `Vdp::plane_a_hide_*`).

**Verification.** `widescreen_final_boss_picture_not_round_the_ring` (frame
3400 of the reproduction) and the unit test
`vdp_widescreen.the_final_boss_picture_shows_in_the_margins_only_beside_the_screen`.
The existing `lockstep_final_boss_widescreen` and `widescreen_final_boss`
pass.

## 9. The ending's white scenes are 4:3

![ending](images/issue-5-ending.png)

(Frame 1200 of `--level-select --stage 300:7:4:0:4:7:0 --wide 53`; the
other scenes, WORLD ENTRANCE 3, 5 and 6, are the same.)

**Cause.** Issue #61 kept WORLD ENTRANCE 3-6 4:3 (`wide_zone`): widened, the
left margin was black (the camera is at X 0, and `margin_cut` blacks out
what is left of a level's origin) beside a white picture, and the sprites
were thought to be staged for the 4:3 screen.

**What the game has there.** The picture is the 32X's alone. The SH-2
clears its whole screen to white every frame (a clear of the whole native
line, which the margins take as well, `fill_clears_margins`) and draws the
characters over it. Both Mega Drive planes are empty: only the backdrop
colour is behind the 32X, so the plane ring holds nothing to hide. Over
4000 frames of each scene (every 10th frame looked at), nothing but white is
ever in the margins: the characters stay well inside the 4:3 picture.

**Fix.** These scenes are widened as a level (`patches::ending_scene`), and
nothing is cut from their margins. They are told by their number and by
their empty planes: the bonus stage loads itself as WORLD ENTRANCE 3 for
about 20 frames, with its picture in the planes and the level engine
stopped, and those frames stay as they were. The ending's camera is left
alone (no bottom clamp), as the lobby's. WORLD ENTRANCE 7 (a black screen)
stays 4:3, and so did the INTRODUCTION Eggman scene until item 10.

**Verification.** `widescreen_ending_white_margins` (frame 1200; 0.15.25's
hash differs), `widescreen_ending_{3,5,6}_centre_and_ram_match_4_3` (3000
frames each: the 4:3 picture and the 68K work RAM are the 4:3 run's on
every frame), `lockstep_ending_widescreen` and the unit test
`widescreen_render.world_entrance_and_its_ending_are_widened`, which
replace `widescreen_ending_stays_4_3`. The bonus stage's tests pass as
before.

**Not checked.** The scenes were reached with the stage select, where each
loops; the real ending, reached by beating the final boss, was not played
through (no recording reaches it). A sprite that its script brings in from
off-screen there would show in the margins earlier than in 4:3.

## 10. INTRODUCTION's Eggman scene is 4:3

![intro](images/issue-5-intro.png)

(Frame 2380 of `--stage 600:6:0:0:2:7:0 --press 1400:right:3600` with C
pressed for 14 frames every 120 from 1440, as `time_attack_ends_a_finished_run`
plays it, at `--wide 53`. Left 0.16.0, right after.)

Asked for on issue #5 after item 9: the game's opening scene, Eggman by his
capsule and then Metal Sonic, was the one scene of the story that went 4:3
between widened scenes.

**Cause.** The scene is INTRODUCTION level 0 (place 6) itself, in story mode
(game mode `0x58`) or from the stage select (`0x18`): a level whose script
takes over when the player reaches the arena (`$8A6CB8` sets bit 2 of
`$FFC21C`). That bit is what kept it 4:3 (`wide_scene_active`), since issue
#5's rendering fixes, for two reasons given then: Eggman is "parked" at screen
X -49, and Metal Sonic is staged off the 4:3 screen. WIDE LOBBY (issue #21)
widened it anyway, and was taken out for the first of them: Eggman stood in
the left margin, then blinked away.

**What the game does there.** Followed draw by draw (the 32X sprite log)
and in its actor (`$FFB708`, routine `$8A6EAC`):

- Eggman (graphics bank 107) runs out of his capsule to the left at about
  3.5 px a picture, his walk cycle frames 6 to 10, five pictures each. When
  his world X passes `0xBD0` the actor stops him and puts him in his
  standing pose, frame 1, which is 49 px left of the 4:3 screen, and he is
  drawn there, unmoving, for about 680 pictures, until the script brings him
  back in the middle of the screen in his machine. In 4:3 that is out of
  sight. Widened, the margin showed him standing there, face on, for the
  whole scene.
- Metal Sonic only ever moves: he comes in from the left, scaled up, and
  leaves to the right at 6 px a picture. Over the scene, nothing but Eggman
  is drawn in the margins standing still (the 32X sprite log, every second
  picture from the scene's start to its end).
- The planes are the level's: left of the arena the margin shows the
  scenery that is there (the rock and a pillar), as in the rest of the level.
  The camera is the 4:3 one in the arena (the capsule is at the same place in
  the 4:3 picture).

So the only thing wrong is Eggman standing in the margin.

**Fix, host-side.** The scene is widened like the rest of the level: the
bit no longer narrows it. Eggman's actor, its world X, the 68K's command
list and the SH-2's drawing stay the game's; the host follows Eggman's draws
instead (`runtime/intro_exit.h`), output only, like the title card's pieces
(item 6). At each picture it notes the bank 107 graphic drawn, where, and
the margin bytes it wrote with what was under them. When Eggman, right after
walking, is drawn wholly outside the 4:3 picture in a pose that is not of
his walk (or still where he was):

- his still draw is taken out of the margins (each margin byte he wrote
  shows what was under it before he was drawn, unless something was drawn
  over him since);
- and his walk goes on there: his last walk cycle replayed (the shortest
  period his graphics repeat with: 25 pictures), at the speed of his last
  cycle, until nothing of him is left on the widened screen (10 pictures
  at 53 px, 13 at 64 px, 17 at 80 px; `chaotix_headless` reports it).

Once the game draws him anywhere else or in another pose, its own drawing is
shown as it is. A still Eggman left of the 4:3 picture whose walk was not
followed (a state was loaded meanwhile) is only taken out of the margins,
from his third picture after the load.
None of this is in the machine or its save states; loading a state forgets
it. Only margin bytes are drawn: the 4:3 picture is never touched.

![intro exit](images/issue-5-intro-exit.png)

The left margin at frames 2400, 2408, 2416 and 2440 of the same run (2x):
top, widened as it was before this fix (WIDE LOBBY's picture); bottom,
after.

**Verification.**

- The 68K work RAM is the same on every frame with the scene widened and
  with it kept 4:3, over the whole scene into the next level, from the stage
  select (5200 frames) and in story mode (DATA LOAD > NEW, a spin dash past
  the quarter pipe, 6000 frames). The centre 320 columns of all 27 frames
  taken every 60 from 2200 to 3760 are 0.16.0's pixel for pixel, the fade at
  the end included.
- `widescreen_intro_eggman_walks_off` (2404 and 2408 walking in the margin,
  2416 and 2600 gone), `widescreen_intro_story_eggman_walks_off` (the same
  at 3633, 3637, 3645 and 3900 in story mode), `intro_eggman_scene_4_3_unchanged`
  (0.16.0's hashes in 4:3), `lockstep_widescreen_intro_eggman_scene` (3900
  frames bit-identical), and the unit tests
  `widescreen_render.the_intro_eggman_scene_is_widened`,
  `the_intro_scene_flag_changes_nothing` and
  `intro_eggman_scene_is_widened_with_local_rom` (the margins show the level
  at 2400, 2900 and 3500, and the walk is carried on for 8 to 40 pictures),
  which replace the three tests of the 4:3 mask.
- Checked by eye at 53 px and at 80 px with 16 rows below the screen.

**Not perfect.**

- What is carried on is his walk as it was, replayed: if he had been
  carrying something, or turned, it would not show. Here he walks straight.
- Metal Sonic leaving to the right is drawn by the game until he is all but
  past the widened screen's edge: in the last two pictures before it stops
  drawing him, only a few columns of him are left at the very edge.
- With replacement graphics for Eggman (a sprite pack), his replacement
  standing pose is taken out only where the original's bytes were.

## 11. INTRODUCTION: the capsule's flash is 4:3

![capsule flash](images/issue-5-capsule-flash.png)

(Frame 3957 of story mode, DATA LOAD > NEW as `widescreen_intro_story_eggman_walks_off`
plays it, at `--wide 53`. Left 0.16.1, right after.)

Reported on 0.16.1, once item 10 had widened the scene: when Espio breaks
out of the capsule the screen flashes white, and widened only the 4:3
picture did, a white square in the middle of the level.

**What the game does there.** The flash is two pictures, four apart (2729
and 2733 from the stage select, 3957 and 3961 in story mode). Each is one
polygon, asked for by the 68K like the title card's bars (command 0x0C) and
drawn by the master SH-2's rasterizer: four vertices, the screen's corners
(0,0) (320,0) (320,224) (0,224), filled with word `0x0505` (palette entry 5,
white, in front of the Mega Drive). The rasterizer clips it to the native
screen, 224 spans of 160 words, drawn after the sprites; the HUD is drawn
over it. Nothing else changes: not the palette, not the planes.

**Cause.** In a widened level the host draws the part of a polygon outside
the native columns into the margins itself (`level_polygon_margins`, item
6). It follows the polygon's own edges, and these end at the screen's edge:
of the flash, only column 320 was in the margins. The spans themselves,
full native lines in the polygon's fill word on its rows, are rightly not
taken for the game's line clear (`fill_clears_margins`), so the margins kept
the level.

**Fix, host-side.** A polygon that is a rectangle with its four vertices at
the corners of a box covering the whole native screen (`patches::is_screen_flash`)
is a flash over the screen, not a shape in the level: its margin part is the
whole widened line on every row, the rows below the screen included. Only
the margin shadow is written, as for any polygon; the 68K, the SH-2, the
frame buffers and the 4:3 picture are untouched. Eggman's still draw in the
margins (item 10) is not taken out over a flash drawn after him: his white
pixels are the flash's colour, so they looked like his and showed the level
through the flash in a few specks; a flash drawn after him now covers him
whole (`intro_exit::screen_flash`), and a walk being carried on is hidden
under it for that picture.

The same rule covers any such flash in a level. None other was found: the
32X polygons of the title cards and their boxes in all five attractions'
acts 4 and 5 (4000 frames each with random input) are never the whole
screen. The final boss's flash is the special stage code's, already widened
(`is_widened_clear`, issue #61), and the special stage entry's (issue #91)
is not a level.

**Verification.**

- Every picture of the stage select run (3900 frames, 53 px), the story mode
  run (4400 frames, 53 px) and the stage select run at 80 px with 16 rows
  below (3000 frames) has 0.16.1's hash except the two flash pictures; the
  4:3 run (3900 frames) is 0.16.1's on every picture.
- `widescreen_intro_capsule_flash_fills_the_screen` (2729 and 2733, and the
  pictures either side unchanged), `widescreen_intro_story_capsule_flash_fills_the_screen`
  (3957, 3961), `widescreen_intro_capsule_flash_fills_the_screen_80` (2737,
  2741 at 80 px with 16 rows below), `intro_capsule_flash_4_3_unchanged`
  (2857, 2861 in 4:3: 0.16.1's), the unit test
  `widescreen_render.a_rectangle_with_the_screens_corners_is_a_screen_flash`,
  and `intro_eggman_scene_is_widened_with_local_rom`, which now also checks
  that on both flash pictures every margin pixel is white.
- `lockstep_widescreen_intro_eggman_scene` covers the flash (3900 frames).

**Not perfect.** A flash drawn as anything but one screen-corner rectangle
(two triangles, say, or a box a little short of the screen) is not
recognised; none was seen.

## 12. GROW near ISOLATED ISLAND's holograms (SMOOTH START)

![grow hologram](images/issue-5-grow-hologram.png)

(TRAINING 4, Knuckles and Vector, `--fuzz 4:700:6000`, GROW put on at frame
1500, SMOOTH START on. Top: frame 2068 at 4:3; bottom: frame 2962 at
`--wide 53`. Left 0.17.1, right after, which is also the picture with
SMOOTH START off.)

Reported on 0.17.1 (Android, 1920x1080): with GROW on, near the tether
holograms, "they also grow and move around on screen".

**What the game does there.** The holograms are ISOLATED ISLAND's
projectors: object $F4 (orange, the player's; $89A5DC) and $FC (blue, the
partner's; $89A812). Each puts a hologram, object $F8 ($89A756), 28 px above
it, drawn from the character's own graphics bank ($FFE038/$FFE03A), frame 0,
in the character's colour (palette offset 0x12 player, 0x24 partner),
always unscaled, every second picture while nobody stands on it. GROW
(monitor effect 6, $890324) sets the player's size timer (+$38 of his data,
$FFAE00 for the player) and the player is drawn scaled 0x80, twice his
size. Nothing of this is widened differently: the 68K and SH-2 run the same.

**Cause.** OPTIONS > VIDEO > SMOOTH START (issue #136, on by default) takes
the first draw in a character's colour as where the character is, and
glides it when it jumps from a scaled draw to an unscaled one somewhere
else (a level's start). A grown player is always scaled; the hologram is an
unscaled draw of his colour that comes and goes, drawn before him. So every
time it came back the glide saw a jump and drew the giant player and the
hologram half a second on the way between the two: dozens to hundreds of
glides a run instead of the level's one or two. It is the same at 4:3;
with SMOOTH START off the picture is the game's own, so it is not the
original game's behaviour.

**Fix** (`runtime/start_glide.*`, `runtime/sprite_record.cpp`). A jump now
also needs:
- none of that colour's draws near the screen still scaled (the character
  is put down, not something else of its colour drawn beside it), and
- where the game's object ($FFE034/$FFE036, its screen place at +$14/+$16)
  was at the character's place the picture before, that it went where the
  place went. A hologram alone, in a picture the player is not drawn, is
  not where the object is.

The 68K and SH-2 state, timing, saves, netplay and lockstep are untouched;
only the host's drawing of the glide changes. The level-start glides are
the same as 0.17.1's.

**Checked** with the same reproduction (a save state beside the projectors,
GROW poked in, `--start-glide`): 0.17.1 50 glides; now 0, and every frame
equals SMOOTH START off, at 4:3 and at 53 px. From a stage start with
random play (`--fuzz 4:700:6000`, GROW at 1500, to frame 5500), SMOOTH START
on now differs from off on frames 813 to 827 only, the level's start glide,
at 4:3 and at 53 px; 0.17.1 differed on 2224 (4:3) and 1312 (53 px) frames.
Every other level, every place and both widths with `--fuzz 3:700:4000`: the
same glide count as 0.17.1.

Tests: `start_glide.a_hologram_beside_a_grown_player_is_no_jump`,
`start_glide.a_hologram_alone_where_the_object_is_not_is_no_jump`,
`smooth_start_grow_hologram` (and `_widescreen`, which fail on 0.17.1),
`smooth_start_off_grow_hologram` (and `_widescreen`).

**Not perfect.** A picture with only the hologram and no draw of the
character, while the game's object is not at the character's drawn place
(the RAM can be a picture ahead), could still start one glide; none was
seen.

## 13. TECHNO TOWER 5's boss: the boss and the HUD's words stop at the 4:3 picture

![TECHNO TOWER 5's boss](images/issue-5-tt5-boss.png)

(`--wide 53 --hud-edges`, frames 2450, 2684 and 3100 of the test below.
Top 0.18.2, bottom after.)

Reported with screenshots in one player and in VS RACE: in the boss's arena
the HUD showed only its numbers, without SCORE, TIME and RINGS, and the boss
went missing once it was past the 4:3 picture.

**Cause.** The game can set the 32X's rectangle itself: a command on the
68K's 32X command list (handled by the master SH-2 at `$06000B2E`) gives a
rectangle, which becomes the polygons' as it is and the blitters' clip
(SDRAM `$06003834`) with its sides made even and kept in [0, 320] and its
bottom at most 224 (`$06001EC0`). TECHNO TOWER 5's arena sends the whole screen,
(0, 319, 0, 239), every frame. `begin_frame` widens the clip at the start of
each frame, and the command put the native one back in the middle of it, so
everything drawn after it stopped at the 4:3 edges:

- the boss, wherever it was past them (frames 2450 and 3100: wholly or
  half gone);
- the HUD's SCORE, TIME and RINGS with the HUD at the picture's edge
  (`WidescreenHud`, issue #28). They start at x 32 - 53 = -21, left of the
  native clip, and the clipping blitter did not draw them at all; the
  numbers, drawn by the HUD's own digit code, stayed.

The arena's other polygons, the sparks off the boss, have the rectangle the
game gives them, (0, 319, 0, 207), the floor their bottom. The host draws a
level polygon's margin part (item 5) only with the screen's own rectangle,
so the sparks stopped at the 4:3 edges too (frame 2684).

The trigger was found in the level's object layout (ROM `$2EF07A`: object
`0x274`, X `0xA80`, Y `0x290`, code `$8A6BD0`); putting both
characters there flies them to the arena.

**Fix.** A master SH-2 hook just before the command's handler stores the
clip (`patches::kSh2ClipRect`, `$06001F04`, recognised by its code) widens
it as `begin_frame` does: the sides when they are the screen's, 0 and 320;
the bottom when it is the screen's, 223 or 224, and there are rows below
the screen. A bound the game narrowed stays: a letterbox keeps its top and
bottom, as AMAZING ARENA's does with `begin_frame` (issue #147). It changes the registers
the handler stores, in the interpreter and the recompiled code alike.
`level_polygon_margins` now takes any rectangle with the screen's sides and
draws the margin part between its own top and bottom (the rows below the
screen only when its bottom reaches the screen's).

Only in a widened level; at 4:3 nothing runs, and a 4:3 run of the arena
hashes the same as 0.18.2 every 10 frames to frame 3700. The 4:3 picture
inside a widened run is unchanged too (the 32X layer of 0.18.2 and after
differ only in the margins over frames 1700-3700).

**Reproducing it.**

    chaotix_headless --rom <rom> --frames 3101 --wide 53 --hud-edges         --level-select --stage 300:3:5:0:2:7:0         --poke 1000:AED0:0A --poke 1000:AED1:60 --poke 1000:AED4:02 --poke 1000:AED5:60         --poke 1000:AF90:0A --poke 1000:AF91:50 --poke 1000:AF94:02 --poke 1000:AF95:60         --shot 2450,2684,3100

**Verification.** `widescreen_techno_tower_boss_and_hud_past_the_4_3_edges`
(the three frames above; 0.18.2 gives other hashes),
`lockstep_widescreen_techno_tower_boss` (3700 frames, with rows below the
screen and the HUD at the edge) and the unit test
`widescreen_render.the_games_rectangle_command_keeps_the_widened_clip`.

## Also

- `chaotix_headless --compare-ram` (with `--compare-native`): the 68K work
  RAM of the 4:3 and the widescreen machine must be the same after every
  frame.
- `--compare-native`'s 4:3 machine now gets the same `--cheat` writes and
  second pad as the widescreen one; with a cheat the two runs used to differ
  from the first frame.

## Checks

Full `ctest` and the 33-run lockstep sweep (all special stages, levels,
bonus stage, hub, random input) on Windows (MinGW), with the ROM.

Items 2, 4 and 9: the same, 167/167 and 33/33 bit-identical, 0 warnings.

Item 10: 186/186 and 33/33 bit-identical, 0 warnings.

Item 11: 190/190 and 33/33 bit-identical, 0 warnings.

Issue #179 (item 2): 204/204 and 33/33 bit-identical, 0 warnings.

Item 12 (GROW holograms): 227/227 and 33/33 bit-identical, 0 warnings.

Item 13 (TECHNO TOWER 5's boss): 266/266 and 33/33 bit-identical, 0 warnings.
