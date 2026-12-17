// The glide into a level's start (issue #136): as a level begins, the two
// characters circle the purple whirlwind, drawn larger or smaller for their
// depth, and on one frame the game puts both at their start point at full
// size -- 30 to 40 pixels away. The 32X original does the same. With the
// glide on, the picture shows them sliding there instead, over kPictures
// pictures, from where and how large they were last drawn.
//
// Like a sprite replacement (sprite_replace.h) this is output only: the
// characters' draws are composed again at other places and scales, and the
// machine's frame buffers, registers, positions and timing are the original
// ones, so replays, ghosts, netplay and lockstep are unaffected.
//
// The characters are the draws with a colour offset (sprite_record.h): 0x12
// the player's, 0x24 the partner's. A character's place is its first draw's
// hotspot and scale; its other draws (Espio's second graphic, a second set)
// move and scale with it. A jump is a picture in which a character drawn
// scaled by kMinScaleJump or more in the picture before is drawn unscaled, at
// least kMinJump pixels away. In play the partner is scaled too, as it comes
// back from the background, but its scale steps by 2 to 4 a frame to 0x100:
// that is no jump. Draws far off the screen (the hotspot over 160 px left or
// right of it, or 128 px above or below) are no character's place and are
// left alone: in WORLD ENTRANCE with one character the picture it is put
// down in also holds its draws at Y 512, the end of its fall from the sky.
//
// A character drawn larger than life at a circle's end was nearer than the
// whirlwind, hidden in it, and starts the glide at its own size. One that
// was falling (kMinFall pictures or more drawn scaled at one X, never
// rising or drawn larger: ISOLATED ISLAND's start, a lone character into
// WORLD ENTRANCE) starts at the size it was drawn and goes on falling to
// its place: dropped to its own size at once, the ball Knuckles falls into
// the island in at 0xB0 lost a third of its width in one picture.
//
// Other things wear a character's colours too (issue #5, 0.17.1): ISOLATED
// ISLAND's projectors ($F4 the player's, $FC the partner's) each show a
// hologram (object $F8, $89A756), the character's own graphic in its own
// colour offset, unscaled and flickering, 28 px above the projector. With a
// GROW monitor on, the player is drawn scaled (0x80) for 20 seconds; a
// hologram coming into a picture became the player's "first draw", unscaled
// and elsewhere -- a jump -- and the glide drew the giant player and the
// hologram moving between the two, at 4:3 and widened alike (the original
// game, and SMOOTH START off, show neither). So a jump also needs:
//  - none of the character's draws near the screen still drawn scaled (the
//    character itself is put down, not something else of its colour drawn
//    beside it), and
//  - where the game's object (GlideAnchor) was at the character's place in
//    the picture before (within kAnchorSlack), that it moved with the place,
//    within kAnchorSlack: a hologram is somewhere the object is not. Where
//    the object was elsewhere it says nothing: the RAM can be a picture
//    ahead of the one shown, and a lone character falling into WORLD
//    ENTRANCE is drawn away from its object.
//
// A character drawn a camera's jump away (issue #136, 0.18.0): in a widened
// level the camera clamp keeps the camera E px inside the level's edges
// (patches.h, kCamClampMin), so where a level starts with the camera at its
// left edge it jumps from 0 to E in one frame as the clamp first runs. The
// 32X never moves it there. As ISOLATED ISLAND starts (a new game from DATA
// LOAD), Knuckles falls as a ball fixed on the screen at X 160: his object
// follows the camera, its X (+8) going from 160 to 160 + E a frame after the
// camera, but its screen X (+$14, which the ball's draw is put at) is worked
// out only every fourth frame. When that comes on the frame between, it is
// 160 - E, and the ball was drawn E px to the left for a picture (four
// frames), then back: the "sudden sideways jump" of the report. Whether it
// comes depends on the frame the level loads on (a new game from DATA LOAD
// has it, ZONE TOUR not), and SMOOTH START has nothing to do with it.
//
// So with `follow_on` (the recorder sets it in a widened picture): a
// character whose object was where it is drawn (screen X = X - camera) at
// the picture before, and whose camera then moved by D, at least kMinJump,
// with the object's X moving by D too (fixed on the screen) while its screen
// X went back by D (still worked out from the X before) is drawn D px
// further, where the object is. Only while the three stay as they were: the
// next time the game works the screen X out it is right again. The machine
// keeps its own picture, as with the glide.
#pragma once
#include <cstdint>
#include <vector>

namespace chaotix {

struct SpriteList;

// A draw composed at another hotspot and scale (8.8, as SpriteDraw::sx).
struct SpriteMove {
    bool on = false;
    int32_t x = 0, y = 0, sx = 0x100, sy = 0x100;
};

// Where the game has a character as a picture goes on display: its object's
// screen position (+$14, +$16 of the objects at $FFE034, the player's, and
// $FFE036, the partner's), which the 68K put in that picture's draw commands.
// Not seen: no object, and the jump is told from the draws alone.
struct GlideAnchor {
    bool seen = false;
    int32_t x = 0, y = 0;
    // The object's X in the level (+8) and the camera's ($FFDFE8), for a
    // screen X left behind by a camera's jump (above).
    int32_t world_x = 0, camera_x = 0;
};

class StartGlide {
public:
    static constexpr int kPictures = 16;  // about a quarter of a second
    static constexpr int kMinJump = 6;         // pixels
    static constexpr int kMinScaleJump = 0x10;  // 8.8
    static constexpr int kMinFall = 4;          // pictures
    static constexpr int kAnchorSlack = 32;     // pixels

    // A picture went on display, with its draw list complete. `moves` gets
    // one entry per draw; true if any draw moves. `anchors`, if given, are
    // the player's and the partner's (see GlideAnchor).
    bool picture(const SpriteList& list, std::vector<SpriteMove>& moves, const GlideAnchor* anchors = nullptr);
    // Whether the next pictures may glide: a character is drawn scaled, or
    // a glide is under way. The recorder follows the frame buffer writes
    // (which composing needs) only then.
    bool watching() const;
    void reset();

    bool glides_on = true;   // glides start (SMOOTH START)
    bool follow_on = false;  // a screen X left behind by a camera's jump is mended (above)
    uint64_t glides = 0;     // glides started
    uint64_t follows = 0;    // characters drawn where their object is after a camera's jump

private:
    struct Place {
        bool seen = false;
        int32_t x = 0, y = 0, s = 0x100;
        bool scaled = false;  // any of the character's draws near the screen is scaled
    };
    struct Glide {
        int step = 0;  // 0 none, else the picture of the glide (1..kPictures)
        Place from;
    };
    static Place place_of(const SpriteList& list, int who);
    Place last_[2];
    GlideAnchor last_anchor_[2];
    Glide glide_[2];
    int fall_[2] = {0, 0};  // pictures falling (see above) up to the last
    // A character's screen X left behind by a camera's jump: how far it is
    // drawn on, while its object's screen X, X and the camera stay so.
    struct Follow {
        bool on = false;
        int32_t dx = 0, x = 0, world_x = 0, camera_x = 0;
    };
    Follow follow_[2];
};

} // namespace chaotix
