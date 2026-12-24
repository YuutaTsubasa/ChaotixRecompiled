// Runtime game patches (see patches.h).
#include "runtime/patches.h"
#include "runtime/attract_wide.h"
#include "runtime/boss_skip.h"
#include "runtime/card_exit.h"
#include "runtime/intro_exit.h"
#include "runtime/level_mods.h"
#include "runtime/chaos_forms.h"
#include "runtime/lobby.h"
#include "runtime/physics.h"
#include "runtime/sprite_record.h"
#include "runtime/system.h"
#include "runtime/tether.h"
#include "runtime/title_hold.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace chaotix::patches {

namespace {

inline void set_low_word(uint32_t& r, uint32_t v) { r = (r & 0xFFFF0000u) | (v & 0xFFFFu); }
inline void set_low_byte(uint32_t& r, uint32_t v) { r = (r & 0xFFFFFF00u) | (v & 0xFFu); }

inline uint16_t wram16(const Machine& m, uint32_t a) {
    return uint16_t(m.wram[a] << 8 | m.wram[a + 1]);
}

// WORLD ENTRANCE 3-6 by number: the ending's scenes, or the bonus stage's
// load (ending_scene tells them apart).
bool ending_level(const Machine& m) {
    const uint16_t level = wram16(m, kSceneLevel);
    return wram16(m, kSceneZone) == kWorldEntrance && level > kFinalBossLevel && level <= kLastEndingLevel;
}

// Issue #36: more copies of a backdrop object's two pieces in the margins
// (see kBackdropMaps). Runs at kPiecesDone, after the last piece is pushed.
void extend_backdrop(Machine& m, m68k::State* c) {
    if (!m.wide_active || m.wide_special) return;
    const uint32_t map = m68k::rd32(c, c->a[0] + 0x10) & 0xFFFFFF;
    if (std::find(std::begin(kBackdropMaps), std::end(kBackdropMaps), map) == std::end(kBackdropMaps)) return;
    if ((c->a[3] & 0xFFFFFF) != map + 8) return;  // both pieces were just pushed
    const uint16_t p0 = uint16_t(m68k::rd16(c, map)), w0 = uint16_t(m68k::rd16(c, map + 2));
    const uint16_t p1 = uint16_t(m68k::rd16(c, map + 4)), w1 = uint16_t(m68k::rd16(c, map + 6));
    const int h = int8_t(p1);
    if ((p0 >> 8) != (p1 >> 8) || int8_t(p0) != -h || h <= 0 || (w0 >> 8) != (w1 >> 8) || (w0 & 0xFF) != 0 ||
        (w1 & 0xFF) != 0x80)
        return;
    // The list holds the right piece at a5 and the left one 12 bytes above;
    // X is the command's word at +4.
    uint32_t a5 = c->a[5];
    const int right = int16_t(m68k::rd16(c, a5 + 4));
    const int left = int16_t(m68k::rd16(c, a5 + 12 + 4));
    const int period = 2 * h;
    if (right - left != period) return;
    uint16_t cmd[6];
    for (uint32_t i = 0; i < 6; ++i) cmd[i] = uint16_t(m68k::rd16(c, a5 + 2 * i));
    const int ce = (std::clamp(m.wide_extra, 0, kMaxWideExtra) + 7) & ~7;  // the clip rectangle's margin
    auto push = [&](int x) {
        if (((a5 - 12) & 0xFFFF) < kCommandListLimit) return false;
        a5 -= 12;
        cmd[2] = uint16_t(x);
        for (uint32_t i = 0; i < 6; ++i) m68k::wr16(c, a5 + 2 * i, cmd[i]);
        return true;
    };
    for (int x = left - period; x + h > -ce; x -= period)
        if (!push(x)) break;
    for (int x = right + period; x - h < kNativeWidth + ce; x += period)
        if (!push(x)) break;
    c->a[5] = a5;
}

} // namespace

bool request_sound(Machine& m, uint8_t id) {
    if (id < kFirstSoundEffect || id >= 0x80) return false;
    if (m.log_sounds) m.sound_log.push_back(id);
    for (uint32_t i = 0; i < 3; ++i)
        if (!m.zram[kZ80SoundQueue + i]) {
            m.zram[kZ80SoundQueue + i] = id;
            return true;
        }
    return false;
}

static_assert(is_m68k_hook(level_mods::kObjectList) && is_m68k_hook(level_mods::kLevelLoaded),
              "the level mod hooks are in kM68kHooks");

namespace {

void m68k_hook(m68k::State* c, uint32_t pc) {
    Machine* m = static_cast<Machine*>(c->hook_user);
    switch (pc) {
    case kFullRedrawA:
    case kFullRedrawB:
        // A full redraw re-establishes the ring, so a new shift is safe here.
        // The shift does not depend on how wide the margins are (the ring
        // always covers cam - 96 .. cam + 416), so it is latched from the
        // setting rather than from the current margin: the margins follow the
        // window, and a window resized during a level would otherwise leave
        // that level in 4:3 until the next load.
        // WORLD ENTRANCE 7 (a black screen) is left native (wide_zone). The
        // ending's scenes are told apart from the bonus stage's load by their
        // empty planes (ending_scene), which are only drawn after this.
        m->plane_shift = plane_shift_for(m->wide_enabled && (wide_zone(*m) || ending_level(*m)) ? kMaxWideExtra : 0);
        // Also how a scene change is told apart from a level that has merely
        // stopped (see wide_scene_active): a new scene redraws the planes.
        m->full_redraw_frame = m->frame_count;
        return;
    case kPlaneUpdateA:
    case kPlaneUpdateB:
        m->level_seen_frame = m->frame_count;
        m->level_scene = scene_key(*m);
        return;
    case kSoundRequest: {
        // Who asked for what, for the rumble detector (read-only: d0 and the
        // return address under the routine's saved register).
        if (m->log_sound_calls && m->sound_calls.size() < Machine::kMaxSoundCalls)
            m->sound_calls.push_back({uint8_t(c->d[0]), m68k::rd32(c, c->a[7] + 4) & 0xFFFFFF,
                                     uint16_t(c->a[0]), uint16_t(c->a[6])});
        // Issue #146: an invincibility monitor taken in a Chaos Form asks
        // for no music (runtime/chaos_forms.h). The id becomes kQuietSound,
        // which the routine puts in a free slot as a sound effect and
        // kSoundDone takes out again before the Z80 sees it.
        if (chaos_forms::quiet_request(*m, uint8_t(c->d[0]), m68k::rd32(c, c->a[7] + 4))) {
            set_low_byte(c->d[0], chaos_forms::kQuietSound);
            return;
        }
        // Music the host replaces with a file of its own: the driver is told
        // to stop its music instead, so its sound effects still play. The
        // request itself goes to the host either way (audio/music_mods.h).
        const uint8_t id = uint8_t(c->d[0]);
        if (m->log_sounds) m->sound_log.push_back(id);
        if (id != 0 && (id < kFirstSoundEffect || id == kSoundLowerMusic || id == kSoundStopMusic)) {
            // Only the newest matter; a machine nobody drains stays small.
            if (m->music_events.size() >= 64) m->music_events.erase(m->music_events.begin());
            m->music_events.push_back(id);
            if (id < kFirstSoundEffect && m->music_replaced[id]) set_low_byte(c->d[0], kSoundStopMusic);
        }
        return;
    }
    case kSoundDone:
        // The bus is still held: the quiet request's slot is freed again.
        if (uint8_t(c->d[0]) == chaos_forms::kQuietSound && chaos_forms::quiet_request(*m, uint8_t(c->d[0]), m68k::rd32(c, c->a[7])))
            for (uint32_t i = 0; i < 3; ++i)
                if (m->zram[kZ80SoundQueue + i] == chaos_forms::kQuietSound) m->zram[kZ80SoundQueue + i] = 0;
        return;
    case kShoesTempo:
        // A speed shoes monitor in a Chaos Form: the music's speed is kept
        // in d0, which this routine does not use and its caller ($890170)
        // restores, and put back once the monitor has set it.
        if (chaos_forms::quiet_monitors(*m)) set_low_byte(c->d[0], m->zram[kZ80MusicTempo]);
        return;
    case kShoesTempoDone:
        if (chaos_forms::quiet_monitors(*m)) m->zram[kZ80MusicTempo] = uint8_t(c->d[0]);
        return;
    case kPiecesDone:
        extend_backdrop(*m, c);
        return;
    case kModeDispatch:
        // Issue #43: a partner called back in SOLO goes away again next scene.
        tether::on_scene_change(*m);
        // The game is between scenes: a stage the host asked for can start.
        if (m->stage_pending) {
            m->stage_pending = false;
            stage_select::apply(*m, m->stage_request);
            return;
        }
        // The music player's machine (frontend/jukebox.h) goes to a scene of
        // the game's own: the mode the dispatcher is about to read, and the
        // sub-mode its handler starts from. Not before the boot scene (mode
        // 0) is over: it is what starts the sound driver and the interrupts.
        if (m->mode_request >= 0 && wram16(*m, kGameMode) != 0) {
            m->wram[kGameMode] = uint8_t(m->mode_request >> 8);
            m->wram[kGameMode + 1] = uint8_t(m->mode_request);
            m->wram[kGameMode + 2] = uint8_t(m->submode_request >> 8);
            m->wram[kGameMode + 3] = uint8_t(m->submode_request);
            m->mode_request = -1;
            return;
        }
        // Issue #44: the partner and time of day the player chose, put in
        // place before the lobby or an attraction loads (runtime/lobby.h).
        lobby::apply(*m);
        return;
    // Issue #43: the ring tether options (runtime/tether.h).
    case tether::kCharsUpdate: tether::on_chars_update(*m); return;
    case tether::kForce: tether::on_force(*m, c); return;
    case tether::kPartnerSide: tether::on_partner_side(*m, c); return;
    case tether::kClampBefore: tether::on_clamp_before(*m, c); return;
    case tether::kClampAfter: tether::on_clamp_after(*m, c); return;
    case tether::kBothObjects[0].pc: case tether::kBothObjects[1].pc: case tether::kBothObjects[2].pc:
    case tether::kBothObjects[3].pc: case tether::kBothObjects[4].pc: case tether::kBothObjects[5].pc:
        tether::on_both_object(*m, c, pc);
        return;
    case tether::kArenaBothObjects[0].pc: case tether::kArenaBothObjects[1].pc:
    case tether::kArenaBothObjects[2].pc: case tether::kArenaBothObjects[3].pc: case tether::kLendSites[0]:
        tether::on_arena_site(*m, c, pc);
        return;
    // Issue #223: GAMEPLAY > PHYSICS (runtime/physics.h).
    case physics::kGroundAccel: case physics::kGroundStore: case physics::kRollFriction:
    case physics::kRollFrictionCmp: case physics::kRollStore: case physics::kHoldAccel: case physics::kHoldStore:
    case physics::kJumpAirAdd: case physics::kJumpRelease: case physics::kAirAdd: case physics::kHoldAirAdd:
    case physics::kSpinDecay: case physics::kSpinPress: case physics::kSpinStep: case physics::kSpinRelease:
    case physics::kLandTrig: case physics::kLandStore: case physics::kSlopeSin: case physics::kSlopeAdd:
        physics::on_hook(*m, c, pc);
        return;
    // VS RACE's bosses off (runtime/boss_skip.h).
    case boss_skip::kMakeSites[0]: case boss_skip::kMakeSites[1]: case boss_skip::kMakeSites[2]:
    case boss_skip::kMakeSites[3]: case boss_skip::kMakeSites[4]:
        boss_skip::on_make(*m, c);
        return;
    case boss_skip::kMadeSites[0]: case boss_skip::kMadeSites[1]: case boss_skip::kMadeSites[2]:
    case boss_skip::kMadeSites[3]: case boss_skip::kMadeSites[4]:
        boss_skip::on_made(*m, c);
        return;
    case boss_skip::kZoneRead: boss_skip::on_zone_read(*m, c); return;
    // Issue #229: level mods and the level dump (runtime/level_mods.h).
    case level_mods::kObjectList: level_mods::on_object_list(*m, c); return;
    case level_mods::kLevelLoaded: level_mods::on_level_loaded(*m, c); return;
    case kCharacterHit:
        // The player's own character, not the partner (FFE034 is its object).
        if (!(c->d[0] & 8) && (c->a[0] & 0xFFFF) == uint32_t(m->wram[0xE034] << 8 | m->wram[0xE035]))
            ++m->hits_without_rings;
        return;
    case kObjectScreenXY: {
        if (!m->hud_shift) return;
        const uint32_t map = m68k::rd32(c, c->a[0] + 0x10);
        for (uint32_t h : kHudIntroMaps)
            if (map == h) set_low_word(c->d[2], c->d[2] - uint32_t(m->hud_shift));
        return;
    }
    case kRingCullLo:
    case kRingCullHi:
    case kRingCullDone:
    case kRingCullExit: {
        // The final boss's arena is a level too (rings scatter when the
        // player is hit).
        const bool level = m->wide_active && (!m->wide_special || PolyScene(m->poly_scene) == PolyScene::Boss);
        const int e = level ? std::clamp(m->wide_extra, 0, kMaxWideExtra) : 0;
        int want = 0;
        if (pc == kRingCullLo) want = e;
        else if (pc == kRingCullHi) want = -e;
        set_low_word(c->d[2], c->d[2] + uint32_t(want - m->cull_shift));
        m->cull_shift = want;
        return;
    }
    default: break;
    }
    if (pc == kCamClampMax || pc == kCamClampMin) {
        const int e = std::clamp(m->wide_extra, 0, kMaxWideExtra);
        // WORLD ENTRANCE's events follow the camera: it is left alone there
        // (see wide_zone), and the margins show what lies beside the view.
        if (!e || !wide_zone(*m) || wram16(*m, kSceneZone) == kWorldEntrance) return;
        const int right = int16_t(m68k::rd16(c, c->a[1] + 8));
        const int left = int16_t(m68k::rd16(c, c->a[1] + 0xA));
        int lo = left + e, hi = right - e;
        if (lo > hi) lo = hi = (left + right) / 2;  // room narrower than the view: centre it
        set_low_word(c->d[1], uint32_t(pc == kCamClampMax ? hi : lo));
        return;
    }
    if (pc == kCamStart) {
        // The camera put at the level's start (patches.h): inside the bounds
        // the clamp above pulls in, as it will hold it, so it does not jump
        // by E when the level engine first clamps it.
        const int e = std::clamp(m->wide_extra, 0, kMaxWideExtra);
        if (!e || !wide_zone(*m) || wram16(*m, kSceneZone) == kWorldEntrance) return;
        const int right = int16_t(m68k::rd16(c, c->a[1] + 8));
        const int left = int16_t(m68k::rd16(c, c->a[1] + 0xA));
        if (left > right) return;
        int lo = left + e, hi = right - e;
        if (lo > hi) lo = hi = (left + right) / 2;
        const int x = int16_t(c->d[0]);
        set_low_word(c->d[0], uint32_t(std::clamp(x, lo, hi)));
        return;
    }
    if (pc == kCamClampBottom) {
        // The extra rows are below the screen, so only the bottom bound moves.
        const int e = std::clamp(m->wide_extra_bottom, 0, kMaxWideExtraBottom);
        // The ending's camera is left alone, as the lobby's X.
        if (!e || !wide_zone(*m) || ending_level(*m)) return;
        const int bottom = int16_t(m68k::rd16(c, c->a[1] + 0xC));
        const int top = int16_t(m68k::rd16(c, c->a[1] + 0xE));
        set_low_word(c->d[1], uint32_t(std::max(bottom - e, top)));
        return;
    }
    // The lobby's plane B is a set of 512 px pictures scrolled within the
    // ring, which must keep its native wrap-around (see wide_zone).
    const int w = (c->a[1] & 0xFFFF) != kPlaneAStruct && in_lobby(*m) ? 0 : m->plane_shift;
    if (!w || m->vdp.reg[16] != kLevelPlaneSize) return;
    switch (pc) {
    case kFillSplitX: {
        // Same transform as the plane.x the current fill was given.
        int x = int(int16_t(c->d[2])) - w;
        set_low_word(c->d[2], uint32_t(m->plane_fill_clamped ? std::max(x, 0) : x));
        return;
    }
    case kRowsA_X: case kRowUpA_X: case kRowDownA_X: case kColLeftA_X: case kColRightA_X: {
        // Unmasked world X: keep it inside the level (the native ring never
        // starts left of 0 either).
        m->plane_fill_clamped = true;
        int x = int(int16_t(c->d[0])) - w;
        set_low_word(c->d[0], uint32_t(std::max(x, 0)));
        return;
    }
    case kRowsB_X: case kRowUpB_X: case kRowDownB_X: case kColLeftB_X: case kColRightB_X:
        // X is masked to the plane's repeat width by the fill routine.
        m->plane_fill_clamped = false;
        set_low_word(c->d[0], c->d[0] - uint32_t(w));
        return;
    default: return;
    }
}

// The level rectangle as it is now (top is never changed by the patches).
struct ClipRect { int16_t left, right; uint32_t bottom; };
ClipRect read_clip(const Machine& m) {
    const uint8_t* p = m.sdram + kClipRectSdram;
    return {int16_t((p[0] << 8) | p[1]), int16_t((p[2] << 8) | p[3]),
            uint32_t(p[8]) << 24 | uint32_t(p[9]) << 16 | uint32_t(p[10]) << 8 | p[11]};
}
// The widest the level clip gets on a side: kMaxWideExtra in steps of 8.
constexpr int kMaxWideClip = (kMaxWideExtra + 7) & ~7;

void write_clip(Machine& m, int16_t left, int16_t right, uint32_t bottom) {
    uint8_t* p = m.sdram + kClipRectSdram;
    p[0] = uint8_t(uint16_t(left) >> 8);
    p[1] = uint8_t(left);
    p[2] = uint8_t(uint16_t(right) >> 8);
    p[3] = uint8_t(right);
    p[8] = uint8_t(bottom >> 24);
    p[9] = uint8_t(bottom >> 16);
    p[10] = uint8_t(bottom >> 8);
    p[11] = uint8_t(bottom);
}

int16_t special_rect(const Machine& m, int i) {
    const uint8_t* p = m.sdram + kSpecialRectSdram + 2 * i;
    return int16_t((p[0] << 8) | p[1]);
}

void write_special_rect(Machine& m, int16_t left, int16_t right) {
    uint8_t* p = m.sdram + kSpecialRectSdram;
    p[0] = uint8_t(uint16_t(left) >> 8);
    p[1] = uint8_t(left);
    p[2] = uint8_t(uint16_t(right) >> 8);
    p[3] = uint8_t(right);
}

// The rectangle the widened scene had before (the stage's, or the screen's).
const int16_t* native_rect(PolyScene k) { return k == PolyScene::Stage ? kSpecialRect : kFullRect; }

// The blitters' clip the widened scene had before: the stage keeps its
// sprites to its own picture (kSpecialSpriteClip), the bonus stage to the
// screen.
ClipRect native_clip(PolyScene k) {
    if (k == PolyScene::Stage) return {kSpecialSpriteClip[0], kSpecialSpriteClip[1], 0};
    return {0, 320, 0};
}

// Our widened rectangle for a scene of this kind is still in place: the game
// has not set another.
bool special_rect_is_ours(const Machine& m, PolyScene k) {
    const int16_t* r = native_rect(k);
    return m.special_rect_overridden && PolyScene(m.poly_scene) == k && special_rect(m, 0) == 0 &&
           special_rect(m, 1) >= 319 && special_rect(m, 2) == r[2] && special_rect(m, 3) == r[3];
}

bool rect_is(const Machine& m, const int16_t* r) {
    for (int i = 0; i < 4; ++i)
        if (special_rect(m, i) != r[i]) return false;
    return true;
}

uint16_t sdram16(const Machine& m, uint32_t off) { return uint16_t((m.sdram[off] << 8) | m.sdram[off + 1]); }

// ADD #imm,Rn with any immediate.
bool is_add_to(uint16_t w, uint8_t reg) { return (w & 0xFF00) == (0x7000 | uint16_t(reg) << 8); }

// The stage's code is loaded, possibly with our centre in it.
bool special_projection_loaded(const Machine& m) {
    for (int i = 0; i < 8; ++i) {
        const uint16_t w = sdram16(m, kSpecialProjectSdram + 2 * uint32_t(i));
        const bool centre = i == 1 || i == 2;
        if (centre ? !is_add_to(w, 4) : w != kSpecialProjectCode[i]) return false;
    }
    return true;
}

// Puts the screen centre at 160 + shift in every projection.
void set_special_projection(Machine& m, int shift) {
    if (!special_projection_loaded(m)) return;
    for (const CentreAdd& c : kSpecialCentreAdds) {
        const uint16_t add = uint16_t(0x7000 | uint16_t(c.reg) << 8 | (80 + shift / 2));
        for (uint32_t i = 0; i < 2; ++i) {
            const uint32_t off = c.sdram + 2 * i;
            const uint16_t w = sdram16(m, off);
            if (w == add || !is_add_to(w, c.reg)) continue;
            m.sdram[off] = uint8_t(add >> 8);
            m.sdram[off + 1] = uint8_t(add);
        }
    }
}

} // namespace

// Puts the bonus stage's polygon centre at X 160 + shift (kBonusCentreSdram).
static void set_bonus_centre(Machine& m, int shift) {
    const uint16_t mov = uint16_t(0xEA00 | uint8_t(kBonusCentre + shift));
    const uint16_t w = sdram16(m, kBonusCentreSdram);
    if ((w & 0xFF00) != 0xEA00 || sdram16(m, kBonusCentreSdram + 2) != kBonusCentreNext || w == mov) return;
    m.sdram[kBonusCentreSdram] = uint8_t(mov >> 8);
    m.sdram[kBonusCentreSdram + 1] = uint8_t(mov);
}

// Puts the HUD's base X at kHudX - shift (see kHudBaseX).
void set_hud_shift(Machine& m, int shift) {
    m.hud_shift = shift;
    const uint16_t mov = uint16_t(0xE100 | uint8_t(int8_t(kHudX - shift)));
    for (const HudBase& h : kHudBaseX) {
        const uint16_t w = sdram16(m, h.sdram);
        if ((w & 0xFF00) != 0xE100 || sdram16(m, h.sdram + 2) != h.next || w == mov) continue;
        m.sdram[h.sdram] = uint8_t(mov >> 8);
        m.sdram[h.sdram + 1] = uint8_t(mov);
    }
}

bool special_stage_active(const Machine& m) {
    if (!special_projection_loaded(m)) return false;
    return special_rect_is_ours(m, PolyScene::Stage) || rect_is(m, kSpecialRect);
}

namespace {

// The results screen's vertex X, widened by a margin of ce (see PolyScene).
int16_t results_x(int16_t x, int ce) {
    if (x <= 0) return x;
    if (x >= 319) return int16_t(x + 2 * ce);
    return int16_t(x + ce);
}

// Whether SDRAM holds the results screen's polygon list as the ROM's image
// has it, its vertices widened by ce (0: unchanged). With write (the
// machine's SDRAM), puts the vertices there instead.
bool results_table(const Machine& m, int ce, uint8_t* write = nullptr) {
    const uint8_t* rom = m.rom.data.data() + kSdramImageRom;
    const uint8_t* ram = m.sdram;
    auto rd16 = [](const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); };
    uint32_t o = kResultsTableSdram;
    while (o + 4 <= kResultsTableEnd) {
        const uint32_t head = uint32_t(rd16(rom + o)) << 16 | rd16(rom + o + 2);
        if (!write && std::memcmp(ram + o, rom + o, 4) != 0) return false;
        o += 4;
        if (!head) return true;
        for (uint32_t n = head & 0xFF; n; --n, o += 4) {
            if (o + 4 > kResultsTableEnd) return false;
            const uint16_t x = uint16_t(results_x(int16_t(rd16(rom + o)), ce));
            if (write) {
                write[o] = uint8_t(x >> 8);
                write[o + 1] = uint8_t(x);
            } else if (rd16(ram + o) != x || std::memcmp(ram + o + 2, rom + o + 2, 2) != 0) {
                return false;
            }
        }
    }
    return false;
}

bool results_code_loaded(const Machine& m) {
    return std::memcmp(m.sdram + kResultsCodeSdram, m.rom.data.data() + kSdramImageRom + kResultsCodeSdram,
                       kResultsTableSdram - kResultsCodeSdram) == 0;
}

// Plane A's colour (palette line and index) at plane pixel (x, y).
// The plane is 64 cells wide (bonus_tunnel), 32 or 64 rows tall.
uint8_t plane_a_pixel(const Vdp& v, int x, int y) {
    const uint32_t base = uint32_t(v.reg[2] & 0x38) << 10;
    const uint32_t rows = v.reg[16] == kTallPlaneSize ? 63 : 31;
    const uint32_t cell = (uint32_t(y >> 3) & rows) * 64 + uint32_t((x >> 3) & 63);
    const uint16_t e = uint16_t(v.vram[(base + 2 * cell) & 0xFFFF] << 8 | v.vram[(base + 2 * cell + 1) & 0xFFFF]);
    int tx = x & 7, ty = y & 7;
    if (e & 0x0800) tx = 7 - tx;
    if (e & 0x1000) ty = 7 - ty;
    const uint8_t b = v.vram[(((e & 0x7FFu) << 5) + uint32_t(ty) * 4 + uint32_t(tx >> 1)) & 0xFFFF];
    const uint8_t c = (tx & 1) ? (b & 15) : (b >> 4);
    return c ? uint8_t(((e >> 9) & 0x30) | c) : 0;
}

// Whether plane A is drawn unscrolled on every line and in every column of
// the active screen, whatever the scroll modes (register 11).
bool plane_a_unscrolled(const Vdp& v) {
    const uint32_t hs = uint32_t(v.reg[13] & 0x3F) << 10;
    const int lines = (v.reg[11] & 3) >= 2 ? kActiveLines : 1;
    for (int y = 0; y < lines; ++y) {
        const uint32_t a = hs + uint32_t((v.reg[11] & 3) == 2 ? (y & ~7) : y) * 4;
        if (((v.vram[a & 0xFFFF] << 8) | v.vram[(a + 1) & 0xFFFF]) & 0x3FF) return false;
    }
    const int columns = (v.reg[11] & 4) ? 20 : 1;
    for (int c = 0; c < columns; ++c)
        if (v.vsram[2 * c] & 0x3FF) return false;
    return true;
}

// Distance of screen pixel (x, y) from the screen's centre, in quarter pixels
// (as Vdp::render_line measures it).
int radius4(int x, int y) {
    const double dx = double(2 * x + 1 - kNativeWidth), dy = double(2 * y + 1 - kActiveLines);
    return int(2.0 * std::sqrt(dx * dx + dy * dy));
}

} // namespace

bool results_screen_active(const Machine& m) {
    // It follows the stage, and only the stage: the stage's intro has the
    // same code and rectangle loaded for a few frames.
    const PolyScene k = PolyScene(m.poly_scene);
    if (k != PolyScene::Stage && k != PolyScene::Results) return false;
    if (!special_projection_loaded(m) || !results_code_loaded(m)) return false;
    if (!special_rect_is_ours(m, PolyScene::Results) && !rect_is(m, kFullRect)) return false;
    return results_table(m, m.results_table_patched ? m.special_shift : 0);
}

static_assert(sizeof(Machine::radial_lut) >= size_t(kRadialLen), "Machine::radial_lut holds kRadialLen entries");

bool bonus_tunnel(const Machine& m, uint8_t* lut) {
    const Vdp& v = m.vdp;
    // A plane 64 cells wide, the size the scene before left: the stage sets
    // up its own name tables but never writes register 16. From a level it
    // is the level's 64x32; from the title screen, where LEVEL SELECT and
    // the game's own stage select start it, the title's 64x64 (issue #194).
    // The picture's 28 rows are the same in both.
    if (v.reg[16] != kLevelPlaneSize && v.reg[16] != kTallPlaneSize) return false;
    // A quarter of a picture, mirrored into the other three: a cheap first
    // look at the corners' cells before the whole picture is measured.
    const uint32_t base = uint32_t(v.reg[2] & 0x38) << 10;
    auto cell = [&](int x, int y) {
        const uint32_t a = (base + 2 * uint32_t(y * 64 + x)) & 0xFFFF;
        return uint16_t(v.vram[a] << 8 | v.vram[a + 1]);
    };
    const uint16_t corner = cell(0, 0);
    if (!(corner & 0x7FF) || cell(39, 0) != (corner ^ 0x0800) || cell(0, 27) != (corner ^ 0x1000) ||
        cell(39, 27) != (corner ^ 0x1800))
        return false;
    // Not scrolled at all. In play the stage is called from inside a level
    // and keeps the level's scroll modes, line scroll in most zones (issue
    // #52), so every line's and every column's scroll is looked at, as
    // Vdp::render_line reads them.
    if (!plane_a_unscrolled(v)) return false;
    // Each radius's colour, by vote over the top left quarter of the picture
    // (it is drawn mirrored). Whole rings stop short of the corners (r 195).
    constexpr int kInPicture = 4 * 190;
    static_assert(kInPicture < kRadialLen, "");
    thread_local uint16_t votes[kInPicture][64];
    std::memset(votes, 0, sizeof votes);
    for (int y = 0; y < kActiveLines / 2; ++y)
        for (int x = 0; x < kNativeWidth / 2; ++x) {
            const int r4 = radius4(x, y);
            if (r4 < kInPicture) ++votes[r4][plane_a_pixel(v, x, y)];
        }
    for (int r4 = 0; r4 < kInPicture; ++r4) {
        int best = 0;
        for (int c = 1; c < 64; ++c)
            if (votes[r4][c] > votes[r4][best]) best = c;
        lut[r4] = uint8_t(best);
    }
    // From r = 80 out: runs of colours 1, 2 .. K of palette line 0, every
    // run in a ring as wide.
    constexpr int kFrom = 4 * 80;
    int pos = kFrom;
    while (pos < kInPicture && lut[pos] != 1) ++pos;
    int k = 0, last_c = 0, last_w4 = 0, last_end = -1;
    for (int run = pos; run < kInPicture;) {
        int end = run;
        while (end < kInPicture && lut[end] == lut[run]) ++end;
        if (end >= kInPicture) break;  // cut short where the picture ends
        const int c = lut[run];
        if (c == 1 && last_c) {
            if (k && k != last_c) return false;
            k = last_c;
        } else if (c < 1 || c > 15 || (last_c && c != last_c + 1)) {
            return false;
        }
        last_c = c;
        last_w4 = end - run;
        last_end = end;
        run = end;
    }
    if (last_end < 0 || k < 4 || last_w4 < 4) return false;
    // The rings must make the whole picture, not just the diagonal.
    int checked = 0, matching = 0;
    for (int y = 1; y < kActiveLines; y += 3)
        for (int x = 1; x < kNativeWidth; x += 3) {
            const int r4 = radius4(x, y);
            if (r4 < kFrom || r4 + 1 >= last_end) continue;
            const int c = plane_a_pixel(v, x, y);
            ++checked;
            if (c == lut[r4] || c == lut[r4 - 1] || c == lut[r4 + 1]) ++matching;
        }
    if (checked < 2000 || matching * 100 < checked * 97) return false;
    // Further out they go on as drawn: one index per w px, w one more for
    // every ring.
    int ring = (last_w4 + 2) / 4, c = last_c;
    for (pos = last_end; pos < kRadialLen;) {
        c = c % k + 1;
        if (c == 1) ++ring;
        for (int i = 0; i < 4 * ring && pos < kRadialLen; ++i) lut[pos++] = uint8_t(c);
    }
    return true;
}

bool fill_clears_margins(const Machine& m, uint32_t line_off, uint32_t words, uint16_t data) {
    if (words < kMarginClearWords) return false;
    if (words > kMarginClearWords || !m.level_poly_valid || data != m.level_poly_word) return true;
    const int y = int((line_off - kFbLineBase) / kFbLineStride);
    return y < m.level_poly_y0 || y > m.level_poly_y1;
}

bool is_screen_flash(int n, const int* vx, const int* vy) {
    if (n != 4) return false;
    int xmin = INT32_MAX, xmax = INT32_MIN, ymin = INT32_MAX, ymax = INT32_MIN;
    for (int i = 0; i < n; ++i) {
        xmin = std::min(xmin, vx[i]), xmax = std::max(xmax, vx[i]);
        ymin = std::min(ymin, vy[i]), ymax = std::max(ymax, vy[i]);
    }
    if (xmin > 0 || xmax < kFullRect[1] || ymin > 0 || ymax < kFullRect[3]) return false;
    // Each vertex a corner of that box, and all four of them.
    unsigned corners = 0;
    for (int i = 0; i < n; ++i) {
        if ((vx[i] != xmin && vx[i] != xmax) || (vy[i] != ymin && vy[i] != ymax)) return false;
        corners |= 1u << ((vx[i] == xmax ? 1 : 0) | (vy[i] == ymax ? 2 : 0));
    }
    return corners == 0xF;
}

void level_polygon_margins(Machine& m, const sh2::State& c) {
    // Whatever this draws is not the title card's last sprite (card_exit.h),
    // even when it returns before card_exit::polygon looks at it.
    m.card_exit.current = 0;
    const int e = m.level_poly_margin;
    if (!(m.level_poly_on || m.attract_wide) || m.wide_special || c.id != 0 || sdram16(m, kSh2Polygon & 0x3FFFF) != kSh2PolygonCode) return;
    m.level_poly_valid = false;
    // The game's own rectangle. The margins carry on what it clips at the
    // screen's sides, so those must be the screen's; its top and bottom are
    // the game's (TECHNO TOWER 5's boss, issue #5: its sparks stop at the
    // floor, row 207), and only a bottom at or past the screen's last line
    // reaches the rows below.
    const int rect_top = special_rect(m, 2), rect_bottom = special_rect(m, 3);
    if (special_rect(m, 0) != kFullRect[0] || special_rect(m, 1) != kFullRect[1] || rect_top < 0 || rect_bottom < rect_top)
        return;
    // The polygon, in SDRAM (cached or cache-through).
    const uint32_t a = c.r[1];
    if (((a >> 24) & 0xDF) != 0x06) return;
    auto byte = [&](uint32_t k) { return m.sdram[(a + k) & 0x3FFFF]; };
    auto word = [&](uint32_t k) { return int(int16_t(byte(k) << 8 | byte(k + 1))); };
    const int n = byte(0);
    constexpr int kMaxVertices = 16;
    if (n < 3 || n > kMaxVertices) return;
    int vx[kMaxVertices], vy[kMaxVertices], xmin = INT32_MAX, xmax = INT32_MIN, ymin = INT32_MAX, ymax = INT32_MIN;
    for (int i = 0; i < n; ++i) {
        vx[i] = word(1 + 4 * uint32_t(i));
        vy[i] = word(3 + 4 * uint32_t(i));
        xmin = std::min(xmin, vx[i]), xmax = std::max(xmax, vx[i]);
        ymin = std::min(ymin, vy[i]), ymax = std::max(ymax, vy[i]);
    }
    // The title card's box and plaque edges are such polygons (card_exit.h).
    const int piece = card_exit::polygon(m, n, vx, vy, uint16_t(c.r[13]));
    // Its spans, for fill_clears_margins.
    m.level_poly_valid = true;
    m.level_poly_word = uint16_t(c.r[13]);
    m.level_poly_y0 = ymin;
    m.level_poly_y1 = ymax;
    // The attract (attract_wide.h) has no rows below the screen.
    const int eb = m.attract_wide ? 0 : std::clamp(m.wide_extra_bottom, 0, kMaxWideExtraBottom);
    const int top = rect_top, bottom = rect_bottom >= kFullRect[3] ? kFullRect[3] + eb : rect_bottom;
    // Wholly inside the native columns and rows: nothing for the margins.
    if (xmin >= 0 && xmax < kNativeWidth && ymax <= kFullRect[3] && !is_screen_flash(n, vx, vy)) return;
    if (xmax < -e || xmin >= kNativeWidth + e || ymax < top || ymin > bottom) return;
    uint8_t* shadow = m.fb_margin[m.mars.fb_display ^ 1];
    const uint8_t fill[2] = {uint8_t(c.r[13] >> 8), uint8_t(c.r[13])};
    // A rectangle with the screen's corners is a flash over the whole screen
    // (is_screen_flash): it covers the whole widened screen, both margins and
    // the rows below, edge to edge.
    const bool flash = is_screen_flash(n, vx, vy);
    if (flash) intro_exit::screen_flash(m);
    // Each row's span, as the rasterizer steps its edges: x in 8.8 from the
    // upper vertex, rounded, over the rows the edge covers.
    for (int y = std::max(ymin, top); y <= (flash ? bottom : std::min(ymax, bottom)); ++y) {
        int left = flash ? -e : INT32_MAX, right = flash ? kNativeWidth - 1 + e : INT32_MIN;
        for (int i = 0; i < n && !flash; ++i) {
            int x0 = vx[i], y0 = vy[i], x1 = vx[(i + 1) % n], y1 = vy[(i + 1) % n];
            if (y0 > y1) std::swap(x0, x1), std::swap(y0, y1);
            if (y < y0 || y > y1 || y0 == y1) continue;
            const int x = int(((int64_t(x0) << 8) + 127 + int64_t(x1 - x0) * (y - y0) * 256 / (y1 - y0)) >> 8);
            left = std::min(left, x), right = std::max(right, x);
        }
        if (left > right) continue;
        const bool below = y > kFullRect[3];
        const uint32_t line = kFbLineBase + uint32_t(y) * kFbLineStride;
        for (int x = std::max(left, -e); x <= std::min(right, kNativeWidth - 1 + e); ++x) {
            if (!below && x >= 0 && x < kNativeWidth) continue;  // the game's own pixels
            const uint32_t o = (line + uint32_t(x)) & 0x1FFFF;
            const uint8_t b = fill[o & 1];
            shadow[o] = b;
            if (m.card_exit.running) card_exit::wrote(m, o, piece);
            if (m.sprites && m.sprites->tracks_writes()) m.sprites->margin_write(m, o, b);
        }
    }
}

namespace {

// A widened level's clip: the bounds begin_frame gives the screen's own.
struct WideClip { int16_t left, right; uint32_t bottom; };
WideClip wide_clip(const Machine& m) {
    const int e = std::clamp(m.wide_extra, 0, kMaxWideExtra);
    const int eb = std::clamp(m.wide_extra_bottom, 0, kMaxWideExtraBottom);
    // The blitters write 16-bit words at clip-aligned addresses: an odd
    // bound makes the SH-2 raise an address error (it crashed at E = 53).
    // Draw a multiple of 8 columns; the shadow holds up to kMaxWideExtra.
    const int ce = (e + 7) & ~7;
    // A WORLD ENTRANCE room shows none of the game's own drawing in its
    // margins (kRoomFloorY): drawing its sprites
    // there anyway only costs the SH-2 time, and the Combi Catcher's TIME
    // UP, scaled up past the screen, then flipped a frame or more late.
    const int cl = in_lobby(m) ? (e - m.lobby_cut_left + 7) & ~7 : ce;
    const int cr = in_lobby(m) ? (e - m.lobby_cut_right + 7) & ~7 : ce;
    return {int16_t(-cl), int16_t(kNativeWidth + cr), uint32_t(kActiveLines - 1 + eb) << 8};
}

// The 68K's rectangle command about to store the blitters' clip (patches.h,
// kSh2ClipRect): r1 left, r2 right, r3 top, r4 bottom, as the handler made
// them (sides even, in [0, 320]; bottom at most 224 << 8). In a widened
// level the screen's own bounds are widened as begin_frame widens them; a
// bound the game narrowed (a letterbox) stays.
void clip_rect_command(Machine& m, sh2::State& c) {
    if (!m.clip_overridden || m.wide_special || c.id != 0) return;
    for (uint32_t i = 0; i < 6; ++i)
        if (sdram16(m, kClipRectCodeSdram + 2 * i) != kClipRectCode[i]) return;
    if (((uint32_t(sdram16(m, kClipRectLiteralSdram)) << 16) | sdram16(m, kClipRectLiteralSdram + 2)) !=
        0x06000000u + kClipRectSdram + 8)
        return;
    const WideClip w = wide_clip(m);
    if (c.r[1] == 0 && c.r[2] == uint32_t(kNativeWidth)) {
        c.r[1] = uint32_t(int32_t(w.left));
        c.r[2] = uint32_t(int32_t(w.right));
    }
    // The screen's bottom: its last line, 223, or the handler's own limit,
    // 224. Widened only with rows below the screen to draw on.
    if ((c.r[4] == uint32_t(kActiveLines - 1) << 8 || c.r[4] == uint32_t(kActiveLines) << 8) && w.bottom > c.r[4])
        c.r[4] = w.bottom;
}

} // namespace

void sh2_hook(Machine& m, sh2::State& c, uint32_t pc) {
    if (pc == kSh2Polygon) { level_polygon_margins(m, c); return; }
    if (pc == kSh2ClipRect) { clip_rect_command(m, c); return; }
    // The title card's sprites (card_exit.h).
    if (m.card_exit.running) card_exit::blit(m, c, pc);
    // Eggman in INTRODUCTION (intro_exit.h).
    if (m.intro_exit.on) intro_exit::blit(m, c, pc);
    // The opening's sprites beyond the 4:3 screen (attract_wide.h).
    if (m.attract_wide) attract_wide::blit(m, c, pc);
    if (pc != kSh2BlitScaled || c.id != 0 || c.pr != kBonusItemReturn) return;
    if (!m.wide_special || PolyScene(m.poly_scene) != PolyScene::Bonus) return;
    // As far right as the centre the handler was given.
    const uint16_t mov = sdram16(m, kBonusCentreSdram);
    if ((mov & 0xFF00) != 0xEA00 || sdram16(m, kBonusCentreSdram + 2) != kBonusCentreNext) return;
    c.r[1] -= uint32_t(int(uint8_t(mov)) - kBonusCentre);
}

bool is_widened_clear(const Machine& m, uint32_t word_addr, uint32_t words, uint16_t data) {
    if (!m.wide_special) return false;
    switch (PolyScene(m.poly_scene)) {
    case PolyScene::None:  // set by hand (tests): the stage, as it always was
    case PolyScene::Stage: return data == 0 && (word_addr & 0xFF) == kSpecialClearStart && words == kSpecialClearLen + 1u;
    case PolyScene::Bonus: return data == 0 && (word_addr & 0xFF) == 0 && words == kBonusClearLen + 1u;
    // The final boss's: the same clear, and the polygon its fight starts
    // with, a white flash over the whole screen, which the rectangle clips
    // to one span of exactly the native line ($0600472A). Its corners are
    // the screen's, not projected, so moved back it would leave a C px band
    // of the arena; it is the whole widened line instead.
    case PolyScene::Boss: return (word_addr & 0xFF) == 0 && (words == kBonusClearLen + 1u || words == kBonusClearLen);
    default: return false;
    }
}

uint64_t scene_key(const Machine& m) {
    return (uint64_t(wram16(m, kGameMode)) << 32) | (uint64_t(wram16(m, kSceneZone)) << 16) |
           wram16(m, kSceneLevel);
}

bool final_boss_active(const Machine& m) {
    if (wram16(m, kSceneZone) != kWorldEntrance || wram16(m, kSceneLevel) != kFinalBossLevel) return false;
    return special_projection_loaded(m) && (special_rect_is_ours(m, PolyScene::Boss) || rect_is(m, kFullRect));
}

void boss_plane_a_margins(Vdp& v, int extra) {
    v.plane_a_hide_n = 0;
    // One full-screen scroll value, a 64-column plane.
    if (extra <= 0 || (v.reg[11] & 3) != 0 || (v.reg[16] & 3) != 1) return;
    constexpr int kCols = 64, kRing = kCols * 8;
    const int rows = 32 << ((v.reg[16] >> 4) & 1);
    const uint32_t nt = uint32_t(v.reg[2] & 0x38) << 10;
    bool used[kCols] = {};
    int n_used = 0;
    for (int c = 0; c < kCols; ++c) {
        for (int r = 0; r < rows && !used[c]; ++r) {
            const uint32_t a = (nt + 2 * uint32_t(r * kCols + c)) & 0xFFFF;
            used[c] = ((v.vram[a] << 8 | v.vram[(a + 1) & 0xFFFF]) & 0x7FF) != 0;
        }
        n_used += used[c];
    }
    if (n_used == 0 || n_used == kCols) return;
    // The picture is what the longest run of empty columns leaves: it starts
    // right after that run.
    int best = 0, best_end = 0;
    for (int c = 0, run = 0; c < 2 * kCols; ++c) {
        run = used[c % kCols] ? 0 : run + 1;
        if (run > best) { best = std::min(run, kCols); best_end = c % kCols; }
    }
    const int start = (best_end + 1) % kCols, width = 8 * (kCols - best);
    const int hscroll = (v.vram[(uint32_t(v.reg[13] & 0x3F) << 10) & 0xFFFF] << 8 |
                         v.vram[((uint32_t(v.reg[13] & 0x3F) << 10) + 1) & 0xFFFF]) & 0x3FF;
    // Screen X of its left edge, once round the ring at a time.
    int x0 = (8 * start + hscroll) % kRing;
    while (x0 > -extra - width) x0 -= kRing;
    for (x0 += kRing; x0 < kNativeWidth + extra; x0 += kRing) {
        const int x1 = x0 + width;
        if (x1 <= -extra || (x1 > 0 && x0 < kNativeWidth)) continue;  // out of view, or continues the 4:3 one
        if (v.plane_a_hide_n == 2) break;
        v.plane_a_hide_x0[v.plane_a_hide_n] = std::max(x0, -extra);
        v.plane_a_hide_x1[v.plane_a_hide_n] = std::min(x1, kNativeWidth + extra);
        ++v.plane_a_hide_n;
    }
}

bool in_lobby(const Machine& m) {
    return wram16(m, kSceneZone) == kWorldEntrance && wram16(m, kSceneLevel) <= kLastLobbyLevel;
}

namespace {

// Area k's 32 colours as the lobby's table has them ($9BA764), or false if
// the ROM does not hold the table where the lobby reads it.
bool lobby_palette(const Machine& m, int k, uint16_t* out) {
    const std::vector<uint8_t>& rom = m.rom.data;
    auto rd16 = [&](uint32_t off, uint16_t& v) {
        if (off + 2 > rom.size()) return false;
        v = uint16_t(rom[off] << 8 | rom[off + 1]);
        return true;
    };
    for (int i = 0; i < kLobbyAreas - 1; ++i) {
        uint16_t b = 0;
        if (!rd16(kLobbyAreaBounds + 2 * uint32_t(i), b) || int16_t(b) != kLobbyBounds[i]) return false;
    }
    uint16_t end = 0;
    if (!rd16(kLobbyAreaBounds + 2 * (kLobbyAreas - 1), end) || int16_t(end) >= 0) return false;
    const uint32_t base = (uint32_t(m.mars.bank & 3) << 20) + (kLobbyPalettes - 0x900000);
    const uint32_t entry = base + 5 * uint32_t(m.wram[lobby::kTime + 1] & 6) + 2 * uint32_t(k);
    uint16_t rel = 0;
    if (!rd16(entry, rel)) return false;
    const uint32_t colours = entry + uint32_t(int16_t(rel));
    for (uint32_t i = 0; i < 32; ++i)
        if (!rd16(colours + 2 * i, out[i])) return false;
    return true;
}

} // namespace

void lobby_margins(Machine& m, int e) {
    m.lobby_alt = false;
    m.lobby_alt_x0 = m.lobby_alt_x1 = 0;
    const int x = camera_x(m);
    // Rooms narrower than the view: cut outside the range the camera is
    // held to, the part of the layout the 4:3 view can show from there (since
    // issue #5 only below the corridor, room_margins). The
    // stage select room's range is one point (2816..2816): its margins would
    // show the corridor and the outdoor entrance beside it, and as the room
    // scrolls down, blocks the engine never draws. A wider range is no room:
    // its ends move as the player goes on (1552 past the COMBI CATCHER, with
    // the camera at 1573) and what lies beyond them was just in view.
    const CameraRange r = camera_range(m);
    const bool room = r.right - r.left < 2 * e;
    m.lobby_cut_left = room ? std::clamp(e - (x - r.left), 0, e) : 0;
    m.lobby_cut_right = room ? std::clamp(x + e - r.right, 0, e) : 0;
    // Issue #5: such a room is one 4:3 screen wide, and those margins show
    // what is beside it as the corridor shows it (room_margins).
    m.lobby_room_left = m.lobby_cut_left > 0;
    m.lobby_room_right = m.lobby_cut_right > 0;
    m.lobby_fade_left = m.lobby_fade_right = 0;
    // Which area's colours the game shows: the one whose table matches lines
    // 0 and 1 but for the few it cycles. The area by plane A's X first; the
    // palette follows it a frame later.
    uint16_t pal[kLobbyAreas][32];
    for (int k = 0; k < kLobbyAreas; ++k)
        if (!lobby_palette(m, k, pal[k])) return;
    auto differ = [&](int k) {
        int d = 0;
        for (int i = 0; i < 32; ++i) d += pal[k][i] != m.vdp.cram[i];
        return d;
    };
    int by_x = 0;
    while (by_x < kLobbyAreas - 1 && x >= kLobbyBounds[by_x]) ++by_x;
    int k = -1;
    for (int c : {by_x, by_x - 1, by_x + 1})
        if (c >= 0 && c < kLobbyAreas && differ(c) <= kLobbyCycled) { k = c; break; }
    // Area k is seen on world [lo, hi): columns of the widened line, world
    // x - e + i, left of lo or from hi on belong to the areas beside it.
    const int lo = k > 0 ? kLobbyBounds[k - 1] : INT32_MIN / 2;
    const int hi = k >= 0 && k < kLobbyAreas - 1 ? kLobbyBounds[k] + kNativeWidth : INT32_MAX / 2;
    const int left = std::clamp(lo - (x - e), 0, e);           // columns [0, left)
    const int right = std::clamp(x + kNativeWidth + e - hi, 0, e);  // the last `right`
    if (k < 0) {
        // A fade, or colours of no area: nothing to show them in.
        const int lk = std::clamp(e - (x - (by_x > 0 ? kLobbyBounds[by_x - 1] : INT32_MIN / 2)), 0, e);
        const int rk = by_x < kLobbyAreas - 1 ? std::clamp(x + e - kLobbyBounds[by_x], 0, e) : 0;
        m.lobby_cut_left = std::max(m.lobby_cut_left, lk);
        m.lobby_cut_right = std::max(m.lobby_cut_right, rk);
        m.lobby_fade_left = lk;
        m.lobby_fade_right = rk;
        return;
    }
    if (!left && !right) return;
    // One side at most: the areas are far wider than the margins.
    const int other = left ? k - 1 : k + 1;
    for (int i = 0; i < 32; ++i)
        m.lobby_cram[i] = m.vdp.cram[i] != pal[k][i] ? m.vdp.cram[i] : pal[other][i];
    m.lobby_alt = true;
    m.lobby_alt_x0 = left ? 0 : kNativeWidth + 2 * e - right;
    m.lobby_alt_x1 = left ? left : kNativeWidth + 2 * e;
}

void room_margins(Machine& m) {
    m.room_on = true;
    // The screen line of world row kRoomFloorY.
    m.room_floor_line = kRoomFloorY - camera_y(m);
    m.room_pillar_n = 0;
    const CameraRange r = camera_range(m);
    if (r.left != r.right) return;
    const int x0 = r.left - camera_x(m);
    for (const RoomPillar& p : kRoomPillars) {
        if (p.room_x != r.left || m.room_pillar_n == kMaxRoomPillars) continue;
        const int i = m.room_pillar_n++;
        m.room_pillar_x0[i] = x0 + p.x0;
        m.room_pillar_x1[i] = x0 + p.x1;
        m.room_pillar_mirror[i] = p.mirror == kNoMirror ? kNoMirror : x0 + p.mirror;
        m.room_pillar_src[i] = p.row0 - camera_y(m);
        m.room_pillar_period[i] = p.period;
    }
}

bool title_margins(const Machine& m) { return wram16(m, kGameMode) == title_hold::kModeTitle; }

bool sega_logo_margins(const Machine& m) { return wram16(m, kGameMode) == 0x00; }

bool menu_margins(const Machine& m) {
    const uint16_t mode = wram16(m, kGameMode);
    return mode == 0x60 || mode == 0x68 || mode == 0x48;
}

bool menu_backdrop_tiled(const Machine& m) {
    if ((m.mars.bitmap_mode & 3) != 1) return false;  // packed pixels only
    const uint8_t* fb = m.mars.fb[m.mars.fb_display];
    int same = 0, total = 0;
    for (int ln = 0; ln < kActiveLines; ln += 8) {
        const uint32_t line = (uint32_t(fb[ln * 2]) << 8) | fb[ln * 2 + 1];
        const uint32_t p = line * 2 + (m.mars.screen_shift & 1);
        for (int x = 0; x + kMenuTile < kNativeWidth; x += 2) {
            ++total;
            same += fb[(p + uint32_t(x)) & 0x1FFFF] == fb[(p + uint32_t(x + kMenuTile)) & 0x1FFFF];
        }
    }
    return same * 4 >= total * 3;
}

bool special_stage_entry(const Machine& m) {
    const uint16_t mode = wram16(m, kGameMode);
    return (mode == kModeLevel || mode == kModeStageSelectSpecial) && m.vdp.reg[16] == kSpecialPlaneSize &&
           special_projection_loaded(m) && rect_is(m, kFullRect);
}

bool wide_zone(const Machine& m) {
    if (wram16(m, kSceneZone) != kWorldEntrance) return true;
    return wram16(m, kSceneLevel) <= kFinalBossLevel;
}

bool ending_scene(const Machine& m) {
    if (!ending_level(m)) return false;
    // Both planes' name tables (64 x 32 cells in WORLD ENTRANCE) hold no tile.
    const Vdp& v = m.vdp;
    if (v.reg[16] != kLevelPlaneSize) return false;
    for (const uint32_t nt : {uint32_t(v.reg[2] & 0x38) << 10, uint32_t(v.reg[4] & 7) << 13})
        for (uint32_t i = 0; i < 64 * 32; ++i) {
            const uint32_t a = (nt + 2 * i) & 0xFFFF;
            if ((v.vram[a] << 8 | v.vram[(a + 1) & 0xFFFF]) & 0x7FF) return false;
        }
    return true;
}

bool wide_scene_active(const Machine& m) {
    if (!wide_zone(m) && !ending_scene(m)) return false;
    // INTRODUCTION's Eggman scene is widened too (issue #5): Eggman, whom
    // the game leaves standing just outside the 4:3 screen, walks on off the
    // widened one (intro_exit.h).
    if (m.level_seen_frame == ~0ull) return false;
    if (m.level_seen_frame + 8 >= m.frame_count) return true;  // the level is running
    // The level engine has stopped, but it also stops while the game is
    // paused, and the game holds the level on screen then -- dropping the
    // margins here is what made the picture snap to 4:3 and back every time
    // someone paused. Nothing moves while the engine is stopped, so the ring
    // still holds the level's tiles. Keep them until the planes are claimed by
    // something else: begin_frame has already cleared level_seen_frame if the
    // scene changed, so all that is left to rule out is a redraw within the
    // same scene -- a level restarting after a death.
    return m.full_redraw_frame == ~0ull || m.full_redraw_frame <= m.level_seen_frame;
}

int camera_x(const Machine& m) { return int(int16_t((m.wram[kPlaneAStruct] << 8) | m.wram[kPlaneAStruct + 1])); }
CameraRange camera_range(const Machine& m) {
    CameraRange r;
    r.left = int16_t(wram16(m, (kPlaneAStruct + 0xA) & 0xFFFF));
    r.right = int16_t(wram16(m, (kPlaneAStruct + 0x8) & 0xFFFF));
    return r;
}

int camera_y(const Machine& m) { return int(int16_t((m.wram[(kPlaneAStruct + 0x10) & 0xFFFF] << 8) | m.wram[(kPlaneAStruct + 0x11) & 0xFFFF])); }

int shown_camera_x(const Machine& m, int line) {
    const Vdp& v = m.vdp;
    const int x = camera_x(m);
    const int hs_line = std::clamp(line, 0, v.height() - 1);
    uint32_t a = uint32_t(v.reg[13] & 0x3F) << 10;
    switch (v.reg[11] & 3) {
    case 2: a += uint32_t(hs_line & ~7) * 4; break;
    case 3: a += uint32_t(hs_line) * 4; break;
    default: break;
    }
    const int hs = ((v.vram[a & 0xFFFF] << 8) | v.vram[(a + 1) & 0xFFFF]) & 0x3FF;
    // -hs is the camera modulo 1024: the one nearest the RAM camera.
    const int d = (((-hs - x) % 1024) + 1024 + 512) % 1024 - 512;
    return x + d;
}

MarginCut margin_cut(const Machine& m, int extra, int line) {
    // Only the part of the left margin left of the level's origin is blacked
    // out: there is no layout there, so the ring holds unrelated tiles. The
    // camera clamp keeps the margins inside the level's camera range while it
    // can; where a room is narrower than the view the margins show the tiles
    // the engine streamed anyway, which continue the room's scenery.
    MarginCut c;
    // The ending's planes are empty: nothing in the ring to hide.
    if (m.ending_wide) return c;
    // In the lobby, where plane A's scroll is the camera's, by the line
    // (issue #179); a level's camera clamp keeps its origin out of view.
    const bool by_line = line >= 0 && in_lobby(m);
    const int origin = std::clamp(extra - (by_line ? shown_camera_x(m, line) : camera_x(m)), 0, extra);
    c.left = origin;
    if (in_lobby(m)) {
        // WORLD ENTRANCE: worked out for this frame by lobby_margins. Left of
        // the origin, plane B's outdoor picture (see MarginCut). A room's
        // repeated sides are black only for a fade.
        c.left = std::min(m.room_on && m.lobby_room_left ? m.lobby_fade_left : m.lobby_cut_left, extra);
        c.backdrop = std::max(origin, c.left);
        c.right = std::min(m.room_on && m.lobby_room_right ? m.lobby_fade_right : m.lobby_cut_right, extra);
    }
    return c;
}

void begin_frame(Machine& m) {
    // A different scene is running: the level whose tiles the ring holds is
    // over, whatever the plane geometry still says. (A pause keeps the key.)
    if (m.level_seen_frame != ~0ull && scene_key(m) != m.level_scene) m.level_seen_frame = ~0ull;
    const int e = std::clamp(m.wide_extra, 0, kMaxWideExtra);
    const int eb = std::clamp(m.wide_extra_bottom, 0, kMaxWideExtraBottom);
    // plane_shift is latched when a level loads, from the setting rather than
    // from the margin width, so resizing the window mid-level widens the view
    // at once; only turning widescreen off and on again waits for the next
    // load. The bottom rows need no patch, so they only wait for a level
    // scene.
    // In play the bonus stage is called from inside a level ($892970) and
    // hands back to it: the game mode, zone and level stay the level's, the
    // level engine is merely stopped, and its plane size is the level's. So it
    // is looked for first, by its own picture, which no level has.
    const bool bonus = m.wide_enabled && e > 0 && special_projection_loaded(m) &&
                       (special_rect_is_ours(m, PolyScene::Bonus) || rect_is(m, kFullRect)) &&
                       bonus_tunnel(m, m.radial_lut);
    const bool level = !bonus && (e > 0 || eb > 0) && (e == 0 || m.plane_shift > 0) &&
                       m.vdp.reg[16] == kLevelPlaneSize && wide_scene_active(m);
    // The scenes drawn by the special stage's polygon code (PolyScene): the
    // stage itself (only side margins: its rectangle ends at 219), the
    // results screen after it, the bonus stage, and the final boss's arena,
    // which is also a level.
    PolyScene want = PolyScene::None;
    if (bonus) want = PolyScene::Bonus;
    else if (level && e > 0 && final_boss_active(m)) want = PolyScene::Boss;
    else if (!level && m.wide_enabled && e > 0) {
        if (special_stage_active(m)) want = PolyScene::Stage;
        else if (results_screen_active(m)) want = PolyScene::Results;
    }
    // Same multiple of 8 as the level clip, which also keeps the shift even,
    // so a moved fill stays word-aligned.
    const int ce = (e + 7) & ~7;
    const PolyScene had = PolyScene(m.poly_scene);
    if (had != PolyScene::None && (want != had || m.special_shift != ce)) {
        // Put the scene's own rectangle, centre and polygons back, unless
        // something has already replaced them (the next scene sets its own).
        if (special_rect_is_ours(m, had)) write_special_rect(m, native_rect(had)[0], native_rect(had)[1]);
        set_special_projection(m, 0);
        set_bonus_centre(m, 0);
        if (m.results_table_patched && results_table(m, m.special_shift)) results_table(m, 0, m.sdram);
        if (m.bonus_clip_overridden) {
            const ClipRect now = read_clip(m);
            const ClipRect native = native_clip(had);
            if (now.left == -m.special_shift && now.right == 320 + m.special_shift)
                write_clip(m, native.left, native.right, now.bottom);
        }
        m.results_table_patched = false;
        m.bonus_clip_overridden = false;
        m.special_shift = 0;
        m.special_rect_overridden = false;
        m.poly_scene = uint8_t(PolyScene::None);
    }
    m.wide_special = want != PolyScene::None;
    m.wide_active = level || m.wide_special;
    m.special_entry = !m.wide_active && m.wide_enabled && e > 0 && special_stage_entry(m);
    m.radial_len = want == PolyScene::Bonus ? kRadialLen : 0;
    if (m.wide_special) {
        m.poly_scene = uint8_t(want);
        write_special_rect(m, 0, int16_t(319 + 2 * ce));
        // Where each scene's polygons get their X: the stage's projections
        // (the final boss's arena is projected by the same code), the bonus
        // stage's centre, the results screen's list.
        if (want == PolyScene::Stage || want == PolyScene::Boss) set_special_projection(m, ce);
        if (want == PolyScene::Bonus) set_bonus_centre(m, ce);
        m.special_shift = ce;
        m.special_rect_overridden = true;
        if (want == PolyScene::Results && !m.results_table_patched) {
            results_table(m, ce, m.sdram);
            m.results_table_patched = true;
        }
        if (want == PolyScene::Bonus || want == PolyScene::Stage) {
            // The items are blitted where they are: their clip reaches into
            // the margins, as in a level, and what lands there goes to the
            // shadow. The special stage's sprite objects (rings, spheres,
            // stars; issue #5) are clipped to its 288 px picture, [16, 304),
            // which left them out of the widened tube's margins.
            const ClipRect now = read_clip(m);
            const ClipRect native = native_clip(want);
            const bool ours = now.left == -ce && now.right == 320 + ce;
            if (ours || (now.left == native.left && now.right == native.right)) {
                write_clip(m, int16_t(-ce), int16_t(320 + ce), now.bottom);
                m.bonus_clip_overridden = true;
            }
        }
    }
    m.ending_wide = level && ending_level(m);
    m.room_on = false;
    if (level && in_lobby(m)) {
        lobby_margins(m, e);
        if (m.lobby_room_left || m.lobby_room_right) room_margins(m);
    } else {
        m.lobby_alt = false;
    }
    // Only the screen's own bounds are widened, and only those are put back.
    // A scene can narrow the rectangle itself: AMAZING ARENA's boss closes it
    // from the top and bottom into a letterbox and opens it again (issue
    // #147). Those bounds are the game's and stay, whether widescreen is on
    // or turned off meanwhile; overwritten, the 32X drew what the letterbox
    // hides, and the SH-2 hung drawing it.
    const ClipRect now = read_clip(m);
    const bool ours_x = now.left <= 0 && now.left >= -kMaxWideClip && now.left % 8 == 0 &&
                        now.right >= 320 && now.right <= 320 + kMaxWideClip && now.right % 8 == 0;
    // The SH-2 blitters compare vertical bounds in 24.8 fixed point.
    const bool ours_bottom = now.bottom >= uint32_t(kActiveLines - 1) << 8 &&
                             now.bottom <= uint32_t(kActiveLines - 1 + kMaxWideExtraBottom) << 8 &&
                             (now.bottom & 0xFF) == 0;
    if (level) {
        const WideClip w = wide_clip(m);
        write_clip(m, ours_x ? w.left : now.left, ours_x ? w.right : now.right,
                   ours_bottom ? w.bottom : now.bottom);
        m.clip_overridden = true;
    } else if (m.clip_overridden) {
        // Put the native bounds back from the SDRAM image in the ROM, where
        // they are still the patch's.
        const uint8_t* r = m.rom.data.data() + kClipRectRom;
        const uint32_t bottom = (uint32_t(r[8]) << 24) | (uint32_t(r[9]) << 16) |
                                (uint32_t(r[10]) << 8) | r[11];
        write_clip(m, ours_x ? int16_t((r[0] << 8) | r[1]) : now.left,
                   ours_x ? int16_t((r[2] << 8) | r[3]) : now.right, ours_bottom ? bottom : now.bottom);
        m.clip_overridden = false;
    }
    // A level's polygons reach the margins (level_polygon_margins); the
    // final boss's arena already does, widened as a whole.
    // Also with only the rows below the screen widened.
    m.level_poly_on = level && !m.wide_special && (e > 0 || eb > 0);
    m.level_poly_margin = m.level_poly_on ? e : 0;
    m.level_poly_valid = false;
    // The opening and the SEGA logo before it (issue #180, attract_wide.h):
    // output only, the game is left as it is. Its polygons' margin parts are
    // drawn as a level's.
    m.attract_wide = !m.wide_active && m.wide_enabled && e > 0 && (title_margins(m) || sega_logo_margins(m));
    if (m.attract_wide) {
        m.level_poly_margin = e;
    } else {
        m.fb_margin[0][attract_wide::kMark] = 0;
        m.fb_margin[1][attract_wide::kMark] = 0;
    }
    // The HUD keeps to the left edge of what the margin shows of the level.
    if (level && m.wide_hud_edges && e) {
        const MarginCut cut = margin_cut(m, e);
        set_hud_shift(m, e - std::max(cut.left, cut.backdrop));
    } else {
        set_hud_shift(m, 0);
    }
}

void install(Machine& m) {
    m.m68k.hook = m68k_hook;
    m.m68k.hook_user = &m;
    m.m68k.hook_pcs = kM68kHooks;
    m.m68k.hook_count = uint32_t(sizeof kM68kHooks / sizeof kM68kHooks[0]);
    m.plane_shift = 0;
    m.level_seen_frame = ~0ull;
    m.full_redraw_frame = ~0ull;
    m.level_scene = 0;
    m.wide_active = false;
    m.clip_overridden = false;
    m.wide_special = false;
    m.special_rect_overridden = false;
    m.special_shift = 0;
    m.poly_scene = 0;
    m.results_table_patched = false;
    m.bonus_clip_overridden = false;
    m.radial_len = 0;
    m.cull_shift = 0;
    m.level_poly_margin = 0;
    m.level_poly_on = false;
    m.level_poly_valid = false;
    m.attract_wide = false;
    m.plane_fill_clamped = true;
    m.tether_called = false;
    card_exit::reset(m);
    intro_exit::reset(m);
}

} // namespace chaotix::patches
