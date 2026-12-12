// Eggman walking off the widened screen in INTRODUCTION (issue #5).
//
// INTRODUCTION level 0's scripted scene: Eggman stands by his capsule, then
// walks off to the left at about 3.5 px a picture (his walk cycle, frames 6
// to 10 of graphics bank 107, five pictures each). His actor ($8A6EAC) stops
// him when his world X passes 0xBD0, puts him in his standing pose and leaves
// him there, 49 px left of the 4:3 screen, until the scene needs him again
// about 680 pictures later (he comes back in the middle, in his machine). On
// a 4:3 screen that is out of sight; widened, he stood in the left margin the
// whole time, then blinked away. That is why the scene was kept 4:3.
//
// Nothing of the game changes: his actor, the 68K's command list, the SH-2's
// drawing and the frame buffers are the game's own, so a widened run is the
// same run. This is output only, like card_exit.h: the host follows his
// draws, and when he is put down wholly outside the 4:3 picture, still and
// in another pose, right after walking:
// - his still draw is taken out of the margins again (each margin byte he
//   wrote shows what was under it before he was drawn, unless something has
//   been drawn over him since);
// - and his walk goes on there in his place: his last walk cycle replayed,
//   at the speed of his last steps, until nothing of him is left on the
//   widened screen.
// The 4:3 picture is never touched: only margin bytes (and rows below the
// screen) are. A still Eggman left of the 4:3 picture whose walk was not
// followed (a state loaded meanwhile) is only taken out of the margins.
// Once the game draws him anywhere else, or in another pose, the game's
// drawing is shown again as it is.
#pragma once
#include <cstdint>
#include <vector>

namespace sh2 { struct State; }

namespace chaotix {

class Machine;

namespace intro_exit {

constexpr uint16_t kZone = 6;       // INTRODUCTION
constexpr uint16_t kLevel = 0;
constexpr int kEggmanBank = 107;    // his graphics, in the bank table at SDRAM 0x3614
constexpr int kHistory = 64;        // pictures of his walk kept (two of his 25-picture cycles)
constexpr int kMaxSteps = 160;      // the walk is not followed further than this

// One draw of Eggman into a picture.
struct Draw {
    bool on = false;
    uint32_t graphic = 0;           // the graphic's SH-2 address (canonical)
    int x = 0, y = 0;
    uint32_t flags = 0;
    int16_t clip_left = 0, clip_right = 0;
    int32_t clip_top = 0, clip_bottom = 0;
    std::vector<uint8_t> bytes;     // the graphic as it was when drawn
    int lo = 1 << 30, hi = -(1 << 30);  // the columns it covers on the widened screen
    // The margin bytes it wrote: frame buffer offset, what it wrote, and
    // what was there before.
    struct Byte { uint32_t o; uint8_t his, under; };
    std::vector<Byte> margin;
    bool covered = false;           // a screen flash was drawn over him (patches::is_screen_flash)
};

struct State {
    bool on = false;                // INTRODUCTION 0 in a widened level (set each frame)
    std::vector<uint32_t> frames;   // his bank's graphics
    Draw drawn[2];                  // his draw into each frame buffer
    Draw shown;                     // in the picture on display
    std::vector<Draw> walk;         // his last pictures while he moved
    bool still = false;             // the picture on display has him put down out of the 4:3 picture
    bool walking_on = false;        // and his walk is being carried on
    int steps = 0, period = 1;
    int64_t x0 = 0, step = 0;       // 8.8: where the walk was, how far a picture
    // What the compositor shows in the margins instead of the shadow:
    // 0x100 | the byte, per kOverlayCols x kOverlayRows (card_exit.h's grid).
    bool overlay_on = false;
    std::vector<uint16_t> overlay;
    std::vector<uint32_t> overlay_set;
    uint64_t pictures_carried = 0;  // for tests: pictures with his walk carried on
};

// At the start of each frame, once the widened scene is worked out.
void begin_frame(Machine& m);
// The master SH-2's blitter hooks (patches::sh2_hook).
void blit(Machine& m, const sh2::State& c, uint32_t pc);
// A screen flash (patches::is_screen_flash) is drawn into the back buffer,
// over whatever of him is there: neither his still draw is taken out nor his
// walk carried on over it in that picture.
void screen_flash(Machine& m);
// The displayed frame buffer changed.
void flipped(Machine& m);
// Forget everything (a state was loaded, the patches were installed).
void reset(Machine& m);

} // namespace intro_exit
} // namespace chaotix
