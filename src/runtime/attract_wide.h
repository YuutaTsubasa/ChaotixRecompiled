// The opening (attract) sequence in widescreen (issue #180), and the SEGA
// logo before it (game mode $00, patches::sega_logo_margins): its logo, a
// 32X sprite, flies in and zooms in past the 4:3 edges, drawn into the
// margins as the opening's sprites are; its starfield lies within the 4:3
// screen, so beside it the margins stay black.
//
// The title's game mode ($08, patches::title_margins) runs the intro before
// the settled title: the city and its tower (with the searchlight beams and
// the fireball), the city shrinking onto the road, then the hand and the
// logo zooming in with PUSH START. They are 32X sprites and polygons. The
// sprites are clipped by the blitters to the rectangle at SDRAM 0x06003834,
// which the game keeps at the 320 px screen, and the polygons by the
// rasterizer's rectangle at 0x06003844; the art beyond is the game's own (the
// city's two halves are drawn 2x at hotspots x 20 and 300 and span screen x
// -120 to 440), only clipped.
//
// The game is left exactly as it is: its clip, its SH-2 drawing and timing,
// its frame buffers and the 68K's work RAM. At each blitter call the host
// draws the call again from the same registers and graphic, with the clip's
// screen bounds widened to the margins (sprite_record.h's rasterise_sprite,
// which draws as the blitters do), and keeps the pixels outside the native
// columns in the margin shadow (Machine::fb_margin), in the game's drawing
// order. The polygons' margin parts are drawn by the level polygon hook
// (patches::level_polygon_margins), and the game's per-line clear clears the
// margins with it (patches::fill_clears_margins), so a line it fills (the
// black box over the top of the floor while the city shrinks) is filled
// across the margins too. Nothing the machine reads changes.
//
// The shadow is shown in the margins only for a picture whose margins were
// cleared by the attract's own clear (kMark in the shadow's line table
// bytes, which no margin uses): the first picture of the title and anything
// drawn before keep the margins as #77 shows them, the Mega Drive planes.
#pragma once
#include <cstdint>

namespace sh2 { struct State; }

namespace chaotix {

class Machine;

namespace attract_wide {

// Frame buffer offset in the shadow of each buffer that marks its margins as
// drawn by the attract (the line table's first byte: never a margin byte).
constexpr uint32_t kMark = 0;

// Whether the attract is widened this frame (set at the start of each frame
// by patches::begin_frame, from the settings and the game mode).
bool active(const Machine& m);
// The master SH-2's blitter hooks (patches::sh2_hook).
void blit(Machine& m, const sh2::State& c, uint32_t pc);
// The game cleared a line of the back buffer from its first column: its
// margins are the attract's now.
void cleared(Machine& m);
// Whether the picture on display has the attract's margins.
bool shown(const Machine& m);

} // namespace attract_wide
} // namespace chaotix
