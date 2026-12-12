// Eggman walking off the widened screen in INTRODUCTION (see intro_exit.h).
#include "runtime/intro_exit.h"
#include "cpu/sh2/sh2.h"
#include "runtime/card_exit.h"
#include "runtime/patches.h"
#include "runtime/sprite_record.h"
#include "runtime/system.h"
#include <algorithm>
#include <cstring>

namespace chaotix::intro_exit {

namespace {

constexpr uint32_t kBankTable = 0x3614;  // SDRAM: 128 frame table pointers (sprite_record.cpp)
constexpr int kBanks = 128;
constexpr int kMaxFrames = 64;
constexpr uint16_t kBlitCode = 0xD91A;   // the unscaled blitter's first instruction (card_exit.cpp)
constexpr uint32_t kScaled = 0x80000000u;  // a draw by another blitter: another pose
// The overlay grid (card_exit.h): the widest margins and rows below.
constexpr int kLeft = card_exit::kOverlayLeft, kCols = card_exit::kOverlayCols, kRows = card_exit::kOverlayRows;

inline uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline uint32_t canonical(uint32_t a) { return a & 0xDFFFFFFF; }  // cached or cache-through
inline uint16_t wram16(const Machine& m, uint32_t a) { return uint16_t(m.wram[a] << 8 | m.wram[a + 1]); }
inline bool in_rom(uint32_t a) { const uint32_t p = a & 0x1FFFFFFF; return p >= 0x02000000 && p < 0x02400000; }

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

bool read32(const Machine& m, uint32_t a, uint32_t* v) {
    uint32_t n = 0;
    const uint8_t* p = host(m, a, &n);
    if (!p || n < 4 || (a & 1)) return false;
    *v = be32(p);
    return true;
}

// His bank's graphics: its frame table, up to where the next bank's starts.
void bank_frames(const Machine& m, std::vector<uint32_t>& out) {
    out.clear();
    const uint32_t t = canonical(be32(m.sdram + kBankTable + 4 * uint32_t(kEggmanBank)));
    uint32_t probe = 0;
    if (!read32(m, t, &probe)) return;
    uint32_t end = ~0u;
    for (int b = 0; b < kBanks; ++b) {
        const uint32_t o = canonical(be32(m.sdram + kBankTable + 4 * uint32_t(b)));
        if (o > t && in_rom(o) == in_rom(t)) end = std::min(end, o);
    }
    for (int f = 0; f < kMaxFrames; ++f) {
        const uint32_t a = t + 4 * uint32_t(f);
        uint32_t v = 0;
        if (a >= end || !read32(m, a, &v)) break;
        if (v == 0xFFFFFFFFu) continue;  // an empty slot
        out.push_back(canonical(v));
    }
}

// Screen (x, y) of a byte the blitter stores at frame buffer offset o: lines
// are 512 bytes from 0x200, and a column left of the picture is at the end
// of the line before.
void screen_xy(uint32_t o, int& x, int& y) {
    const uint32_t rel = (o - patches::kFbLineBase) & 0x1FFFF;
    x = int(rel & (patches::kFbLineStride - 1));
    y = int(rel / patches::kFbLineStride);
    if (x >= int(patches::kFbLineStride) - kLeft) x -= int(patches::kFbLineStride), ++y;
}

// Shown on the widened screen and not in the 4:3 picture, which is the game's.
bool in_margins(const Machine& m, int x, int y) {
    const int e = m.level_poly_margin;
    const int eb = std::clamp(m.wide_extra_bottom, 0, patches::kMaxWideExtraBottom);
    if (y < 0 || y >= kActiveLines + eb || x < -e || x >= kNativeWidth + e) return false;
    return y >= kActiveLines || x < 0 || x >= kNativeWidth;
}

SpriteDraw sprite_of(const Draw& d, int x) {
    SpriteDraw s;
    s.graphic = s.source = d.graphic;
    s.x = x;
    s.y = d.y;
    s.flags = d.flags;
    s.clip.left = d.clip_left;
    s.clip.right = d.clip_right;
    s.clip.top = d.clip_top;
    s.clip.bottom = d.clip_bottom;
    return s;
}

void clear_overlay(State& k) {
    for (uint32_t i : k.overlay_set) k.overlay[i] = 0;
    k.overlay_set.clear();
    k.overlay_on = false;
}

void put(State& k, int x, int y, uint8_t v) {
    if (y < 0 || y >= kRows || x < -kLeft || x >= kNativeWidth + kLeft) return;
    if (k.overlay.empty()) k.overlay.assign(size_t(kRows) * kCols, 0);
    const uint32_t i = uint32_t(y * kCols + x + kLeft);
    if (!k.overlay[i]) k.overlay_set.push_back(i);
    k.overlay[i] = uint16_t(0x100 | v);
}

// The walk's cycle: the shortest period its graphics have repeated with over
// its last pictures (up to kWindow of them, and at least a whole period and
// kEvidence of them). 0 if none.
constexpr int kWindow = 40, kEvidence = 10;
int walk_period(const std::vector<Draw>& w) {
    const int n = int(w.size());
    for (int p = 1; p < n; ++p) {
        const int span = std::min(n - p, kWindow);
        if (span < p || span < kEvidence) break;
        bool ok = true;
        for (int i = n - span; i < n && ok; ++i)
            ok = w[size_t(i)].graphic == w[size_t(i - p)].graphic && w[size_t(i)].flags == w[size_t(i - p)].flags;
        if (ok) return p;
    }
    return 0;
}

// Starts carrying on the walk that just ended (k.walk).
void start_walk(State& k) {
    const int n = int(k.walk.size());
    k.walking_on = false;
    if (n < 2) return;
    int p = walk_period(k.walk);
    // No cycle: his last pose, held.
    const bool cycle = p > 0;
    if (!cycle) p = 1;
    // His speed over his last cycle (or last few steps).
    const int span = std::min(n - 1, std::max(p, cycle ? 1 : 8));
    const Draw& last = k.walk.back();
    const int dx = last.x - k.walk[size_t(n - 1 - span)].x;
    if (dx == 0) return;
    k.period = p;
    k.x0 = int64_t(last.x) << 8;
    k.step = (int64_t(dx) << 8) / span;
    k.steps = 0;
    k.walking_on = true;
}

struct Sink {
    const Machine* m;
    State* k;
    bool hidden = false;  // under a screen flash: counted, not shown
    int visible = 0;
};

void build_overlay(Machine& m, const Draw& d) {
    State& k = m.intro_exit;
    clear_overlay(k);
    if (!k.still) return;
    // His still draw out of the margins: what was there before him, where
    // nothing has been drawn over him since. A screen flash drawn after him
    // covers him whole, his bytes of its colour too: nothing to take out.
    const uint8_t* shadow = m.fb_margin[m.mars.fb_display & 1];
    if (!d.covered)
        for (const Draw::Byte& b : d.margin) {
            int x = 0, y = 0;
            screen_xy(b.o, x, y);
            if (shadow[b.o] == b.his && in_margins(m, x, y)) put(k, x, y, b.under);
        }
    // His walk, carried on.
    if (k.walking_on) {
        ++k.steps;
        const int n = int(k.walk.size());
        const Draw& g = k.walk[size_t(n - k.period + (k.steps - 1) % k.period)];
        const int x = int((k.x0 + k.step * k.steps) >> 8);
        Sink s{&m, &k, d.covered};
        auto sink = [](void* user, uint32_t o, uint8_t v) {
            Sink& s = *static_cast<Sink*>(user);
            int sx = 0, sy = 0;
            screen_xy(o, sx, sy);
            if (!in_margins(*s.m, sx, sy)) return;
            if (!s.hidden) put(*s.k, sx, sy, v);
            ++s.visible;
        };
        SpriteDraw sd = sprite_of(g, x);
        sd.clip.left = d.clip_left, sd.clip.right = d.clip_right;
        rasterise_sprite(sd, g.bytes.data(), uint32_t(g.bytes.size()), sink, &s);
        if (s.visible) ++k.pictures_carried;
        if (!s.visible || k.steps >= kMaxSteps) k.walking_on = false;
    }
    k.overlay_on = !k.overlay_set.empty();
}

} // namespace

void reset(Machine& m) {
    State& k = m.intro_exit;
    k.drawn[0] = Draw{};
    k.drawn[1] = Draw{};
    k.shown = Draw{};
    k.walk.clear();
    k.still = k.walking_on = false;
    k.steps = 0;
    k.frames.clear();
    clear_overlay(k);
}

void begin_frame(Machine& m) {
    State& k = m.intro_exit;
    const bool on = m.level_poly_on && m.level_poly_margin > 0 && wram16(m, patches::kSceneZone) == kZone &&
                    wram16(m, patches::kSceneLevel) == kLevel;
    if (!on) {
        if (k.on || k.overlay_on || k.shown.on || !k.walk.empty()) reset(m);
        k.on = false;
        return;
    }
    k.on = true;
    bank_frames(m, k.frames);
}

void blit(Machine& m, const sh2::State& c, uint32_t pc) {
    State& k = m.intro_exit;
    if (!k.on || c.id != 0) return;
    const bool plain = pc == patches::kSh2Blit;
    if (!plain && pc != patches::kSh2BlitScaled) return;
    const uint32_t g = canonical(c.r[4]);
    if (std::find(k.frames.begin(), k.frames.end(), g) == k.frames.end()) return;
    const int back = (m.mars.fb_display ^ 1) & 1;
    Draw& d = k.drawn[back];
    if (d.on) {
        // Two of his graphics in one picture: not the scene this follows.
        d.graphic = ~0u;
        d.margin.clear();
        return;
    }
    d.on = true;
    d.graphic = plain ? g : g | kScaled;
    d.x = int32_t(c.r[1]);
    d.y = int32_t(c.r[2]);
    d.flags = c.r[3];
    if (!plain) return;
    if (uint16_t(m.sdram[pc & 0x3FFFF] << 8 | m.sdram[(pc + 1) & 0x3FFFF]) != kBlitCode) {
        d.graphic = ~0u;
        return;
    }
    const uint8_t* clip = m.sdram + patches::kClipRectSdram;
    d.clip_left = int16_t(clip[0] << 8 | clip[1]);
    d.clip_right = int16_t(clip[2] << 8 | clip[3]);
    d.clip_top = int32_t(be32(clip + 4));
    d.clip_bottom = int32_t(be32(clip + 8));
    uint32_t avail = 0;
    const uint8_t* p = host(m, c.r[4], &avail);
    const uint32_t size = p ? SpriteRecorder::graphic_size(p, avail) : 0;
    if (!size) {
        d.graphic = ~0u;
        return;
    }
    d.bytes.assign(p, p + size);
    // Where it goes: the columns it covers, and the margin bytes it writes
    // over what is there now (the blitter has not run yet).
    struct Cap {
        Draw* d;
        const uint8_t* shadow;
    } cap{&d, m.fb_margin[back]};
    auto sink = [](void* user, uint32_t o, uint8_t v) {
        Cap& c = *static_cast<Cap*>(user);
        int x = 0, y = 0;
        screen_xy(o, x, y);
        c.d->lo = std::min(c.d->lo, x);
        c.d->hi = std::max(c.d->hi, x);
        const bool native = x >= 0 && x < kNativeWidth && y >= 0 && y < kActiveLines;
        if (!native) c.d->margin.push_back({o, v, c.shadow[o]});
    };
    rasterise_sprite(sprite_of(d, d.x), d.bytes.data(), size, sink, &cap);
}

void screen_flash(Machine& m) {
    State& k = m.intro_exit;
    Draw& d = k.drawn[(m.mars.fb_display ^ 1) & 1];
    if (k.on && d.on) d.covered = true;
}

void flipped(Machine& m) {
    State& k = m.intro_exit;
    const int disp = m.mars.fb_display & 1;
    Draw now = std::move(k.drawn[disp]);
    k.drawn[0] = Draw{};
    k.drawn[1] = Draw{};
    if (!k.on) return;
    const Draw prev = std::move(k.shown);
    const bool known = now.on && now.graphic != ~0u;
    const bool plain = known && !(now.graphic & kScaled);
    const bool same_place = known && prev.on && now.x == prev.x && now.y == prev.y;
    const bool same = same_place && now.graphic == prev.graphic && now.flags == prev.flags;
    // Wholly outside the 4:3 picture (nothing of it in columns 0..319).
    const bool outside = plain && (now.hi < 0 || now.lo >= kNativeWidth);
    // Put down right after walking: still, or in a pose not of his walk.
    bool new_pose = !k.walk.empty();
    const int n = int(k.walk.size());
    for (int i = 0; i < n; ++i)
        if (k.walk[size_t(i)].graphic == now.graphic) new_pose = false;
    const bool just_walked = !k.walk.empty() && prev.on && k.walk.back().x == prev.x && k.walk.back().y == prev.y &&
                             k.walk.back().graphic == prev.graphic;
    if (outside && just_walked && (same_place || new_pose)) {
        k.still = true;
        start_walk(k);
    } else if (outside && k.still && same) {
        // Still where he was put down.
    } else if (outside && same && !k.still && now.hi < 0) {
        // Still left of the 4:3 picture, where he walks off, his walk not
        // followed (a state was loaded): only taken out of the margins.
        k.still = true;
        k.walking_on = false;
    } else {
        k.still = k.walking_on = false;
        if (plain && prev.on && !same_place) {
            if (!just_walked) k.walk.clear();
            Draw w = now;
            w.margin.clear();
            w.margin.shrink_to_fit();
            k.walk.push_back(std::move(w));
            if (int(k.walk.size()) > kHistory) k.walk.erase(k.walk.begin());
        } else {
            k.walk.clear();
        }
    }
    build_overlay(m, now);
    k.shown = std::move(now);
}

} // namespace chaotix::intro_exit
