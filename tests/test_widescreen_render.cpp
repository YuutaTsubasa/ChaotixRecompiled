#include "runtime/patches.h"
#include "runtime/attract_wide.h"
#include "cpu/sh2/sh2.h"
#include "runtime/system.h"
#include "game/recomp_dispatch.h"
#include "test_framework.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

using namespace chaotix;

namespace {
constexpr uint8_t native_clip[] = {0, 0, 1, 0x40, 0, 0, 0, 0, 0, 0, 0xDF, 0};
uint32_t read32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
           (uint32_t(p[2]) << 8) | p[3];
}
std::unique_ptr<Machine> level_machine() {
    auto m = std::make_unique<Machine>();
    m->rom.data.resize(0x400000);
    std::copy(std::begin(native_clip), std::end(native_clip), m->rom.data.begin() + patches::kClipRectRom);
    m->reset();
    std::copy(std::begin(native_clip), std::end(native_clip), m->sdram + patches::kClipRectSdram);
    m->m68k.stopped = true;
    m->vdp.reg[12] = 1;
    m->vdp.reg[16] = patches::kLevelPlaneSize;
    m->level_seen_frame = m->frame_count;
    m->level_scene = patches::scene_key(*m);
    m->plane_shift = patches::plane_shift_for(53);
    m->wide_extra = 53;
    m->wide_extra_bottom = 16;
    return m;
}
// These tests drive begin_frame directly, so the level engine never runs.
// Moving the level to another place stands in for it running there, which is
// what records the scene whose tiles the plane ring now holds.
void stand_in_for_the_engine_in(Machine& m, uint8_t zone, uint8_t level) {
    m.wram[0xDFF3] = zone;
    m.wram[0xDFF5] = level;
    m.level_seen_frame = m.frame_count;
    m.level_scene = patches::scene_key(m);
}
bool shadow_is_clear(const Machine& m) {
    for (const auto& bank : m.fb_margin)
        for (uint8_t b : bank) if (b != 0) return false;
    return true;
}
}

TEST(widescreen_render, new_machine_has_cleared_margins) {
    // Poison allocator storage so this does not depend on fresh OS pages.
    void* storage = ::operator new(sizeof(Machine));
    std::memset(storage, 0xA5, sizeof(Machine));
    std::unique_ptr<Machine> m(new (storage) Machine());
    CHECK(shadow_is_clear(*m));
}

TEST(widescreen_render, reset_discards_pixels_from_both_shadow_banks) {
    auto m = level_machine();
    std::memset(m->fb_margin, 0xA5, sizeof m->fb_margin);
    m->reset();
    CHECK(shadow_is_clear(*m));
}

TEST(widescreen_render, bottom_clip_tracks_extra_rows_in_fixed_point_and_restores) {
    auto m = level_machine();
    auto* clip = m->sdram + patches::kClipRectSdram;
    patches::begin_frame(*m);
    CHECK(m->wide_active);
    CHECK_EQ(read32(clip + 8), uint32_t(239 << 8));
    CHECK_EQ(read32(clip + 4), 0u);
    CHECK_EQ(uint16_t(clip[0] << 8 | clip[1]), uint16_t(-56));
    CHECK_EQ(uint16_t(clip[2] << 8 | clip[3]), uint16_t(376));

    m->wide_extra_bottom = 0;
    patches::begin_frame(*m);
    CHECK_EQ(read32(clip + 8), uint32_t(223 << 8));
    m->wide_extra_bottom = 99;
    patches::begin_frame(*m);
    CHECK_EQ(read32(clip + 8), uint32_t(239 << 8));
    m->level_seen_frame = ~0ull;
    patches::begin_frame(*m);
    CHECK(!m->wide_active);
    CHECK(std::equal(std::begin(native_clip), std::end(native_clip), clip));
}

TEST(widescreen_render, a_letterbox_the_game_sets_keeps_its_bounds) {
    // Issue #147: AMAZING ARENA's boss closes the clip into a letterbox (top
    // and bottom move in, left and right stay 0 and 320) and opens it again.
    // The sides are still widened; the top and bottom are the game's.
    auto m = level_machine();
    auto* clip = m->sdram + patches::kClipRectSdram;
    auto put32 = [&](int at, uint32_t v) {
        for (int i = 0; i < 4; ++i) clip[at + i] = uint8_t(v >> (24 - 8 * i));
    };
    auto put16 = [&](int at, int16_t v) { clip[at] = uint8_t(uint16_t(v) >> 8); clip[at + 1] = uint8_t(v); };
    auto left = [&] { return int16_t(clip[0] << 8 | clip[1]); };
    auto right = [&] { return int16_t(clip[2] << 8 | clip[3]); };
    // The game's letterbox, as measured: 0, 320, 0x43 << 8, 0x9C << 8.
    put16(0, 0);
    put16(2, 320);
    put32(4, 0x43u << 8);
    put32(8, 0x9Cu << 8);
    patches::begin_frame(*m);
    CHECK(m->wide_active);
    CHECK_EQ(left(), -56);
    CHECK_EQ(right(), 376);
    CHECK_EQ(read32(clip + 4), 0x43u << 8);
    CHECK_EQ(read32(clip + 8), 0x9Cu << 8);
    // Next frame, with the patch's own sides in place: the bottom still stays.
    patches::begin_frame(*m);
    CHECK_EQ(read32(clip + 8), 0x9Cu << 8);
    // Opened again to the screen's bottom: the extra rows are added back.
    put32(4, 0);
    put32(8, 223u << 8);
    patches::begin_frame(*m);
    CHECK_EQ(read32(clip + 8), 239u << 8);
    // Sides the game narrows itself are left as they are too.
    put16(0, 32);
    put16(2, 288);
    patches::begin_frame(*m);
    CHECK_EQ(left(), 32);
    CHECK_EQ(right(), 288);
    put16(0, 0);
    put16(2, 320);
    patches::begin_frame(*m);
    CHECK_EQ(left(), -56);
    CHECK_EQ(right(), 376);
    // Widescreen turned off in the middle of the letterbox: the sides go back
    // to the screen's, the game's bottom stays.
    put32(4, 0x43u << 8);
    put32(8, 0x9Cu << 8);
    patches::begin_frame(*m);
    m->level_seen_frame = ~0ull;
    patches::begin_frame(*m);
    CHECK(!m->wide_active);
    CHECK(!m->clip_overridden);
    CHECK_EQ(left(), 0);
    CHECK_EQ(right(), 320);
    CHECK_EQ(read32(clip + 4), 0x43u << 8);
    CHECK_EQ(read32(clip + 8), 0x9Cu << 8);
}

TEST(widescreen_render, the_games_rectangle_command_keeps_the_widened_clip) {
    // Issue #5: TECHNO TOWER 5's boss arena sends the whole screen as its
    // rectangle every frame (the 68K's command, $06000B2E), and the handler
    // stores the native clip mid-frame. The hook before that store widens the
    // screen's own bounds as begin_frame does; bounds the game narrowed stay.
    auto m = level_machine();
    for (uint32_t i = 0; i < 6; ++i) {
        m->sdram[patches::kClipRectCodeSdram + 2 * i] = uint8_t(patches::kClipRectCode[i] >> 8);
        m->sdram[patches::kClipRectCodeSdram + 2 * i + 1] = uint8_t(patches::kClipRectCode[i]);
    }
    const uint32_t literal = 0x06000000u + patches::kClipRectSdram + 8;
    for (uint32_t i = 0; i < 4; ++i) m->sdram[patches::kClipRectLiteralSdram + i] = uint8_t(literal >> (24 - 8 * i));
    patches::begin_frame(*m);
    CHECK(m->clip_overridden);
    sh2::State c{};
    auto command = [&](uint32_t l, uint32_t r, uint32_t t, uint32_t b) {
        c.r[1] = l; c.r[2] = r; c.r[3] = t; c.r[4] = b;
        patches::sh2_hook(*m, c, patches::kSh2ClipRect);
    };
    // The whole screen, as the arena sends it (bottom clamped to 224).
    command(0, 320, 0, 224u << 8);
    CHECK_EQ(int32_t(c.r[1]), -56);
    CHECK_EQ(int32_t(c.r[2]), 376);
    CHECK_EQ(c.r[3], 0u);
    CHECK_EQ(c.r[4], 239u << 8);
    command(0, 320, 0, 223u << 8);
    CHECK_EQ(c.r[4], 239u << 8);
    // AMAZING ARENA's letterbox: the sides widen, the top and bottom stay.
    command(0, 320, 0x48u << 8, 0x97u << 8);
    CHECK_EQ(int32_t(c.r[1]), -56);
    CHECK_EQ(int32_t(c.r[2]), 376);
    CHECK_EQ(c.r[3], 0x48u << 8);
    CHECK_EQ(c.r[4], 0x97u << 8);
    // Sides the game narrows stay.
    command(32, 288, 0, 224u << 8);
    CHECK_EQ(c.r[1], 32u);
    CHECK_EQ(c.r[2], 288u);
    CHECK_EQ(c.r[4], 239u << 8);
    // No rows below the screen: the game's bottom stays.
    m->wide_extra_bottom = 0;
    patches::begin_frame(*m);
    command(0, 320, 0, 224u << 8);
    CHECK_EQ(int32_t(c.r[1]), -56);
    CHECK_EQ(c.r[4], 224u << 8);
    // Other code at that address, the slave, or no widened level: untouched.
    m->sdram[patches::kClipRectCodeSdram] = 0;
    command(0, 320, 0, 224u << 8);
    CHECK_EQ(c.r[1], 0u);
    m->sdram[patches::kClipRectCodeSdram] = uint8_t(patches::kClipRectCode[0] >> 8);
    c.id = 1;
    command(0, 320, 0, 224u << 8);
    CHECK_EQ(c.r[1], 0u);
    c.id = 0;
    m->level_seen_frame = ~0ull;
    patches::begin_frame(*m);
    CHECK(!m->clip_overridden);
    command(0, 320, 0, 224u << 8);
    CHECK_EQ(c.r[1], 0u);
    CHECK_EQ(c.r[2], 320u);
}

TEST(widescreen_render, extra_rows_display_shadow_sprites_including_centre) {
    auto m = level_machine();
    std::memset(m->fb_margin, 0, sizeof m->fb_margin);
    patches::begin_frame(*m);
    m->mars.adapter_ctrl = 1;
    m->mars.bitmap_mode = 0x81;
    m->mars.pal[1] = 31;       // native-buffer sentinel: red
    m->mars.pal[2] = 31 << 5;  // sprite: green
    auto* fb = m->mars.fb[1];
    for (int y = 0; y < kActiveLines; ++y) {
        const uint32_t word = (patches::kFbLineBase + uint32_t(y) * patches::kFbLineStride) / 2;
        fb[y * 2] = uint8_t(word >> 8);
        fb[y * 2 + 1] = uint8_t(word);
    }
    for (int y : {223, 224, 239}) {
        const uint32_t base = patches::kFbLineBase + uint32_t(y) * patches::kFbLineStride;
        fb[base + 160] = 1;
        fb[base + 161] = 1;
        m->sh2_write(0, 0x24020000 + base + 160, 2, 1);
        m->sh2_write(0, 0x24020000 + base + 320, 2, 1);
        CHECK_EQ(m->fb_margin[1][base + 320], 2);
        if (y >= kActiveLines) {
            CHECK_EQ(m->fb_margin[1][base + 160], 2);
            CHECK_EQ(fb[base + 160], 1);
        }
    }
    m->mars.fb_display = m->mars.fb_select_req = 1;
    m->run_frame();
    CHECK_EQ(m->fb_height, 240);
    for (int y : {223, 224, 239}) {
        CHECK_EQ(m->framebuffer[y * kScreenWidth + 53 + 160], 0xFF00FF00u);
        CHECK_EQ(m->framebuffer[y * kScreenWidth + 53 + 320], 0xFF00FF00u);
        CHECK_EQ(m->framebuffer[y * kScreenWidth + 53 + 161], y < kActiveLines ? 0xFFFF0000u : 0xFF000000u);
    }
}

TEST(widescreen_render, a_rectangle_with_the_screens_corners_is_a_screen_flash) {
    // Issue #5: the flash as Espio breaks out of his capsule in INTRODUCTION.
    const int fx[] = {0, 320, 320, 0}, fy[] = {0, 0, 224, 224};
    CHECK(patches::is_screen_flash(4, fx, fy));
    const int gx[] = {320, 0, 0, 320}, gy[] = {224, 224, 0, 0};  // another order
    CHECK(patches::is_screen_flash(4, gx, gy));
    const int hx[] = {0, 319, 319, 0}, hy[] = {0, 0, 223, 223};  // the native screen exactly
    CHECK(patches::is_screen_flash(4, hx, hy));
    // Not the whole screen: the title card's bars, a box, a slanted quad.
    const int ax[] = {0, 200, 200, 0}, ay[] = {128, 128, 184, 184};
    CHECK(!patches::is_screen_flash(4, ax, ay));
    const int bx[] = {0, 320, 320, 0}, by[] = {0, 0, 200, 224};
    CHECK(!patches::is_screen_flash(4, bx, by));
    const int cx[] = {-28, 340, 330, -20}, cy[] = {-21, -10, 240, 230};
    CHECK(!patches::is_screen_flash(4, cx, cy));
    const int dx[] = {0, 320, 0}, dy[] = {0, 224, 224};  // a triangle
    CHECK(!patches::is_screen_flash(3, dx, dy));
    const int ex[] = {0, 320, 320, 320}, ey[] = {0, 0, 224, 0};  // three corners
    CHECK(!patches::is_screen_flash(4, ex, ey));
}

TEST(widescreen_render, the_intro_eggman_scene_is_widened) {
    // Issue #5: INTRODUCTION level 0's scripted scene (Eggman, then Metal
    // Sonic) used to be kept 4:3 while the script's C21C bit 2 was set.
    // It is widened like the rest of the level now; Eggman, whom the game
    // leaves standing just outside the 4:3 screen, walks on off the widened
    // one host-side (runtime/intro_exit.h).
    auto m = level_machine();
    stand_in_for_the_engine_in(*m, 6, 0); // INTRODUCTION, level zero
    m->vdp.cram[0] = 0x000E;
    m->wram[patches::kPlaneAStruct] = 1; // camera is past the left level edge
    m->run_frame();
    CHECK(m->wide_active);
    CHECK_EQ(m->framebuffer[0], 0xFFFF0000u);

    // The encounter sets bit2; unrelated camera bits are already present.
    m->wram[0xC21C] = 0x24;
    m->run_frame();
    CHECK(m->wide_active);
    CHECK_EQ(m->fb_width, 426);
    CHECK_EQ(m->fb_height, 240);
    CHECK(!std::equal(std::begin(native_clip), std::end(native_clip),
                      m->sdram + patches::kClipRectSdram));
    CHECK_EQ(m->framebuffer[0], 0xFFFF0000u);
    CHECK_EQ(m->framebuffer[425], 0xFFFF0000u);
}

TEST(widescreen_render, the_intro_scene_flag_changes_nothing) {
    // No level is narrowed by the camera flags any more, the encounter's
    // bit 2 included.
    auto m = level_machine();
    for (uint8_t flags : {uint8_t(0), uint8_t(2), uint8_t(4), uint8_t(0x24), uint8_t(0x80)})
        for (uint8_t zone : {uint8_t(0), uint8_t(3), uint8_t(5), uint8_t(6)}) {
            stand_in_for_the_engine_in(*m, zone, 0);
            m->wram[0xC21C] = flags;
            patches::begin_frame(*m);
            CHECK(m->wide_active);
        }
}

TEST(widescreen_render, the_special_stage_is_found_whatever_the_game_mode) {
    // Issue #21: a giant ring starts the special stage from a level, and the
    // game mode stays the level's (0x18); only the stage select uses 0x20.
    auto m = std::make_unique<Machine>();
    for (int i = 0; i < 8; ++i) {
        m->sdram[patches::kSpecialProjectSdram + 2 * uint32_t(i)] = uint8_t(patches::kSpecialProjectCode[i] >> 8);
        m->sdram[patches::kSpecialProjectSdram + 2 * uint32_t(i) + 1] = uint8_t(patches::kSpecialProjectCode[i]);
    }
    for (int i = 0; i < 4; ++i) {
        m->sdram[patches::kSpecialRectSdram + 2 * uint32_t(i)] = uint8_t(uint16_t(patches::kSpecialRect[i]) >> 8);
        m->sdram[patches::kSpecialRectSdram + 2 * uint32_t(i) + 1] = uint8_t(patches::kSpecialRect[i]);
    }
    for (uint8_t mode : {uint8_t(0x18), uint8_t(0x20)}) {
        m->wram[patches::kGameMode] = 0;
        m->wram[patches::kGameMode + 1] = mode;
        CHECK(patches::special_stage_active(*m));
    }
    // A level's own rectangle is not the special stage, code or not.
    m->sdram[patches::kSpecialRectSdram + 1] = 0;
    CHECK(!patches::special_stage_active(*m));
}

TEST(widescreen_render, world_entrance_and_its_ending_are_widened) {
    // Issue #61 (formerly #13 and #56, kept 4:3): the lobby (levels 0 and 1)
    // and the final boss (2) are widened. Issue #5: so are the ending's white
    // scenes (3-6), told by their empty planes from the bonus stage's load,
    // which is WORLD ENTRANCE 3 too for a few frames, its picture in plane A.
    auto m = level_machine();
    stand_in_for_the_engine_in(*m, 7, 0);
    patches::begin_frame(*m);
    CHECK(m->wide_active);
    for (uint8_t level = 0; level <= 7; ++level) {
        stand_in_for_the_engine_in(*m, 7, level);
        CHECK_EQ(patches::wide_zone(*m), level <= patches::kFinalBossLevel);
        CHECK_EQ(patches::ending_scene(*m), level > patches::kFinalBossLevel && level <= patches::kLastEndingLevel);
    }
    // The camera at X 0: nothing is cut, the planes being empty.
    for (uint8_t level = 3; level <= 6; ++level) {
        stand_in_for_the_engine_in(*m, 7, level);
        patches::begin_frame(*m);
        CHECK(m->wide_active);
        CHECK_EQ(patches::margin_cut(*m, 53).left, 0);
    }
    // A tile in plane A (the bonus stage loading): not the ending.
    const uint32_t nt = uint32_t(m->vdp.reg[2] & 0x38) << 10;
    m->vdp.vram[nt + 2 * 100 + 1] = 0x23;
    stand_in_for_the_engine_in(*m, 7, 3);
    CHECK(!patches::ending_scene(*m));
    patches::begin_frame(*m);
    CHECK(!m->wide_active);
    m->vdp.vram[nt + 2 * 100 + 1] = 0;
    // WORLD ENTRANCE 7, a black screen, stays as it was.
    stand_in_for_the_engine_in(*m, 7, 7);
    patches::begin_frame(*m);
    CHECK(!m->wide_active);
}

TEST(widescreen_render, the_title_shows_its_margins_without_patching_the_game) {
    // Issue #77: the title (mode $08) shows the horizon the game already draws
    // in its planes' margins; it is not a widened scene, so nothing the game
    // sees changes: no level margins, the SH-2's clip and rectangles native.
    auto m = level_machine();
    m->wide_enabled = true;
    m->level_seen_frame = ~0ull;
    auto mode = [&](uint16_t v) { m->wram[patches::kGameMode] = uint8_t(v >> 8); m->wram[patches::kGameMode + 1] = uint8_t(v); };
    const uint16_t modes[] = {0x00, 0x04, 0x0C, 0x10, 0x14, 0x08, 0x18, 0x38, 0x58, 0x60};
    for (uint16_t v : modes) {
        mode(v);
        CHECK_EQ(patches::title_margins(*m), v == 0x08);
    }
    mode(0x08);
    uint8_t sdram[0x40];
    std::memcpy(sdram, m->sdram + patches::kClipRectSdram, sizeof sdram);
    for (int i = 0; i < 3; ++i) patches::begin_frame(*m);
    CHECK(!m->wide_active);
    CHECK(!m->wide_special);
    CHECK(!m->clip_overridden);
    CHECK(std::memcmp(sdram, m->sdram + patches::kClipRectSdram, sizeof sdram) == 0);
}

TEST(widescreen_render, the_opening_draws_its_margins_host_side) {
    // Issue #180: in the title's mode $08 (and the SEGA logo's $00) the
    // blitters' calls are drawn again by the host with the clip widened, and
    // what lies outside the native columns goes to the margin shadow. The machine is not touched: the
    // clip, the frame buffer and the SH-2's view stay the game's.
    auto m = level_machine();
    m->wide_enabled = true;
    m->level_seen_frame = ~0ull;
    auto mode = [&](uint16_t v) { m->wram[patches::kGameMode] = uint8_t(v >> 8); m->wram[patches::kGameMode + 1] = uint8_t(v); };
    for (uint16_t v : {0x00, 0x14, 0x08, 0x18, 0x38, 0x60}) {
        mode(v);
        patches::begin_frame(*m);
        CHECK_EQ(m->attract_wide, v == 0x08 || v == 0x00);  // the opening, the SEGA logo
        CHECK_EQ(patches::sega_logo_margins(*m), v == 0x00);
    }
    mode(0x08);
    m->wide_extra = 0;
    patches::begin_frame(*m);
    CHECK(!m->attract_wide);  // 4:3: nothing to draw
    m->wide_extra = 53;
    patches::begin_frame(*m);
    CHECK(m->attract_wide);
    CHECK(!m->level_poly_on);  // not a level: its title card and Eggman stay off
    // The plain blitter's first instruction, and a graphic in SDRAM: 16
    // pixels of colour 5 on its line 0, from 8 left of its hotspot.
    m->sdram[patches::kSh2Blit & 0x3FFFF] = 0xD9;
    m->sdram[(patches::kSh2Blit & 0x3FFFF) + 1] = 0x1A;
    const uint8_t graphic[] = {0xFF, 0xF8, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x08, 0x00, 0x00,
                               5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 0, 0, 0, 0};
    std::copy(std::begin(graphic), std::end(graphic), m->sdram + 0x30000);
    uint8_t before[0x40];
    std::memcpy(before, m->sdram + patches::kClipRectSdram, sizeof before);
    std::vector<uint8_t> fb(m->mars.fb[m->mars.fb_display ^ 1], m->mars.fb[m->mars.fb_display ^ 1] + 0x20000);
    sh2::State c{};
    c.id = 0;
    c.r[1] = 4;    // hotspot x: columns -4..11
    c.r[2] = 100;  // line 100
    c.r[3] = 0;
    c.r[4] = 0x06030000;
    const int back = (m->mars.fb_display ^ 1) & 1;
    std::memset(m->fb_margin[back], 0, sizeof m->fb_margin[back]);
    patches::sh2_hook(*m, c, patches::kSh2Blit);
    const uint32_t line = patches::kFbLineBase + 100 * patches::kFbLineStride;
    for (int x = -4; x < 0; ++x) CHECK_EQ(m->fb_margin[back][(line + uint32_t(x)) & 0x1FFFF], 5);
    CHECK_EQ(m->fb_margin[back][(line - 5) & 0x1FFFF], 0);
    for (int x = 0; x < 12; ++x) CHECK_EQ(m->fb_margin[back][line + uint32_t(x)], 0);  // the game draws those
    CHECK(std::memcmp(before, m->sdram + patches::kClipRectSdram, sizeof before) == 0);
    CHECK(std::equal(fb.begin(), fb.end(), m->mars.fb[back]));
    // Shown only once the attract's own clear has been into that picture.
    CHECK(!attract_wide::shown(*m));
    m->mars.fb_display ^= 1;
    CHECK(!attract_wide::shown(*m));
    m->fb_margin[back][attract_wide::kMark] = 1;
    CHECK(attract_wide::shown(*m));
    // Out of the title, the marks go.
    mode(0x18);
    patches::begin_frame(*m);
    CHECK(!attract_wide::shown(*m));
    CHECK_EQ(m->fb_margin[back][attract_wide::kMark], 0);
}

TEST(widescreen_render, the_menus_carry_their_tiled_backdrop_into_the_margins) {
    // Issue #135: DATA LOAD ($60), TRAINING and PLAY STYLE ($68) and PLAYER
    // SELECT ($48) have a 32X backdrop tiled every 64 px. The margins carry
    // it on, a pixel's place in the tile taken from most of the tiles, so a
    // character on one tile stays where it is.
    auto m = level_machine();
    auto mode = [&](uint16_t v) { m->wram[patches::kGameMode] = uint8_t(v >> 8); m->wram[patches::kGameMode + 1] = uint8_t(v); };
    for (uint16_t v : {0x00, 0x08, 0x18, 0x20, 0x38, 0x48, 0x58, 0x60, 0x68}) {
        mode(v);
        CHECK_EQ(patches::menu_margins(*m), v == 0x48 || v == 0x60 || v == 0x68);
    }
    // A packed-pixel picture: every line at 0x200, pixel x the colour
    // 1 + x % 64, and on tile 1 (x 64-127) a "character" in colour 200.
    m->mars.adapter_ctrl = 1;
    m->mars.bitmap_mode = 1;
    m->mars.screen_shift = 0;
    m->mars.fb_display = 0;
    uint8_t* fb = m->mars.fb[0];
    for (int ln = 0; ln < kActiveLines; ++ln) {
        const uint32_t line = 0x100 + uint32_t(ln) * 0x100;
        fb[ln * 2] = uint8_t(line >> 8);
        fb[ln * 2 + 1] = uint8_t(line);
        for (int x = 0; x < kNativeWidth; ++x) fb[line * 2 + uint32_t(x)] = uint8_t(1 + x % patches::kMenuTile);
    }
    for (int i = 0; i < 256; ++i) m->mars.pal[i] = uint16_t(i * 97);  // all different
    CHECK(patches::menu_backdrop_tiled(*m));
    const uint32_t row0 = 0x100 * 2;
    for (int x = 70; x < 110; ++x) fb[row0 + uint32_t(x)] = 200;
    const int extra = 53, n = kNativeWidth + 2 * extra;
    std::vector<uint32_t> out(size_t(n), 0);
    m->render_line32x(0, out.data(), extra, false, nullptr, nullptr, patches::kMenuTile);
    bool tiled = true;
    for (int x = -extra; x < 0; ++x) tiled = tiled && out[size_t(extra + x)] == out[size_t(extra + x + 192)];
    for (int x = kNativeWidth; x < kNativeWidth + extra; ++x) tiled = tiled && out[size_t(extra + x)] == out[size_t(extra + x - 128)];
    CHECK(tiled);
    // Where the character is, the margin has the backdrop, not the character.
    // (x -44 is the place in the tile of x 84, where the character is.)
    CHECK(out[size_t(extra + 84)] != out[size_t(extra - 44)]);
    CHECK_EQ(out[size_t(extra - 44)], out[size_t(extra + 84 + 64)]);
    // Without repeat, the margins stay transparent.
    std::vector<uint32_t> plain(size_t(n), 1);
    m->render_line32x(0, plain.data(), extra, false);
    CHECK_EQ(plain[0], 0u);
    CHECK_EQ(plain[size_t(n - 1)], 0u);
    // A picture that is not tiled (the title, still up as the mode begins)
    // is not carried on.
    for (int ln = 0; ln < kActiveLines; ++ln)
        for (int x = 0; x < kNativeWidth; ++x) fb[0x200 + uint32_t(ln) * 0x200 + uint32_t(x)] = uint8_t((x * 7 + ln) % 251);
    CHECK(!patches::menu_backdrop_tiled(*m));
}

TEST(widescreen_render, a_lobby_room_shows_its_surroundings_above_the_floor) {
    // Issue #61: the stage select room holds the camera at 2816..2816; its
    // margins would show the corridor beside it and, as it scrolls down,
    // blocks the engine never draws. They were black; since issue #5 they
    // show what is beside the room down to world row kRoomFloorY (what the
    // corridor shows of it), black below, but for the pillars beside the
    // room, which carry on down (patches::kRoomPillars). A wide range is no room: its
    // ends move as the player goes on, and what lies beyond them was just in
    // view.
    auto m = level_machine();
    auto put = [&](uint32_t at, int v) { m->wram[at] = uint8_t(v >> 8); m->wram[at + 1] = uint8_t(v); };
    auto clip = [&](uint32_t at) { return int16_t(m->sdram[patches::kClipRectSdram + at] << 8 | m->sdram[patches::kClipRectSdram + at + 1]); };
    stand_in_for_the_engine_in(*m, 7, 0);
    put(patches::kPlaneAStruct, 2816);
    put(patches::kPlaneAStruct + 0xA, 2816);
    put(patches::kPlaneAStruct + 0x8, 2816);
    patches::begin_frame(*m);
    CHECK(m->wide_active);
    const patches::MarginCut room = patches::margin_cut(*m, 53);
    CHECK_EQ(room.left, 0);
    CHECK_EQ(room.right, 0);
    CHECK(m->lobby_room_left && m->lobby_room_right);
    CHECK(m->room_on);
    CHECK_EQ(m->room_floor_line, patches::kRoomFloorY);
    CHECK_EQ(m->room_pillar_n, 6);
    CHECK_EQ(m->room_pillar_x0[0], -80);
    CHECK_EQ(m->room_pillar_x1[5], 400);
    CHECK_EQ(m->room_pillar_mirror[0], patches::kNoMirror);
    CHECK_EQ(m->room_pillar_src[0], 96);
    // Scrolled down 112 px, the floor row is 112 lines up the screen.
    put(patches::kPlaneAStruct + 0x10, 112);
    patches::begin_frame(*m);
    CHECK_EQ(m->room_floor_line, patches::kRoomFloorY - 112);
    CHECK_EQ(m->room_pillar_src[0], 96 - 112);
    put(patches::kPlaneAStruct + 0x10, 0);
    // The Combi Catcher: its two pillars, mirrored about the 4:3 edges.
    put(patches::kPlaneAStruct, 1552);
    put(patches::kPlaneAStruct + 0xA, 1552);
    put(patches::kPlaneAStruct + 0x8, 1552);
    patches::begin_frame(*m);
    CHECK(m->room_on);
    CHECK_EQ(m->room_pillar_n, 2);
    CHECK_EQ(m->room_pillar_x0[0], -16);
    CHECK_EQ(m->room_pillar_mirror[0], 0);
    CHECK_EQ(m->room_pillar_mirror[1], 320);
    // The SH-2 still draws nothing there: none of the room's own objects show.
    CHECK_EQ(clip(0), 0);
    CHECK_EQ(clip(2), 320);
    put(patches::kPlaneAStruct, 1573);
    put(patches::kPlaneAStruct + 0xA, 1552);
    put(patches::kPlaneAStruct + 0x8, 7872);
    patches::begin_frame(*m);
    CHECK(!m->room_on);
    const patches::MarginCut corridor = patches::margin_cut(*m, 53);
    CHECK_EQ(corridor.left, 0);
    CHECK_EQ(corridor.right, 0);
    CHECK_EQ(clip(0), -56);
    CHECK_EQ(clip(2), 376);
}

TEST(widescreen_render, the_lobby_entrance_shows_plane_b_left_of_the_origin) {
    // Issue #5: the lobby's camera is not clamped, and at its outdoor
    // entrance it is at X 0..12. Left of X 0 there is no layout: plane A is
    // left out there, plane B (the outdoor picture) is shown, nothing black.
    // A level keeps its black columns there (its camera clamp keeps them
    // out of view anyway).
    auto m = level_machine();
    auto put = [&](uint32_t at, int v) { m->wram[at] = uint8_t(v >> 8); m->wram[at + 1] = uint8_t(v); };
    stand_in_for_the_engine_in(*m, 7, 0);
    put(patches::kPlaneAStruct, 5);
    put(patches::kPlaneAStruct + 0xA, 0);
    put(patches::kPlaneAStruct + 0x8, 7872);
    patches::begin_frame(*m);
    CHECK(m->wide_active);
    const patches::MarginCut lobby = patches::margin_cut(*m, 53);
    CHECK_EQ(lobby.left, 0);
    CHECK_EQ(lobby.backdrop, 48);
    CHECK_EQ(lobby.right, 0);
    stand_in_for_the_engine_in(*m, 0, 1);
    put(patches::kPlaneAStruct, 5);
    patches::begin_frame(*m);
    const patches::MarginCut level = patches::margin_cut(*m, 53);
    CHECK_EQ(level.left, 48);
    CHECK_EQ(level.backdrop, 0);
}

TEST(widescreen_render, the_lobby_entrance_origin_follows_the_line_scroll) {
    // Issue #179: the game moves the camera in RAM during the frame, while
    // the lines keep the scroll given at VBlank. Taken from RAM, the origin
    // was a pixel right of the picture's on the lines drawn after the move,
    // and one column of plane A's ring (stale tiles: a thin pole from the
    // sky to the floor) showed left of it while the camera moved right.
    auto m = level_machine();
    auto put = [&](uint32_t at, int v) { m->wram[at] = uint8_t(v >> 8); m->wram[at + 1] = uint8_t(v); };
    stand_in_for_the_engine_in(*m, 7, 0);
    put(patches::kPlaneAStruct + 0xA, 0);
    put(patches::kPlaneAStruct + 0x8, 7872);
    patches::begin_frame(*m);
    CHECK(m->wide_active);
    // Scroll by line: line 100 is drawn with the camera at 4, RAM says 5.
    m->vdp.reg[11] = 3;
    m->vdp.reg[13] = 0x3C;  // table at 0xF000
    const uint32_t hs = 0xF000 + 100 * 4;
    const int scroll = -4 & 0x3FF;
    m->vdp.vram[hs] = uint8_t(scroll >> 8);
    m->vdp.vram[hs + 1] = uint8_t(scroll);
    put(patches::kPlaneAStruct, 5);
    CHECK_EQ(patches::shown_camera_x(*m, 100), 4);
    CHECK_EQ(patches::margin_cut(*m, 53, 100).backdrop, 49);
    CHECK_EQ(patches::margin_cut(*m, 53).backdrop, 48);
    // Moving left, RAM a pixel behind: column 0 of the layout is shown.
    put(patches::kPlaneAStruct, 3);
    CHECK_EQ(patches::margin_cut(*m, 53, 100).backdrop, 49);
    // Far from the origin, the scroll's 10 bits are placed by the RAM camera.
    put(patches::kPlaneAStruct, 1029);
    CHECK_EQ(patches::shown_camera_x(*m, 100), 1028);
    CHECK_EQ(patches::margin_cut(*m, 53, 100).backdrop, 0);
}

#ifdef CHAOTIX_TEST_ROM
// Issue #5: the scene is widened throughout, before, during and after the
// encounter, and Eggman's walk off the margins is carried on (intro_exit.h).
TEST(widescreen_render, intro_eggman_scene_is_widened_with_local_rom) {
    auto m = std::make_unique<Machine>();
    std::string error;
    const bool loaded = m->load_rom(CHAOTIX_TEST_ROM, &error);
    CHECK(loaded);
    if (!loaded) return;
    m->reset();
    m->wide_enabled = true;
    m->wide_extra = 53;
    install_recompiled_code(*m, true);
    int kick = -1, checked = 0, flashes = 0;
    for (int f = 0; f < 3800; ++f) {
        uint16_t buttons = f >= 1400 ? PAD_RIGHT : 0;
        if (f >= 1440 && f < 3734 && (f - 1440) % 120 < 14) buttons |= PAD_C;
        if (f == 600) {
            m->stage_request = {};
            m->stage_request.place = 6;
            m->stage_request.level = 0;
            m->stage_request.player = 2;
            m->stage_request.combi = 7;
            m->stage_pending = true;
            kick = 0;
        }
        if (kick >= 0) {
            if (!m->stage_pending) kick = -1;
            else { if (kick % 24 < 6) buttons |= PAD_START; ++kick; }
        }
        m->input.pad[0] = buttons;
        m->run_frame();
        if (m->frame_count == 2200 || m->frame_count == 3800) {
            CHECK(m->wide_active);
            ++checked;
        }
        if (m->frame_count == 2400 || m->frame_count == 2900 || m->frame_count == 3500) {
            CHECK(m->wide_active);
            int left = 0, right = 0;
            for (int y = 0; y < kActiveLines; ++y)
                for (int x = 0; x < m->fb_width; ++x) {
                    const auto px = m->framebuffer[y * kScreenWidth + x];
                    if (x < 53) left += px != 0xFF000000u;
                    else if (x >= 373) right += px != 0xFF000000u;
                }
            // The level in both margins, not black bars.
            CHECK(left > 53 * kActiveLines / 2);
            CHECK(right > 53 * kActiveLines / 2);
            ++checked;
        }
        // Espio breaking out of his capsule: the screen flashes white for a
        // picture, twice. The flash covers the whole widened screen, not a
        // white 4:3 square in the level (issue #5).
        if (m->wide_active && m->fb_width == 426) {
            auto white = [&](int x, int y) {
                const auto px = m->framebuffer[y * kScreenWidth + x];
                return ((px >> 16) & 0xFF) > 230 && ((px >> 8) & 0xFF) > 230 && (px & 0xFF) > 230;
            };
            int centre = 0, margins = 0;
            for (int y = 0; y < kActiveLines; ++y)
                for (int x = 0; x < m->fb_width; ++x) (x < 53 || x >= 373 ? margins : centre) += white(x, y);
            if (centre > 320 * kActiveLines * 9 / 10) {
                CHECK_EQ(margins, 2 * 53 * kActiveLines);
                ++flashes;
            }
        }
    }
    CHECK_EQ(checked, 5);
    CHECK_EQ(flashes, 2);
    // His walk was carried on for some pictures (about 15 at 53 px), and
    // then left alone.
    CHECK(m->intro_exit.pictures_carried >= 8);
    CHECK(m->intro_exit.pictures_carried <= 40);
    CHECK(!m->intro_exit.walking_on);
}
#endif

TEST(widescreen_render, the_special_stage_result_reaches_the_68k) {
    // Issue #27: when a special stage is cleared, the SH-2 stores 1 at frame
    // buffer $1FE ($060074BA), and the 68K reads it there ($927A0E) to move on
    // to the next stage. Widened, everything outside the native columns went
    // to the host-side shadow, that store included: the 68K read 0 and the
    // first special stage came back every time. Bytes before the first picture
    // line are written as the hardware would; picture pixels are still moved.
    auto m = std::make_unique<Machine>();
    m->wide_active = m->wide_special = true;
    m->special_shift = 56;
    const int back = m->mars.fb_display ^ 1;
    m->sh2_write(0, 0x240001FE, 1, 2);
    CHECK_EQ(m->mars.fb[back][0x1FE], 0);
    CHECK_EQ(m->mars.fb[back][0x1FF], 1);
    CHECK_EQ(m->fb_margin[back][0x1FF], 0);
    // A polygon pixel at x' = 56 + 3 of line 0 is drawn at x = 3.
    m->sh2_write(0, 0x24000200 + 56 + 3, 0x7F, 1);
    CHECK_EQ(m->mars.fb[back][0x200 + 3], 0x7F);
    CHECK_EQ(m->mars.fb[back][0x200 + 56 + 3], 0);
}

TEST(widescreen_render, the_hud_keeps_to_the_left_edge_when_asked) {
    // Issue #28: the SH-2's HUD base X (MOV #32,R1 in the boot code) moves
    // left by the part of the margin that shows the level.
    auto m = level_machine();
    auto put = [&](uint32_t at, uint16_t w) { m->sdram[at] = uint8_t(w >> 8); m->sdram[at + 1] = uint8_t(w); };
    auto get = [&](uint32_t at) { return uint16_t(m->sdram[at] << 8 | m->sdram[at + 1]); };
    for (const auto& h : patches::kHudBaseX) { put(h.sdram, 0xE120); put(h.sdram + 2, h.next); }
    stand_in_for_the_engine_in(*m, 0, 1);
    // Camera well inside the level: the whole margin shows it.
    m->wram[patches::kPlaneAStruct] = 0x04;
    m->wram[patches::kPlaneAStruct + 1] = 0x00;
    patches::begin_frame(*m);
    CHECK_EQ(get(patches::kHudBaseX[0].sdram), uint16_t(0xE120));  // off by default
    m->wide_hud_edges = true;
    patches::begin_frame(*m);
    for (const auto& h : patches::kHudBaseX) CHECK_EQ(get(h.sdram), uint16_t(0xE100 | uint8_t(int8_t(32 - 53))));
    // At the level's start the left margin is blacked out: the HUD stays.
    m->wram[patches::kPlaneAStruct] = 0;
    m->wram[patches::kPlaneAStruct + 1] = 0;
    patches::begin_frame(*m);
    CHECK_EQ(get(patches::kHudBaseX[0].sdram), uint16_t(0xE120));
    // Code that is not the HUD's is left alone.
    put(patches::kHudBaseX[1].sdram + 2, 0x0009);
    m->wram[patches::kPlaneAStruct] = 0x04;
    patches::begin_frame(*m);
    CHECK_EQ(get(patches::kHudBaseX[1].sdram), uint16_t(0xE120));
}
