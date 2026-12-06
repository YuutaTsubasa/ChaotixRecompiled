// The title card leaving a widened level's margins (issue #5).
//
// As a level starts, its title card's pieces slide off the screen: the zone's
// box (a black polygon, then a sprite with its frame and the zone's name)
// to the left, the act's plaque (a sprite between two thin polygons) to the
// right. The game deletes each piece on a timer, not when it has left the
// screen (each piece's routine counts down at $28 of its object; the box's,
// $8AC8E4, also sets $FFFDC0 when it is done). On a 4:3 screen they are gone
// by then; in a widened level they are still in the margins, which the 4:3
// screen does not have: the plaque vanished whole from the right margin,
// and the box's last strip from the left one, drawn in the level's colours
// since the card's palette entries are put back as the card ends.
//
// Nothing of the game changes: the pieces' timers, the 68K's objects and the
// frame buffers are the game's own, so a widened run stays the 4:3 one
// (lockstep, the centre checks). The host follows the card's draws into the
// margins and, when a piece that was moving is missing from the next
// picture, keeps showing its last margin pixels, in the colours they were
// drawn in, moved on by its last step at each new picture until they are
// outside the widened screen. Output only, like the sprite recorder. Only a
// piece whose next step would have taken it wholly out of the 4:3 picture
// goes on: one the game deletes in plain view (a thin line under the zone's
// name that it removes halfway across the screen) goes in the margins too,
// as it does in the 4:3 picture.
//
// The card's draws: while $FFFDC0 is clear in a widened level (from a
// level's start until its card is done), the sprites of the title card's
// bank (kCardBank in the bank table, which holds the card's graphics in
// every zone and nothing else in a level) and the axis-aligned rectangles
// the polygon rasterizer draws (the box and the plaque's edges). A picture
// whose card has no sprite in it has no card pieces. A rectangle is taken
// for the card's only by when it is drawn, so one is carried only if it is
// filled from the palette block the card's sprites draw with (0x3C..0x5F,
// the card's own colours, in every zone): a level polygon that happened to
// be an axis-aligned rectangle in those frames is not carried.
//
// Pieces are matched from picture to picture by their graphic (or a
// rectangle's word and size), the nearest to where the last step would have
// taken them; a piece whose graphic changed is still the same piece if one
// of its kind is drawn within kNear px of there, so it is not taken for
// deleted.
//
// The pixels carried are the margins as the picture shows them: with
// replacement graphics, the sprite layer's composed picture (sprite_record.h),
// at the bytes the game's own card drew. A carried pixel whose palette entry
// the game has not changed since is shown through the displayed palette,
// with the character mods' and Chaos Forms' colours. Loading a state (a rewind, a netplay rollback) in
// the middle of a card forgets what is followed, so that card's pieces
// vanish in the margins as before; nothing wrong is drawn.
#pragma once
#include <cstdint>
#include <vector>

namespace sh2 { struct State; }

namespace chaotix {

class Machine;

namespace card_exit {

constexpr uint32_t kCardDone = 0xFDC0;  // 68K work RAM byte: set when the card is done ($8AC8F8)
constexpr int kCardBank = 64;           // the bank table's slot for the card's graphics
constexpr int kMaxSteps = 160;          // a carried piece is dropped after this many pictures

// A pixel of the margins (or of a row below the screen), at screen (x, y).
struct Pixel {
    int16_t x, y;
    uint8_t index;
};

// One draw of the card into a picture.
struct Piece {
    uint64_t key = 0;        // what it is: a sprite's graphic, flags and scale, or a rectangle's word and size
    int x = 0, y = 0;        // where: the sprite's hotspot or the rectangle's top left
    int dx = 0, dy = 0;      // its step since the picture before, when `moving`
    bool moving = false;
    // What of it is in the 4:3 picture: columns nx0..nx1, rows ny0..ny1
    // (none while nx0 > nx1).
    int nx0 = 1 << 30, nx1 = -(1 << 30), ny0 = 1 << 30, ny1 = -(1 << 30);
    std::vector<Pixel> px;   // what of it shows in the margins
};

// A piece the game deleted while it was still in the margins.
struct Carried {
    std::vector<Pixel> px;
    int dx = 0, dy = 0, ox = 0, oy = 0, steps = 0;
    uint16_t pal[256] = {};
};

struct State {
    bool running = false;            // the card is on (set at the start of each frame)
    bool was_running = false;
    uint8_t colour_lo = 0xFF, colour_hi = 0;  // palette indices the card's sprites drew with
    int current = 0;                 // the card's sprite being drawn: its index + 1 in drawn[back]
    std::vector<Piece> drawn[2];     // the card's draws into each frame buffer
    bool has_sprite[2] = {};
    uint16_t pal[2][256] = {};       // the colours each buffer's card was drawn in
    std::vector<uint8_t> owner[2];   // per frame buffer byte: the piece (index + 1) that wrote it last
    std::vector<Piece> shown;        // the card's draws in the picture on display
    uint16_t shown_pal[256] = {};
    std::vector<Carried> carried;
    std::vector<uint32_t> frames;    // the card bank's graphics, this frame
    // What the compositor draws over the margins this frame:
    // palette index << 17 | 0x10000 | the colour it was drawn in.
    bool overlay_on = false;
    std::vector<uint32_t> overlay;
    std::vector<uint32_t> overlay_set;
};

// Overlay grid: screen rows 0 .. kActiveLines + kMaxWideExtraBottom, columns
// -kMaxWideExtra .. kNativeWidth + kMaxWideExtra (patches.h; checked in card_exit.cpp).
constexpr int kOverlayLeft = 80;
constexpr int kOverlayCols = 320 + 2 * kOverlayLeft;
constexpr int kOverlayRows = 224 + 16;

// At the start of each frame, once the widened scene is worked out.
void begin_frame(Machine& m);
// The master SH-2's blitter hooks (patches::sh2_hook).
void blit(Machine& m, const sh2::State& c, uint32_t pc);
// A polygon about to be drawn into the margins: its piece (index + 1), or 0.
int polygon(Machine& m, int n, const int* vx, const int* vy, uint16_t word);
// A byte written into the back buffer's margin shadow at offset o by `piece`
// (0: not the card's).
void wrote(Machine& m, uint32_t o, int piece);
// A byte the card's current sprite wrote into the 4:3 picture.
void wrote_native(Machine& m, uint32_t o);
// The displayed frame buffer changed.
void flipped(Machine& m);
// Forget everything (a state was loaded, the patches were installed).
void reset(Machine& m);

} // namespace card_exit
} // namespace chaotix
