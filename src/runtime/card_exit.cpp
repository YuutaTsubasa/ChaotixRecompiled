// The title card leaving a widened level's margins (see card_exit.h).
#include "runtime/card_exit.h"
#include "cpu/sh2/sh2.h"
#include "runtime/patches.h"
#include "runtime/sprite_record.h"
#include "runtime/system.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace chaotix::card_exit {

namespace {

constexpr uint32_t kBankTable = 0x3614;  // SDRAM: 128 frame table pointers (sprite_record.cpp)
constexpr int kBanks = 128;
constexpr int kMaxFrames = 64;
constexpr int kMaxPieces = 255;          // owner bytes hold index + 1
// How far (in px, either axis) from where a piece's last step would take it a
// piece drawn with another graphic is taken for the same one changed.
constexpr int kNear = 8;

static_assert(kOverlayLeft == patches::kMaxWideExtra && kOverlayCols == kNativeWidth + 2 * patches::kMaxWideExtra &&
                  kOverlayRows == kActiveLines + patches::kMaxWideExtraBottom,
              "the overlay covers the widest margins and rows below");

inline uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline uint32_t canonical(uint32_t a) { return a & 0xDFFFFFFF; }  // cached or cache-through
inline uint16_t sdram16(const Machine& m, uint32_t off) { return uint16_t(m.sdram[off] << 8 | m.sdram[off + 1]); }

// A long word at an SH-2 address in ROM or SDRAM, as the blitters read it.
bool read32(const Machine& m, uint32_t a, uint32_t* v) {
    if ((a >> 29) > 1 || (a & 1)) return false;
    const uint32_t p = a & 0x1FFFFFFF;
    if (p >= 0x02000000 && p < 0x02400000 && !m.rom.data.empty()) {
        const uint32_t off = (p - 0x02000000) & uint32_t(m.rom.data.size() - 1);
        if (off + 4 > m.rom.data.size()) return false;
        *v = be32(m.rom.data.data() + off);
        return true;
    }
    if (p >= 0x06000000 && p < 0x08000000) {
        const uint32_t off = p & 0x3FFFF;
        if (off + 4 > 0x40000) return false;
        *v = be32(m.sdram + off);
        return true;
    }
    return false;
}

inline bool in_rom(uint32_t a) { const uint32_t p = a & 0x1FFFFFFF; return p >= 0x02000000 && p < 0x02400000; }

// The card bank's graphics: its frame table, up to where the next bank's
// table starts.
void card_frames(const Machine& m, std::vector<uint32_t>& out) {
    out.clear();
    const uint32_t t = canonical(be32(m.sdram + kBankTable + 4 * uint32_t(kCardBank)));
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
        uint32_t first = 0;
        if (!read32(m, canonical(v), &first)) break;
        out.push_back(canonical(v));
    }
}

// The first instruction of each blitter (as sprite_record.cpp checks): the
// hook is about that routine, not whatever else a scene put at its address.
uint16_t blitter_code(uint32_t pc) {
    switch (pc) {
    case patches::kSh2Blit: return 0xD91A;
    case patches::kSh2BlitScaled: return 0xD02C;
    default: return 0;
    }
}

// Shown at all on the widened screen: in a margin, or on a row below the
// screen, and not in the 4:3 picture, which is the game's.
bool visible(const Machine& m, int x, int y) {
    const int e = m.level_poly_margin;
    const int eb = std::clamp(m.wide_extra_bottom, 0, patches::kMaxWideExtraBottom);
    if (y < 0 || y >= kActiveLines + eb || x < -e || x >= kNativeWidth + e) return false;
    return y >= kActiveLines || x < 0 || x >= kNativeWidth;
}

// Frame buffer offset of screen (x, y) in a level's uniform line grid.
inline uint32_t offset(int x, int y) {
    return uint32_t(int32_t(patches::kFbLineBase) + y * int32_t(patches::kFbLineStride) + x) & 0x1FFFF;
}

int add_piece(Machine& m, uint64_t key, int x, int y) {
    State& k = m.card_exit;
    const int back = (m.mars.fb_display ^ 1) & 1;
    std::vector<Piece>& list = k.drawn[back];
    if (int(list.size()) >= kMaxPieces) return 0;
    // The colours the card is drawn in: the game puts its own back as the
    // card ends, while its last pictures may still be on screen.
    if (list.empty()) std::memcpy(k.pal[back], m.mars.pal, sizeof k.pal[back]);
    Piece p;
    p.key = key;
    p.x = x;
    p.y = y;
    list.push_back(std::move(p));
    return int(list.size());
}

// Whether a piece's next step would have taken what of it is in the 4:3
// picture wholly out of it: then the 4:3 picture does not show it deleted.
// (A piece not seen moving has no step: dx and dy are 0.)
bool leaves_the_picture(const Piece& q) {
    if (q.nx0 > q.nx1) return true;
    const int x0 = q.nx0 + q.dx, x1 = q.nx1 + q.dx, y0 = q.ny0 + q.dy, y1 = q.ny1 + q.dy;
    return x1 < 0 || x0 >= kNativeWidth || y1 < 0 || y0 >= kActiveLines;
}

// Where a piece is on the widened screen: columns lo..hi and rows y0..y1,
// in the 4:3 picture and the margins together (lo > hi: nowhere).
struct Span {
    int lo = 1 << 30, hi = -(1 << 30), y0 = 1 << 30, y1 = -(1 << 30);
};
Span extent(const Piece& q) {
    Span s;
    if (q.nx0 <= q.nx1) s = {q.nx0, q.nx1, q.ny0, q.ny1};
    for (const Pixel& p : q.px) {
        s.lo = std::min(s.lo, int(p.x));
        s.hi = std::max(s.hi, int(p.x));
        s.y0 = std::min(s.y0, int(p.y));
        s.y1 = std::max(s.y1, int(p.y));
    }
    return s;
}

void note_native(Piece& p, int x0, int x1, int y0, int y1) {
    p.nx0 = std::min(p.nx0, x0);
    p.nx1 = std::max(p.nx1, x1);
    p.ny0 = std::min(p.ny0, y0);
    p.ny1 = std::max(p.ny1, y1);
}

// The palette indices the card's sprites draw with: the card's own block of
// the palette (0x3C..0x5F in every zone). Its rectangles are filled from it.
inline void sprite_colour(State& k, const Piece& p, uint8_t index) {
    if (p.key >> 63) return;
    k.colour_lo = std::min(k.colour_lo, index);
    k.colour_hi = std::max(k.colour_hi, index);
}
// Whether a piece is drawn in the card's colours: a sprite of its bank is;
// a rectangle, taken for the card's only by when it is drawn, must be
// filled from the block its sprites use (a level polygon that happened to
// be an axis-aligned rectangle then is not).
bool in_card_colours(const State& k, const Piece& p) {
    if (!(p.key >> 63)) return true;
    const uint8_t a = uint8_t(p.key >> 8), b = uint8_t(p.key);
    return k.colour_lo <= k.colour_hi && a >= k.colour_lo && a <= k.colour_hi && b >= k.colour_lo &&
           b <= k.colour_hi;
}

void clear_overlay(State& k) {
    for (uint32_t i : k.overlay_set) k.overlay[i] = 0;
    k.overlay_set.clear();
    k.overlay_on = false;
}

void build_overlay(Machine& m) {
    State& k = m.card_exit;
    clear_overlay(k);
    const bool done = !k.running;
    if (k.carried.empty() && (!done || k.shown.empty())) return;
    if (k.overlay.empty()) k.overlay.assign(size_t(kOverlayRows) * kOverlayCols, 0);
    auto put = [&](int x, int y, uint8_t index, const uint16_t* pal) {
        if (!index || !visible(m, x, y)) return;
        const uint32_t i = uint32_t(y * kOverlayCols + x + kOverlayLeft);
        if (!k.overlay[i]) k.overlay_set.push_back(i);
        k.overlay[i] = 0x10000u | uint32_t(index) << 17 | pal[index];
    };
    // The card's last picture, still on screen after the card is done: in
    // the colours it was drawn in.
    if (done)
        for (const Piece& p : k.shown)
            for (const Pixel& q : p.px) put(q.x, q.y, q.index, k.shown_pal);
    // And the pieces the game has deleted, where they would be now.
    for (const Carried& c : k.carried)
        for (const Pixel& q : c.px) put(q.x + c.ox, q.y + c.oy, q.index, c.pal);
    k.overlay_on = !k.overlay_set.empty();
}

} // namespace

void reset(Machine& m) {
    State& k = m.card_exit;
    k.running = k.was_running = false;
    k.current = 0;
    k.colour_lo = 0xFF, k.colour_hi = 0;
    for (int b = 0; b < 2; ++b) {
        k.drawn[b].clear();
        k.has_sprite[b] = false;
        if (!k.owner[b].empty()) std::fill(k.owner[b].begin(), k.owner[b].end(), uint8_t(0));
    }
    k.shown.clear();
    k.carried.clear();
    k.frames.clear();
    clear_overlay(k);
}

void begin_frame(Machine& m) {
    State& k = m.card_exit;
    // Only a widened level has margins the card can be left in.
    if (!m.level_poly_on) {
        if (k.running || !k.shown.empty() || !k.carried.empty() || k.overlay_on || !k.drawn[0].empty() ||
            !k.drawn[1].empty())
            reset(m);
        return;
    }
    k.running = m.wram[kCardDone] == 0;
    // A new card: the colours its sprites draw with are gathered afresh.
    if (k.running && !k.was_running) k.colour_lo = 0xFF, k.colour_hi = 0;
    k.was_running = k.running;
    if (k.running) card_frames(m, k.frames);
    else k.frames.clear();
    build_overlay(m);
}

void blit(Machine& m, const sh2::State& c, uint32_t pc) {
    State& k = m.card_exit;
    if (!k.running || c.id != 0) return;
    k.current = 0;
    const uint16_t code = blitter_code(pc);
    if (!code || sdram16(m, pc & 0x3FFFF) != code) return;
    const uint32_t g = canonical(c.r[4]);
    if (std::find(k.frames.begin(), k.frames.end(), g) == k.frames.end()) return;
    const bool scaled = pc == patches::kSh2BlitScaled;
    const uint64_t scale = scaled ? uint64_t((c.r[5] & 0xFFF) << 12 | (c.r[6] & 0xFFF)) : 0;
    const uint64_t key = uint64_t(g) | uint64_t(c.r[3] & 0xFF) << 32 | scale << 40;
    k.current = add_piece(m, key, int32_t(c.r[1]), int32_t(c.r[2]));
    if (k.current) k.has_sprite[(m.mars.fb_display ^ 1) & 1] = true;
}

int polygon(Machine& m, int n, const int* vx, const int* vy, uint16_t word) {
    State& k = m.card_exit;
    k.current = 0;
    if (!k.running || n != 4) return 0;
    // An axis-aligned rectangle: every corner on its bounding box's corners.
    const int x0 = std::min({vx[0], vx[1], vx[2], vx[3]}), x1 = std::max({vx[0], vx[1], vx[2], vx[3]});
    const int y0 = std::min({vy[0], vy[1], vy[2], vy[3]}), y1 = std::max({vy[0], vy[1], vy[2], vy[3]});
    if (x0 >= x1 || y0 >= y1) return 0;
    for (int i = 0; i < 4; ++i)
        if ((vx[i] != x0 && vx[i] != x1) || (vy[i] != y0 && vy[i] != y1)) return 0;
    const uint64_t key = 1ull << 63 | uint64_t(word) | uint64_t((x1 - x0) & 0xFFFF) << 16 |
                         uint64_t((y1 - y0) & 0xFFFF) << 32;
    const int id = add_piece(m, key, x0, y0);
    // The rasterizer draws the part on the 4:3 screen itself.
    if (id && x1 >= 0 && x0 < kNativeWidth && y1 >= 0 && y0 < kActiveLines)
        note_native(k.drawn[(m.mars.fb_display ^ 1) & 1][size_t(id - 1)], std::max(x0, 0),
                    std::min(x1, kNativeWidth - 1), std::max(y0, 0), std::min(y1, kActiveLines - 1));
    return id;
}

void wrote(Machine& m, uint32_t o, int piece) {
    State& k = m.card_exit;
    std::vector<uint8_t>& own = k.owner[(m.mars.fb_display ^ 1) & 1];
    if (own.empty()) {
        if (!piece) return;
        own.assign(0x20000, 0);
    }
    own[o & 0x1FFFF] = uint8_t(piece);
    const std::vector<Piece>& list = k.drawn[(m.mars.fb_display ^ 1) & 1];
    if (piece > 0 && piece <= int(list.size()))
        sprite_colour(k, list[size_t(piece - 1)], m.fb_margin[(m.mars.fb_display ^ 1) & 1][o & 0x1FFFF]);
}

void wrote_native(Machine& m, uint32_t o) {
    State& k = m.card_exit;
    std::vector<Piece>& list = k.drawn[(m.mars.fb_display ^ 1) & 1];
    if (k.current < 1 || k.current > int(list.size())) return;
    const int rel = int(o) - int(patches::kFbLineBase);
    if (rel < 0) return;
    const int x = rel & int(patches::kFbLineStride - 1), y = rel / int(patches::kFbLineStride);
    note_native(list[size_t(k.current - 1)], x, x, y, y);
    sprite_colour(k, list[size_t(k.current - 1)], m.mars.fb[(m.mars.fb_display ^ 1) & 1][o]);
}

void flipped(Machine& m) {
    State& k = m.card_exit;
    const int d = m.mars.fb_display & 1;
    std::vector<Piece> now = std::move(k.drawn[d]);
    k.drawn[d].clear();
    // Rectangles alone are not the card (it always has a sprite on screen).
    if (!k.has_sprite[d]) now.clear();
    k.has_sprite[d] = false;
    // What each piece left in the margins and on the rows below the screen.
    const std::vector<uint8_t>& own = k.owner[d];
    if (!now.empty() && !own.empty()) {
        // The margins as the picture shows them: with replacement graphics
        // (or the start glide's moves) that is the sprite layer's picture,
        // composed again from the emulated one (sprite_record.h). The
        // recorder has already been told of this flip; it composes a picture
        // once, so the compositor's lines then find it done.
        const uint8_t* fb = m.mars.fb[d];
        const uint8_t* shadow = m.fb_margin[d];
        if (m.sprites) m.sprites->shown(m, fb, shadow);
        for (int y = 0; y < kOverlayRows; ++y)
            for (int x = -kOverlayLeft; x < kNativeWidth + kOverlayLeft; ++x) {
                if (y < kActiveLines && x == 0) x = kNativeWidth;
                const uint32_t o = offset(x, y);
                const int p = own[o];
                if (p && p <= int(now.size())) now[size_t(p - 1)].px.push_back({int16_t(x), int16_t(y), shadow[o]});
            }
    }
    // The pieces already carried move on a step with the new picture.
    for (Carried& c : k.carried) {
        c.ox += c.dx;
        c.oy += c.dy;
        ++c.steps;
    }
    // Each piece of the picture before is found again in this one, and its
    // step is how far it moved; one missing was deleted by the game. First
    // by the same graphic or rectangle, nearest to where its last step would
    // have taken it (not by draw order: the plaque's two edges are the same
    // rectangle). Then a piece whose graphic, flags, scale or size changed
    // is still the same piece if a new one of its kind (sprite or rectangle)
    // is drawn near there: otherwise a copy would slide on beside the piece
    // the game still draws.
    std::vector<bool> found(now.size(), false), kept(k.shown.size(), false);
    auto match = [&](bool same_key) {
        struct Pair {
            int d;
            size_t q, i;
        };
        std::vector<Pair> pairs;
        for (size_t s = 0; s < k.shown.size(); ++s) {
            if (kept[s]) continue;
            const Piece& q = k.shown[s];
            const int px = q.x + q.dx, py = q.y + q.dy;
            for (size_t i = 0; i < now.size(); ++i) {
                if (found[i]) continue;
                if (same_key ? now[i].key != q.key : (now[i].key >> 63) != (q.key >> 63)) continue;
                const int d = std::max(std::abs(now[i].x - px), std::abs(now[i].y - py));
                if (same_key || d <= kNear) pairs.push_back({d, s, i});
            }
        }
        std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.d < b.d; });
        for (const Pair& p : pairs) {
            if (kept[p.q] || found[p.i]) continue;
            kept[p.q] = found[p.i] = true;
            Piece& n = now[p.i];
            n.dx = n.x - k.shown[p.q].x;
            n.dy = n.y - k.shown[p.q].y;
            n.moving = true;
        }
    };
    match(true);
    match(false);
    std::vector<Piece*> deleted;
    for (size_t s = 0; s < k.shown.size(); ++s)
        if (!kept[s]) deleted.push_back(&k.shown[s]);
    // The pieces deleted together that moved together, side by side, are
    // one part of the card (the box and its frame, the plaque and its
    // edges): the same step, and rows (or, moving up or down, columns) in
    // common. A part goes on only if the 4:3 picture does not see any of it
    // deleted: the next step would have taken each of its pieces wholly out
    // of that picture. Otherwise it goes from the margins too, as it does
    // from the picture. A piece that was not moving is deleted in place.
    std::vector<Piece*> movers;
    std::vector<Span> spans;
    for (Piece* q : deleted) {
        const Span e = extent(*q);
        if (q->moving && (q->dx || q->dy) && e.lo <= e.hi) movers.push_back(q), spans.push_back(e);
    }
    std::vector<int> part(movers.size());
    for (size_t i = 0; i < movers.size(); ++i) part[i] = int(i);
    for (size_t i = 0; i < movers.size(); ++i)
        for (size_t j = i + 1; j < movers.size(); ++j) {
            const Piece& a = *movers[i];
            const Piece& b = *movers[j];
            const bool across = a.dx != 0;  // moving sideways: rows in common
            const Span& sa = spans[i];
            const Span& sb = spans[j];
            const bool side_by_side = across ? sa.y0 <= sb.y1 && sb.y0 <= sa.y1 : sa.lo <= sb.hi && sb.lo <= sa.hi;
            if (a.dx != b.dx || a.dy != b.dy || !side_by_side) continue;
            const int from = part[j], to = part[i];
            for (int& p : part)
                if (p == from) p = to;
        }
    std::vector<bool> stays(movers.size(), false);
    for (size_t i = 0; i < movers.size(); ++i)
        if (!leaves_the_picture(*movers[i]))
            for (size_t j = 0; j < movers.size(); ++j)
                if (part[j] == part[i]) stays[j] = true;
    for (size_t i = 0; i < movers.size(); ++i) {
        Piece* q = movers[i];
        if (stays[i] || !in_card_colours(k, *q) || q->px.empty()) continue;
        Carried c;
        c.px = std::move(q->px);
        c.dx = c.ox = q->dx;
        c.dy = c.oy = q->dy;
        c.steps = 1;
        std::memcpy(c.pal, k.shown_pal, sizeof c.pal);
        k.carried.push_back(std::move(c));
    }
    // Gone once nothing of it is left on the widened screen.
    k.carried.erase(std::remove_if(k.carried.begin(), k.carried.end(),
                                   [&](const Carried& c) {
                                       if (c.steps > kMaxSteps) return true;
                                       for (const Pixel& q : c.px)
                                           if (visible(m, q.x + c.ox, q.y + c.oy)) return false;
                                       return true;
                                   }),
                    k.carried.end());
    k.shown = std::move(now);
    std::memcpy(k.shown_pal, k.pal[d], sizeof k.shown_pal);
    // The other buffer is drawn again from here. Once the card is done,
    // nothing is followed until the next one: the owners go.
    const int back = d ^ 1;
    k.drawn[back].clear();
    k.has_sprite[back] = false;
    k.current = 0;
    if (!k.running) {
        for (std::vector<uint8_t>& o : k.owner) std::vector<uint8_t>().swap(o);
    } else if (!k.owner[back].empty()) {
        std::fill(k.owner[back].begin(), k.owner[back].end(), uint8_t(0));
    }
}

} // namespace chaotix::card_exit
