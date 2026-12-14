// The opening (attract) sequence in widescreen (see attract_wide.h).
#include "runtime/attract_wide.h"
#include "cpu/sh2/sh2.h"
#include "runtime/patches.h"
#include "runtime/sprite_record.h"
#include "runtime/system.h"
#include <algorithm>
#include <vector>

namespace chaotix::attract_wide {

namespace {

constexpr uint32_t kScaleLimits = 0x3840;  // SDRAM: int16 min, max (sprite_record.cpp)
constexpr uint32_t kWarpSine = 0x3C48;     // SDRAM: the warped blitter's sine table

inline uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
inline uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// An SH-2 address the way the blitters read it (ROM or SDRAM): a host
// pointer and how many bytes follow it there.
const uint8_t* host(const Machine& m, uint32_t a, uint32_t* avail) {
    if ((a >> 29) > 1) return nullptr;
    const uint32_t p = a & 0x1FFFFFFF;
    if (p >= 0x02000000 && p < 0x02400000 && !m.rom.data.empty()) {
        const uint32_t off = (p - 0x02000000) & uint32_t(m.rom.data.size() - 1);
        *avail = uint32_t(m.rom.data.size()) - off;
        return m.rom.data.data() + off;
    }
    if (p >= 0x06000000 && p < 0x08000000) {
        const uint32_t off = p & 0x3FFFF;
        *avail = 0x40000 - off;
        return m.sdram + off;
    }
    return nullptr;
}

// The first instruction of each blitter (sprite_record.cpp): the hook is
// about that routine, not whatever else a scene put at its address.
uint16_t expected_code(uint32_t pc) {
    switch (pc) {
    case patches::kSh2Blit: return 0xD91A;
    case patches::kSh2BlitScaled: return 0xD02C;
    case patches::kSh2BlitWarped: return 0x9043;
    default: return 0;
    }
}

struct Sink {
    uint8_t* shadow;
    int e;
};

} // namespace

bool active(const Machine& m) { return m.attract_wide; }

bool shown(const Machine& m) { return m.attract_wide && m.fb_margin[m.mars.fb_display & 1][kMark] != 0; }

void cleared(Machine& m) { m.fb_margin[(m.mars.fb_display ^ 1) & 1][kMark] = 1; }

void blit(Machine& m, const sh2::State& c, uint32_t pc) {
    if (!m.attract_wide || c.id != 0) return;
    const uint16_t code = expected_code(pc);
    if (!code || be16(m.sdram + (pc & 0x3FFFF)) != code) return;
    const int e = std::clamp(m.wide_extra, 0, patches::kMaxWideExtra);
    if (e <= 0) return;
    // The game's clip: widened only where it is the screen's own bound.
    const uint8_t* clip = m.sdram + patches::kClipRectSdram;
    SpriteDraw d;
    d.clip.left = int16_t(be16(clip));
    d.clip.right = int16_t(be16(clip + 2));
    d.clip.top = int32_t(be32(clip + 4));
    d.clip.bottom = int32_t(be32(clip + 8));
    d.clip.scale_min = int16_t(be16(m.sdram + kScaleLimits));
    d.clip.scale_max = int16_t(be16(m.sdram + kScaleLimits + 2));
    // Multiples of 8 as the level clip (the blitters pair columns into words).
    const int ce = (e + 7) & ~7;
    const bool left = d.clip.left == 0, right = d.clip.right == kNativeWidth;
    if (!left && !right) return;
    if (left) d.clip.left = int16_t(-ce);
    if (right) d.clip.right = int16_t(kNativeWidth + ce);
    d.graphic = d.source = c.r[4];
    d.x = int32_t(c.r[1]);
    d.y = int32_t(c.r[2]);
    d.flags = c.r[3];
    d.kind = pc == patches::kSh2BlitScaled ? SpriteKind::Scaled
             : pc == patches::kSh2BlitWarped ? SpriteKind::Warped : SpriteKind::Plain;
    if (d.kind == SpriteKind::Scaled) d.sx = int32_t(c.r[5]), d.sy = int32_t(c.r[6]);
    // The graphic as the blitter reads it: a character's is the recoloured
    // copy in the scratch buffer r4 points to, as drawn.
    uint32_t avail = 0;
    const uint8_t* p = host(m, d.graphic, &avail);
    const uint32_t size = p ? SpriteRecorder::graphic_size(p, avail) : 0;
    if (!size) return;
    std::vector<uint8_t> warp;
    if (d.kind == SpriteKind::Warped) {
        uint32_t n = 0;
        const uint8_t* prm = host(m, c.r[5], &n);
        for (uint32_t i = 0; i < kWarpParamBytes; ++i) warp.push_back(prm && i < n ? prm[i] : 0);
        warp.insert(warp.end(), m.sdram + kWarpSine, m.sdram + kWarpSine + kWarpSineBytes);
    }
    // Its bytes outside the native columns, on the picture's lines, into the
    // back buffer's margins.
    Sink s{m.fb_margin[(m.mars.fb_display ^ 1) & 1], e};
    auto sink = [](void* user, uint32_t o, uint8_t v) {
        const Sink& s = *static_cast<const Sink*>(user);
        const uint32_t rel = (o - patches::kFbLineBase) & 0x1FFFF;
        int x = int(rel & (patches::kFbLineStride - 1)), y = int(rel / patches::kFbLineStride);
        // A column left of the picture is at the end of the line before.
        if (x >= int(patches::kFbLineStride) - patches::kMaxWideExtra) x -= int(patches::kFbLineStride), ++y;
        if (y < 0 || y >= kActiveLines || (x >= 0 && x < kNativeWidth) || x < -s.e || x >= kNativeWidth + s.e) return;
        s.shadow[o & 0x1FFFF] = v;
    };
    rasterise_sprite(d, p, size, sink, &s, warp.empty() ? nullptr : warp.data());
}

} // namespace chaotix::attract_wide
