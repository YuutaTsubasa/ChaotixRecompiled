# Issue #180: the opening in widescreen

Reported on 0.16.4: at 16:9 the opening before the title (the city and its
tower, the city shrinking onto the road, the hand and the logo zooming in
with PUSH START) stayed a 4:3 picture between black or floor-only sides, and
the fireball and the searchlight beams were cut at the 4:3 edges.

![opening](images/issue-180-attract.png)

Left 0.16.4, right this change, at 16:9 (53 px a side): frames 520 (the
searchlights), 920 (the fireball), 1100 (the city), 1252 (the city shrinking
onto the road), 1448 (the hand zooming in) and 1470 (the logo) from power-on.

## What the opening is made of

It is the title's game mode `$08` (issue #77), from about frame 380 to the
attract demo at 2024. Followed draw by draw (`--sprites-log`):

- **The city** is graphics bank 85 frames 0-3, two halves at hotspots X 20
  and X 300, scaled 2x (scale 0x80): it spans screen X -120 to 440, 120 px
  beyond each 4:3 edge, down to the bottom of the screen. The 32X blitters
  clip every sprite to the rectangle at SDRAM `$06003834`, which the game
  keeps at the 320 px screen, so only the middle was ever drawn.
- **The fireball** (bank 25 and its glow) comes in from the left of the
  screen, at about frame 900-960.
- **The searchlight beams** (frames ~460-740 and ~1140-1200) are polygons
  (command list op `0x0A`), drawn by the rasterizer at `$06004858`, which
  clips them to the full-screen rectangle at `$06003844`.
- **The shrink** (~1240-1400) is the same city drawn smaller each picture.
  Below it the game fills the city's lines with its black: the "black box"
  over the top of the floor that issue #77 noted. It is the city sprite's own
  art, so it ends where the art ends, now in the margins.
- **The zoom** (~1396-1513): the logo's three pieces (bank 85 frames 10-12)
  and the characters (bank 84), scaled from 0x001 to 0x100. Until they
  settle they reach far past the 4:3 screen.
- The settled title (from ~1513) fits the 4:3 screen; nothing of it lies
  beyond, so it is unchanged. The twinkles (bank 108) are only placed inside
  the 4:3 picture, as the game does.

Rebuilding the city's halves from the ROM's graphics at frame 1100 gives the
margins this change shows, pixel for pixel.

## The change

Widening the game's own clip, as in a level, would make the SH-2 draw more
pixels, and so change its timing, its SDRAM and what the 68K could see. The
game is left exactly as it is instead, and the margins are drawn by the host
(`runtime/attract_wide.h`), output only:

- At every blitter call on the master SH-2 (plain, scaled, warped) in mode
  `$08` with widescreen on, a hook (the same record-only hooks the sprite
  recorder and the title card use, before the call's first instruction, in
  the interpreter and the recompiled code alike) draws the call again from
  the same registers and graphic, with the clip's screen bounds widened to
  the margins (`rasterise_sprite`, which draws as the blitters do and is
  checked against them by `sprites_rebuild_matches_the_blitters`). The bytes
  outside the native columns go to the margin shadow (`Machine::fb_margin`),
  in the game's drawing order; the 4:3 picture is the game's own.
- The polygons' margin parts are drawn by the level polygon hook
  (`patches::level_polygon_margins`, issue #5), now also in the opening.
- The game clears every line of every picture (161 words of 0 from the
  line's first column); the margins are cleared with it
  (`patches::fill_clears_margins`), as in a level.
- The compositor shows the shadow in the margins only for a picture whose
  margins were cleared by the opening's own clear (a mark in the shadow's
  line table bytes, which no margin uses), so a picture drawn before the
  title (or the frame the title starts on) never shows stale margins. The
  SEGA logo and the boot screens keep their bars.

Nothing the machine runs on changes: not the clip, not the SH-2's work, not
the frame buffers or the work RAM. Only the margin shadow (in save states as
before) holds more. In 4:3 nothing is drawn.

## Validation

- `widescreen_attract_goes_on_into_the_margins` (53 px: frames 520, 920,
  1100, 1180, 1252, 1440, 1470; 0.16.4's hashes in the test's comment; the
  settled title 1700 is 0.16.4's) and `..._80` (80 px).
- `attract_4_3_unchanged`: 0.16.4's hashes in 4:3. Over 3000 frames from
  power-on, every picture hash and every whole-machine state hash in 4:3 is
  0.16.4's.
- `widescreen_attract_ram_matches_4_3`: the 68K work RAM is the 4:3 run's on
  every frame up to the attract demo (2020 frames). In the demo, a level,
  the RAM differs widened in any case (issue #7), but the whole machine
  state is 0.16.4's widened one on every frame from 2025 to 3000 (at 53 and
  80 px), and the SH-2s' cycle counts at frame 3000 are the same: the
  opening's drawing left nothing behind.
- `lockstep_widescreen_attract`: interpreter and recompiled code agree bit
  for bit for 2800 frames, through the opening into the demo.
- `widescreen_title_horizon` (`tests/test_wide_title.py`): the centre is the
  4:3 picture on all its frames; the city, the right beam and the fireball
  are in the margins (the city at 600 had black margins before); the SEGA
  logo keeps its bars; the horizon checks of issue #77 are unchanged.
- The unit test `widescreen_render.the_opening_draws_its_margins_host_side`:
  only mode `$08` with margins, the clip and frame buffer untouched, the
  sprite's margin part in the shadow, shown only after the opening's clear.
- `sprites_check_title_and_menus` (53 px, the opening included) still finds
  every blitter byte rebuilt exactly.
- Checked by eye at 53 and 80 px, through both runs of the opening in a
  9000-frame attract loop.

## Not done

- The SEGA logo (another game mode) keeps its bars: its starfield is 316 px
  wide and fades to black, and its zoom's last frames were left as they are.
- With a sprite pack that replaces the opening's graphics, the margins would
  show the original graphics' part there: the replacement layer recomposes
  the picture with the game's (4:3) clip, and copies the margins as they are.
  Not tried with a real pack.
- No rows below the screen in the opening (`--wide-bottom`): they stay black.
