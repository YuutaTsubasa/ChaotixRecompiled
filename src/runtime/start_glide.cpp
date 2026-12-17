#include "start_glide.h"

#include "sprite_record.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace chaotix {

namespace {

constexpr uint8_t kColour[2] = {0x12, 0x24};  // the player's, the partner's
// How far past the 4:3 screen a hotspot can be and still be a character's
// place: the widened margins (at most 80 px) and the whirlwind's circle
// (Y -31 to 35) are well inside.
constexpr int32_t kNearX = 160, kNearY = 128;

// A character's draw near the screen. Where only one character falls into
// WORLD ENTRANCE from the sky (player and partner the same, as the
// finished-run recording leaves them), the picture before it is put down
// also holds that character's draws once more at Y 512, scaled 0x10: the
// game's projection at the end of the fall, far below the screen. They are
// no place to glide from (from there the glide drew the character off
// screen for a quarter second); they are left as the game drew them.
bool near_screen(const SpriteDraw& d) {
    return d.x >= -kNearX && d.x < 320 + kNearX && d.y >= -kNearY && d.y < 224 + kNearY;
}

bool is_character(const SpriteDraw& d, int who) {
    return d.colour == kColour[who] && d.bank >= 0 && d.bank < 16 && near_screen(d);
}

int32_t mix(int32_t a, int32_t b, double e) { return int32_t(std::lround(a + (b - a) * e)); }

} // namespace

StartGlide::Place StartGlide::place_of(const SpriteList& list, int who) {
    Place p;
    for (const SpriteDraw& d : list.draws) {
        if (!is_character(d, who)) continue;
        if (d.kind == SpriteKind::Scaled) p.scaled = true;
        if (p.seen) continue;
        p.seen = true;
        p.x = d.x;
        p.y = d.y;
        p.s = d.kind == SpriteKind::Scaled ? d.sx : 0x100;
    }
    return p;
}

bool StartGlide::picture(const SpriteList& list, std::vector<SpriteMove>& moves, const GlideAnchor* anchors) {
    moves.assign(list.draws.size(), SpriteMove{});
    bool any = false;
    for (int who = 0; who < 2; ++who) {
        Place now = place_of(list, who);
        GlideAnchor anchor = anchors ? anchors[who] : GlideAnchor{};
        const GlideAnchor anchor_before = last_anchor_[who];
        // A screen X left behind by a camera's jump (start_glide.h): the
        // object was where it was drawn, the camera and the object moved on
        // together, and its screen X went back by as much.
        Follow& f = follow_[who];
        if (f.on && !(follow_on && anchor.seen && anchor.x == f.x && anchor.world_x == f.world_x &&
                      anchor.camera_x == f.camera_x))
            f.on = false;
        if (!f.on && follow_on && anchor.seen && anchor_before.seen &&
            anchor_before.world_x - anchor_before.camera_x == anchor_before.x) {
            const int32_t d = anchor.camera_x - anchor_before.camera_x;
            if (std::abs(d) >= kMinJump && anchor.world_x - anchor_before.world_x == d &&
                anchor.x == anchor_before.x - d)
                f = Follow{true, d, anchor.x, anchor.world_x, anchor.camera_x};
        }
        // Only a picture drawn there: the one before the screen X was worked
        // out again, or drawn before it went wrong, is where the object is.
        const int32_t shift = f.on && now.seen && now.x == f.x ? f.dx : 0;
        if (f.on) anchor.x += f.dx;
        now.x += shift;
        if (shift) ++follows;
        const Place before = last_[who];
        last_[who] = now;
        last_anchor_[who] = anchor;
        // Where the object was at the character's place before, it must have
        // gone where the place went; elsewhere it says nothing (start_glide.h).
        bool object_stayed = false;
        if (anchor.seen && anchor_before.seen && before.seen && std::abs(anchor_before.x - before.x) <= kAnchorSlack &&
            std::abs(anchor_before.y - before.y) <= kAnchorSlack) {
            const int32_t ax = anchor.x - anchor_before.x, ay = anchor.y - anchor_before.y;
            const int32_t px = now.x - before.x, py = now.y - before.y;
            object_stayed = std::abs(px - ax) > kAnchorSlack || std::abs(py - ay) > kAnchorSlack;
        }
        Glide& g = glide_[who];
        const int fell = fall_[who];
        const bool falls = before.seen && now.seen && before.s != 0x100 && now.s != 0x100 && now.x == before.x &&
                           now.y >= before.y && now.s >= before.s;
        fall_[who] = falls ? std::min(fell + 1, kMinFall) : 0;
        if (!now.seen) {
            g.step = 0;
            continue;
        }
        if (glides_on && before.seen && std::abs(before.s - 0x100) >= kMinScaleJump && now.s == 0x100 && !now.scaled &&
            !object_stayed && (std::abs(now.x - before.x) >= kMinJump || std::abs(now.y - before.y) >= kMinJump)) {
            g.step = 1;
            g.from = before;
            // Drawn larger than life (S below 0x100) at a circle's end, a
            // character is nearer than the whirlwind and hidden in it: it
            // starts at its own size, not as a giant popping out. Falling,
            // it keeps the size it was drawn and goes on falling.
            if (fell < kMinFall) g.from.s = std::max<int32_t>(before.s, 0x100);
            ++glides;
        } else if (g.step) {
            ++g.step;
        }
        if (g.step >= kPictures) g.step = 0;
        if (!g.step && !shift) continue;
        // Gliding, a mix of where it was and where it is; otherwise only
        // moved on by the shift. Smoothstep: no jolt at either end.
        const double t = double(g.step) / kPictures, e = g.step ? t * t * (3 - 2 * t) : 1.0;
        const int32_t x = g.step ? mix(g.from.x, now.x, e) : now.x, y = g.step ? mix(g.from.y, now.y, e) : now.y;
        const int32_t s = g.step ? mix(g.from.s, now.s, e) : now.s;
        // A scale is a step (8.8): larger draws smaller. Offsets from the
        // first draw shrink as the scale grows; the scales grow with it.
        const double k = double(s) / now.s;
        for (size_t j = 0; j < list.draws.size(); ++j) {
            const SpriteDraw& d = list.draws[j];
            if (!is_character(d, who)) continue;
            const int32_t sx = d.kind == SpriteKind::Scaled ? d.sx : 0x100;
            const int32_t sy = d.kind == SpriteKind::Scaled ? d.sy : 0x100;
            SpriteMove& mv = moves[j];
            mv.on = true;
            mv.x = x + int32_t(std::lround((d.x + shift - now.x) / k));
            mv.y = y + int32_t(std::lround((d.y - now.y) / k));
            mv.sx = int32_t(std::lround(sx * k));
            mv.sy = int32_t(std::lround(sy * k));
            any = true;
        }
    }
    return any;
}

bool StartGlide::watching() const {
    for (int who = 0; who < 2; ++who)
        if ((last_[who].seen && last_[who].s != 0x100) || glide_[who].step || follow_[who].on) return true;
    return false;
}

void StartGlide::reset() {
    for (int who = 0; who < 2; ++who) {
        last_[who] = Place{};
        last_anchor_[who] = GlideAnchor{};
        glide_[who] = Glide{};
        fall_[who] = 0;
        follow_[who] = Follow{};
    }
}

} // namespace chaotix
