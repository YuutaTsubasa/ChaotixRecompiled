// The glide into a level's start (issue #136): which pictures start a glide,
// where the characters' draws are put on the way, and the composed picture
// against the machine's own buffers; on hand-made draw lists and a machine
// without a ROM.
#include "cpu/sh2/sh2.h"
#include "runtime/patches.h"
#include "runtime/sprite_record.h"
#include "runtime/start_glide.h"
#include "runtime/system.h"
#include "test_framework.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace chaotix;

namespace {

SpriteDraw character(int bank, uint8_t colour, int x, int y, int scale) {
    SpriteDraw d;
    d.bank = int16_t(bank);
    d.frame = 0;
    d.colour = colour;
    d.x = x;
    d.y = y;
    d.size = 16;
    if (scale != 0x100) {
        d.kind = SpriteKind::Scaled;
        d.sx = d.sy = scale;
    }
    return d;
}

SpriteList picture(std::initializer_list<SpriteDraw> draws) {
    SpriteList l;
    l.draws = draws;
    return l;
}

} // namespace

TEST(start_glide, a_character_drawn_scaled_then_put_down_glides_there) {
    StartGlide g;
    std::vector<SpriteMove> moves;
    // Circling: the player far off (smaller), drawn scaled.
    CHECK(!g.picture(picture({character(2, 0x12, 200, 70, 0x176)}), moves));
    CHECK(g.watching());
    // Put down 42 pixels lower at full size: the first picture of the glide
    // is still close to where it was.
    CHECK(g.picture(picture({character(2, 0x12, 184, 112, 0x100)}), moves));
    CHECK_EQ(g.glides, 1u);
    CHECK(moves.at(0).on);
    CHECK(std::abs(moves[0].x - 200) <= 1);
    CHECK(moves[0].y < 75);
    CHECK(moves[0].sx > 0x170);
    // On the way it closes in, never overshooting, and ends where the game
    // has it.
    int last_y = moves[0].y, pictures = 1;
    while (g.picture(picture({character(2, 0x12, 184, 112, 0x100)}), moves)) {
        CHECK(moves[0].y >= last_y);
        CHECK(moves[0].y <= 112);
        CHECK(moves[0].sx >= 0x100 && moves[0].sx <= 0x176);
        last_y = moves[0].y;
        ++pictures;
    }
    CHECK_EQ(pictures, StartGlide::kPictures - 1);
    CHECK(!moves[0].on);
    CHECK(!g.watching());
}

TEST(start_glide, in_play_the_partner_scaling_back_to_size_is_no_jump) {
    StartGlide g;
    std::vector<SpriteMove> moves;
    // The partner coming back from the background steps its scale to 0x100.
    for (int s : {0xF0, 0xF4, 0xF8, 0xFC}) CHECK(!g.picture(picture({character(7, 0x24, 150, 100 + (s & 15), s)}), moves));
    CHECK(!g.picture(picture({character(7, 0x24, 150, 94, 0x100)}), moves));
    CHECK_EQ(g.glides, 0u);
    // Nor is a small move with a big change of scale, or a draw that is not
    // a character's.
    g.picture(picture({character(7, 0x24, 150, 100, 0x180)}), moves);
    CHECK(!g.picture(picture({character(7, 0x24, 152, 103, 0x100)}), moves));
    g.picture(picture({character(29, 0, 150, 100, 0x180)}), moves);
    CHECK(!g.picture(picture({character(29, 0, 150, 160, 0x100)}), moves));
    CHECK_EQ(g.glides, 0u);
}

TEST(start_glide, a_characters_draws_move_together_and_one_hidden_starts_at_its_own_size) {
    StartGlide g;
    std::vector<SpriteMove> moves;
    // Espio is two graphics at one hotspot; the player is another character
    // and glides apart. Espio was drawn larger than life (nearer than the
    // whirlwind, hidden in it): he starts at full size, not as a giant.
    g.picture(picture({character(7, 0x24, 122, 88, 0x8A), character(15, 0x24, 122, 88, 0x8A), character(2, 0x12, 198, 72, 0x176)}), moves);
    CHECK(g.picture(picture({character(7, 0x24, 136, 101, 0x100), character(15, 0x24, 136, 101, 0x100),
                             character(10, 0x12, 177, 113, 0x100), character(2, 0x12, 184, 112, 0x100)}),
                    moves));
    CHECK_EQ(g.glides, 2u);
    CHECK(moves[0].on && moves[1].on);
    CHECK_EQ(moves[0].x, moves[1].x);
    CHECK_EQ(moves[0].y, moves[1].y);
    CHECK_EQ(moves[0].sx, 0x100);
    // The player's first draw sets the place; the second keeps its offset,
    // scaled with it.
    CHECK(moves[2].on && moves[3].on);
    CHECK(moves[3].sx > 0x100);
    CHECK(moves[2].x < moves[3].x);
    CHECK(moves[3].x - moves[2].x < 7);
}

TEST(start_glide, a_draw_far_off_the_screen_is_no_place_to_glide_from) {
    // WORLD ENTRANCE with one character (issue #136): it falls from the sky,
    // growing, and the picture in which it is put down also holds its draws
    // at Y 512, scaled 0x10 -- the end of the fall projected far below the
    // screen. The glide starts from the last place on screen, not from
    // there, and the far draws are left alone.
    StartGlide g;
    std::vector<SpriteMove> moves;
    CHECK(!g.picture(picture({character(5, 0x24, 160, 81, 0xE4), character(13, 0x24, 151, 81, 0xE2)}), moves));
    CHECK(!g.picture(picture({character(5, 0x24, 160, 82, 0xE6), character(13, 0x24, 152, 82, 0xE4)}), moves));
    CHECK(g.picture(picture({character(5, 0x24, 168, 512, 0x10), character(13, 0x24, 40, 512, 0x10),
                             character(5, 0x24, 168, 112, 0x100), character(13, 0x24, 160, 112, 0x100)}),
                    moves));
    CHECK_EQ(g.glides, 1u);
    CHECK(!moves[0].on && !moves[1].on);
    CHECK(moves[2].on && moves[3].on);
    CHECK(std::abs(moves[2].x - 160) <= 1);
    CHECK(std::abs(moves[2].y - 82) <= 1);
    // On the way it stays on the screen and ends where the game has it.
    int pictures = 1;
    while (g.picture(picture({character(5, 0x24, 168, 112 + pictures, 0x100), character(13, 0x24, 160, 112 + pictures, 0x100)}), moves)) {
        CHECK(moves[0].y >= 82 && moves[0].y <= 112 + pictures);
        ++pictures;
    }
    CHECK_EQ(pictures, StartGlide::kPictures - 1);
    // A character only far off the screen is not seen.
    StartGlide h;
    h.picture(picture({character(5, 0x24, 160, 82, 0xE6)}), moves);
    CHECK(!h.picture(picture({character(5, 0x24, 168, 512, 0x100)}), moves));
    CHECK_EQ(h.glides, 0u);
}

TEST(start_glide, a_falling_character_keeps_its_size_and_goes_on_falling) {
    // ISOLATED ISLAND (issue #136): Knuckles falls into the level as a ball
    // drawn larger than life, at one X, growing smaller, and is put down 57
    // px lower at full size. He starts the glide at the size he was drawn
    // (0xB0), not shrunk to his own at once, and grows smaller on the way.
    StartGlide g;
    std::vector<SpriteMove> moves;
    for (int i = 0; i < 6; ++i) CHECK(!g.picture(picture({character(2, 0x12, 160, 49 + i, 0xA4 + 2 * i)}), moves));
    CHECK(g.picture(picture({character(2, 0x12, 168, 112, 0x100)}), moves));
    CHECK_EQ(g.glides, 1u);
    CHECK(moves.at(0).on);
    CHECK(std::abs(moves[0].x - 160) <= 1);
    CHECK(moves[0].y < 60);
    CHECK(moves[0].sx < 0xB4);
    int last_y = moves[0].y, last_s = moves[0].sx, pictures = 1;
    while (g.picture(picture({character(2, 0x12, 168, 112, 0x100)}), moves)) {
        CHECK(moves[0].y >= last_y && moves[0].y <= 112);
        CHECK(moves[0].sx >= last_s && moves[0].sx <= 0x100);
        last_y = moves[0].y;
        last_s = moves[0].sx;
        ++pictures;
    }
    CHECK_EQ(pictures, StartGlide::kPictures - 1);
    // Fewer pictures of it, or moving across (circling), it is hidden in the
    // whirlwind and starts at its own size.
    StartGlide h;
    for (int i = 0; i < 3; ++i) h.picture(picture({character(2, 0x12, 160, 49 + i, 0xA4 + 2 * i)}), moves);
    CHECK(h.picture(picture({character(2, 0x12, 168, 112, 0x100)}), moves));
    CHECK_EQ(moves[0].sx, 0x100);
    StartGlide k;
    for (int i = 0; i < 6; ++i) k.picture(picture({character(7, 0x24, 200 - 14 * i, 85, 0x82)}), moves);
    CHECK(k.picture(picture({character(7, 0x24, 136, 101, 0x100)}), moves));
    CHECK_EQ(moves[0].sx, 0x100);
}

TEST(start_glide, a_hologram_beside_a_grown_player_is_no_jump) {
    // Issue #5 on 0.17.1, ISOLATED ISLAND: with a GROW monitor on, Knuckles
    // is drawn scaled 0x80 (two graphics); the orange projector's hologram
    // is his own graphic in his colour, unscaled, 28 px above it, flickering,
    // and drawn before him. It is not where he went.
    StartGlide g;
    std::vector<SpriteMove> moves;
    for (int i = 0; i < 8; ++i) {
        CHECK(!g.picture(picture({character(2, 0x12, 160, 98, 0x80), character(10, 0x12, 150, 110, 0x80)}), moves));
        CHECK(!g.picture(picture({character(2, 0x12, -36, 108, 0x100), character(2, 0x12, 160, 98, 0x80),
                                  character(10, 0x12, 150, 110, 0x80)}),
                         moves));
    }
    CHECK_EQ(g.glides, 0u);
    // The partner coming back from the background beside its (blue
    // projector's) hologram, flickering.
    StartGlide p;
    for (int s : {0x140, 0x13C, 0x138, 0x134}) {
        CHECK(!p.picture(picture({character(4, 0x24, 180, 112, s)}), moves));
        CHECK(!p.picture(picture({character(4, 0x24, 266, 108, 0x100), character(4, 0x24, 180, 112, s - 2)}), moves));
    }
    CHECK_EQ(p.glides, 0u);
}

TEST(start_glide, a_hologram_alone_where_the_object_is_not_is_no_jump) {
    // The same, in a picture without the player (one not drawn, as a
    // flicker can leave it): only the hologram. The player's object is
    // still where he was drawn, so the hologram is not him.
    StartGlide g;
    std::vector<SpriteMove> moves;
    GlideAnchor at[2];
    at[0] = {true, 160, 98};
    CHECK(!g.picture(picture({character(2, 0x12, 160, 98, 0x80)}), moves, at));
    CHECK(!g.picture(picture({character(2, 0x12, -36, 108, 0x100)}), moves, at));
    CHECK(!g.picture(picture({character(2, 0x12, 160, 98, 0x80)}), moves, at));
    at[0] = {true, 163, 98};  // walking on
    CHECK(!g.picture(picture({character(2, 0x12, -36, 108, 0x100)}), moves, at));
    CHECK_EQ(g.glides, 0u);
    // At a level's start the object is put down with the character: a
    // glide, as before.
    StartGlide k;
    at[0] = {true, 200, 70};
    CHECK(!k.picture(picture({character(2, 0x12, 200, 70, 0x176)}), moves, at));
    at[0] = {true, 184, 112};
    CHECK(k.picture(picture({character(2, 0x12, 184, 112, 0x100)}), moves, at));
    CHECK_EQ(k.glides, 1u);
    // An object somewhere else says nothing about the draws: the RAM a
    // picture ahead (ISOLATED ISLAND's fall), or a lone character drawn away
    // from its object (WORLD ENTRANCE).
    StartGlide f;
    at[0] = {true, 168, 112};
    CHECK(!f.picture(picture({character(2, 0x12, 160, 55, 0xB0)}), moves, at));
    CHECK(f.picture(picture({character(2, 0x12, 168, 112, 0x100)}), moves, at));
    StartGlide w;
    at[1] = {true, 168, 512};
    CHECK(!w.picture(picture({character(5, 0x24, 160, 82, 0xE6)}), moves, at));
    CHECK(w.picture(picture({character(5, 0x24, 168, 112, 0x100)}), moves, at));
    CHECK_EQ(f.glides + w.glides, 2u);
}

namespace {

// The player's object (start_glide.h, GlideAnchor): screen X, X and camera.
GlideAnchor object(int x, int y, int world_x, int camera_x) {
    GlideAnchor a;
    a.seen = true;
    a.x = x;
    a.y = y;
    a.world_x = world_x;
    a.camera_x = camera_x;
    return a;
}

} // namespace

TEST(start_glide, a_screen_x_left_behind_by_a_camera_jump_is_drawn_where_the_object_is) {
    // ISOLATED ISLAND from DATA LOAD, widened 61 px (issue #136 on 0.18.0):
    // the ball falls fixed on the screen at X 160 with the camera at 0. The
    // widened clamp moves the camera to 61, the object's X follows it a frame
    // later, and its screen X, worked out in between, is 99 for a picture.
    StartGlide g;
    g.follow_on = true;
    g.glides_on = false;
    std::vector<SpriteMove> moves;
    GlideAnchor at[2] = {object(160, 46, 160, 0), {}};
    CHECK(!g.picture(picture({character(2, 0x12, 160, 46, 0x9E)}), moves, at));
    at[0] = object(99, 47, 221, 61);
    CHECK(g.picture(picture({character(2, 0x12, 99, 47, 0xA0)}), moves, at));
    CHECK(moves[0].on);
    CHECK_EQ(moves[0].x, 160);
    CHECK_EQ(moves[0].y, 47);
    CHECK_EQ(moves[0].sx, 0xA0);
    CHECK_EQ(g.follows, 1u);
    CHECK(g.watching());
    // Shown again while the object's screen X is still the one left behind.
    CHECK(g.picture(picture({character(2, 0x12, 99, 47, 0xA0)}), moves, at));
    CHECK_EQ(moves[0].x, 160);
    // The game works it out again: the picture is its own.
    at[0] = object(160, 48, 221, 61);
    CHECK(!g.picture(picture({character(2, 0x12, 160, 48, 0xA2)}), moves, at));
    CHECK_EQ(g.follows, 2u);
    // A picture drawn before the screen X went wrong is left as it is.
    StartGlide h;
    h.follow_on = true;
    at[0] = object(160, 46, 160, 0);
    h.picture(picture({character(2, 0x12, 160, 46, 0x9E)}), moves, at);
    at[0] = object(99, 47, 221, 61);
    CHECK(!h.picture(picture({character(2, 0x12, 160, 47, 0x9E)}), moves, at));
    // Without it (4:3, where the camera never jumps; or widescreen off) the
    // game's picture.
    StartGlide off;
    at[0] = object(160, 46, 160, 0);
    off.picture(picture({character(2, 0x12, 160, 46, 0x9E)}), moves, at);
    at[0] = object(99, 47, 221, 61);
    CHECK(!off.picture(picture({character(2, 0x12, 99, 47, 0xA0)}), moves, at));
    CHECK_EQ(off.follows, 0u);
}

TEST(start_glide, a_camera_following_a_character_in_play_is_no_camera_jump) {
    StartGlide g;
    g.follow_on = true;
    std::vector<SpriteMove> moves;
    // Running right with the camera on the player: X and camera move on
    // together, and the screen X stays (worked out every frame).
    GlideAnchor at[2];
    for (int i = 0; i < 6; ++i) {
        at[0] = object(160, 112, 400 + 12 * i, 240 + 12 * i);
        CHECK(!g.picture(picture({character(2, 0x12, 160, 112, 0x100)}), moves, at));
    }
    // The screen X a step behind the X (worked out before the move), as in
    // play: not where the object was drawn, so no jump is looked for.
    for (int i = 0; i < 6; ++i) {
        at[0] = object(154, 112, 400 + 12 * i, 240 + 12 * i);
        CHECK(!g.picture(picture({character(2, 0x12, 154, 112, 0x100)}), moves, at));
    }
    // The camera moving on alone (the character stays in the level): its
    // screen X goes back with it, and so does its draw.
    at[0] = object(160, 112, 500, 340);
    g.picture(picture({character(2, 0x12, 160, 112, 0x100)}), moves, at);
    at[0] = object(144, 112, 500, 356);
    CHECK(!g.picture(picture({character(2, 0x12, 144, 112, 0x100)}), moves, at));
    CHECK_EQ(g.follows, 0u);
}

TEST(start_glide, a_character_gone_from_the_picture_ends_its_glide) {
    StartGlide g;
    std::vector<SpriteMove> moves;
    g.picture(picture({character(2, 0x12, 200, 70, 0x176)}), moves);
    CHECK(g.picture(picture({character(2, 0x12, 184, 112, 0x100)}), moves));
    CHECK(!g.picture(picture({}), moves));
    CHECK(!g.picture(picture({character(2, 0x12, 184, 112, 0x100)}), moves));
    g.reset();
    CHECK(!g.watching());
}

namespace {

void put16(std::vector<uint8_t>& v, int x) {
    v.push_back(uint8_t(uint16_t(x) >> 8));
    v.push_back(uint8_t(x));
}

// A 4 x 2 block of pixel value 1 with its hotspot at the top-left corner,
// in the game's graphic format (see test_sprite_record.cpp).
std::vector<uint8_t> block() {
    std::vector<uint8_t> g;
    for (int v : {0, 4, 0, 256}) put16(g, v);
    for (int line = 0; line < 2; ++line) {
        g.push_back(0);
        g.push_back(4);
        put16(g, line * 256);
        for (int i = 0; i < 4; ++i) g.push_back(1);
    }
    g.push_back(0);
    g.push_back(0);
    put16(g, 0);
    return g;
}

void be32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v);
}

uint32_t at(int x, int y) { return uint32_t(0x200 + 512 * y + x) & 0x1FFFF; }

// As test_sprite_replace.cpp's: the hooked routines, a native clip
// rectangle, bank 2 (Knuckles) with block() as frame 0, a line table.
std::unique_ptr<Machine> machine() {
    auto m = std::make_unique<Machine>();
    m->rom.data.resize(0x400000);
    m->reset();
    m->m68k.stopped = true;
    auto code = [&](uint32_t pc, uint16_t op) { m->sdram[pc & 0x3FFFF] = uint8_t(op >> 8); m->sdram[(pc & 0x3FFFF) + 1] = uint8_t(op); };
    code(patches::kSh2RecolourCopy, 0x2F46);
    code(patches::kSh2Blit, 0xD91A);
    code(patches::kSh2BlitScaled, 0xD02C);
    m->sdram[0x3836] = 0x01; m->sdram[0x3837] = 0x40;  // right 320
    be32(m->sdram + 0x383C, 223 << 8);
    m->sdram[0x3840] = 0x00; m->sdram[0x3841] = 0x40;  // scale limits
    m->sdram[0x3842] = 0x04; m->sdram[0x3843] = 0x00;
    be32(m->sdram + 0x3614 + 4 * 2, 0x06010000);
    be32(m->sdram + 0x10000, 0x06010200);
    const std::vector<uint8_t> g = block();
    std::copy(g.begin(), g.end(), m->sdram + 0x10200);
    for (int b = 0; b < 2; ++b)
        for (int y = 0; y < 256; ++y) {
            m->mars.fb[b][2 * y] = uint8_t((0x100 + 0x100 * y) >> 8);
            m->mars.fb[b][2 * y + 1] = 0;
        }
    m->mars.adapter_ctrl = 1;
    m->mars.bitmap_mode = 1;
    m->mars.fb_display = m->mars.fb_select_req = 0;
    return m;
}

void flip(Machine& m) {
    m.mars.fb_display ^= 1;
    m.mars.fb_select_req = m.mars.fb_display;
    if (m.sprites) m.sprites->flipped(m);
}

// The player's draw as the game makes it: the recolour copy into the
// scratch buffer (offset 0x12), then the blitter, and its stores.
void draw_player(Machine& m, int x, int y, int scale) {
    sh2::State c{};
    c.r[1] = 0x06010200; c.r[2] = 0x06005310; c.r[3] = 0x12;
    m.sprites->hook(m, c, patches::kSh2RecolourCopy);
    std::vector<uint8_t> copy = block();
    for (size_t i : {12, 13, 14, 15, 20, 21, 22, 23}) copy[i] = 0x13;  // the pixels, 1 + 0x12
    std::copy(copy.begin(), copy.end(), m.sdram + 0x5310);
    c.r[1] = uint32_t(x); c.r[2] = uint32_t(y); c.r[3] = 0; c.r[4] = 0x06005310; c.r[5] = c.r[6] = uint32_t(scale);
    m.sprites->hook(m, c, scale == 0x100 ? patches::kSh2Blit : patches::kSh2BlitScaled);
    const SpriteList& l = m.sprites->list(m.mars.fb_display ^ 1);
    const SpriteDraw& d = l.draws.back();
    CHECK_EQ(d.colour, 0x12);
    CHECK_EQ(d.bank, 2);
    auto store = [](void* user, uint32_t o, uint8_t v) { static_cast<Machine*>(user)->sh2_write(0, 0x24020000u + o, v, 1); };
    CHECK(rasterise_sprite(d, l.bytes(d), d.size, store, &m));
}

// The per-frame clear of the back buffer: an auto fill of every line.
void clear(Machine& m) {
    for (int y = 0; y < 224; ++y) {
        m.sh2_write(0, 0x20004104, 255, 2);
        m.sh2_write(0, 0x20004106, (0x200 + 512 * y) / 2, 2);
        m.sh2_write(0, 0x20004108, 0x0505, 2);
    }
}

const uint8_t* shown(Machine& m) {
    const uint8_t* fb = m.mars.fb[m.mars.fb_display];
    const uint8_t* margin = m.fb_margin[m.mars.fb_display];
    m.sprites->shown(m, fb, margin);
    return fb;
}

} // namespace

TEST(start_glide, the_picture_shows_the_glide_and_the_machine_keeps_its_own) {
    auto m = machine();
    m->sprites = std::make_shared<SpriteRecorder>();
    m->sprites->set_start_glide(true);
    CHECK(!m->sprites->tracks_writes());  // nothing followed until a glide may come
    // Two pictures circling (half size, at the top), then put down.
    for (int i = 0; i < 2; ++i) {
        clear(*m);
        draw_player(*m, 100, 20, 0x200);
        flip(*m);
    }
    CHECK(m->sprites->tracks_writes());
    clear(*m);
    draw_player(*m, 100, 120, 0x100);
    flip(*m);
    const uint8_t* own = m->mars.fb[m->mars.fb_display];
    CHECK_EQ(own[at(100, 120)], 0x13);  // the machine drew it where the game put it
    const uint8_t* fb = shown(*m);
    CHECK(fb != own);
    CHECK_EQ(fb[at(100, 120)], 0x05);  // in the picture, not there yet: the clear shows
    // It is drawn near where it was, at about its old size.
    int top = -1, width = 0;
    for (int y = 0; y < 224 && top < 0; ++y)
        if (fb[at(100, y)] == 0x13) top = y;
    for (int x = 90; x < 120; ++x) width += top >= 0 && fb[at(x, top)] == 0x13;
    CHECK(top >= 20 && top < 30);
    CHECK(width >= 2 && width < 4);
    CHECK_EQ(own[at(100, 20)], 0x05);
    CHECK_EQ(m->sprites->glide().glides, 1u);
    // Then the glide ends on the game's own picture.
    for (int i = 1; i < StartGlide::kPictures; ++i) {
        clear(*m);
        draw_player(*m, 100, 120, 0x100);
        flip(*m);
    }
    CHECK(shown(*m) == m->mars.fb[m->mars.fb_display]);
    CHECK(!m->sprites->tracks_writes());
}
