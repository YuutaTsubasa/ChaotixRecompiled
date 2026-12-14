// SH-2 address space and the 32X system registers (shared with the 68K side).
#include "system.h"
#include "divide.h"
#include "patches.h"
#include "attract_wide.h"
#include "audio/pwm_samples.h"
#include "log.h"
#include "sprite_record.h"
#include <climits>
#include <cstring>

namespace chaotix {

namespace {


uint32_t cb_r8(void* u, uint32_t a) { auto* c = static_cast<Sh2BusCtx*>(u); return c->m->sh2_read(c->cpu, a, 1); }
uint32_t cb_r16(void* u, uint32_t a) { auto* c = static_cast<Sh2BusCtx*>(u); return c->m->sh2_read(c->cpu, a, 2); }
uint32_t cb_r32(void* u, uint32_t a) { auto* c = static_cast<Sh2BusCtx*>(u); return c->m->sh2_read(c->cpu, a, 4); }
void cb_w8(void* u, uint32_t a, uint32_t v) { auto* c = static_cast<Sh2BusCtx*>(u); c->m->sh2_write(c->cpu, a, v, 1); }
void cb_w16(void* u, uint32_t a, uint32_t v) { auto* c = static_cast<Sh2BusCtx*>(u); c->m->sh2_write(c->cpu, a, v, 2); }
void cb_w32(void* u, uint32_t a, uint32_t v) { auto* c = static_cast<Sh2BusCtx*>(u); c->m->sh2_write(c->cpu, a, v, 4); }

inline uint32_t be_read(const uint8_t* p, int size) {
    if (size == 1) return p[0];
    if (size == 2) return (uint32_t(p[0]) << 8) | p[1];
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
inline void be_write(uint8_t* p, uint32_t v, int size) {
    if (size == 1) { p[0] = uint8_t(v); return; }
    if (size == 2) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); return; }
    p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v);
}

// Code ranges [first, second) as one bit per byte of an area of `bytes`.
std::vector<uint8_t> code_bits(const std::vector<std::pair<uint32_t, uint32_t>>& ranges, uint32_t bytes) {
    std::vector<uint8_t> bits(bytes / 8, 0);
    for (const auto& r : ranges)
        for (uint32_t o = r.first; o < r.second && o < bytes; ++o) bits[o >> 3] |= uint8_t(1u << (o & 7));
    return bits;
}

// Whether a write of `size` bytes at `off` touches a code byte: what a write
// overlapping one of the ranges was.
inline bool code_hit(const std::vector<uint8_t>& bits, uint32_t off, int size) {
    for (uint32_t o = off; o < off + uint32_t(size); ++o)
        if ((o >> 3) < bits.size() && (bits[o >> 3] >> (o & 7) & 1)) return true;
    return false;
}

// Whether writing `v` (`size` bytes) at `p` changes what is there.
inline bool changes(const uint8_t* p, uint32_t v, int size) {
    const uint32_t mask = size == 4 ? 0xFFFFFFFFu : (1u << (8 * size)) - 1;
    return be_read(p, size) != (v & mask);
}

} // namespace

void Machine::code_ranges_changed() {
    sdram_code_bits = code_bits(sdram_code_ranges, 0x40000);
    cache_code_bits = code_bits(cache_code_ranges, 0x1000);
}

void Machine::set_sdram_code_owners(const std::vector<CodeOwner>& owners, size_t functions) {
    sh2_fn_code_writes.assign(functions, 0);
    const uint32_t chunks = 0x40000u >> kCodeChunkShift;
    code_owner_at_.assign(chunks + 1, 0);
    code_owners_.clear();
    for (uint32_t k = 0; k < chunks; ++k) {
        code_owner_at_[k] = uint32_t(code_owners_.size());
        const uint32_t lo = k << kCodeChunkShift, hi = lo + (1u << kCodeChunkShift);
        for (const CodeOwner& o : owners)
            if (o.lo < hi && o.hi > lo && o.fn < functions) code_owners_.push_back(o);
    }
    code_owner_at_[chunks] = uint32_t(code_owners_.size());
}

// A write at SDRAM offset `off` changed a code byte: counts it for every
// function whose code it overlaps.
void Machine::sdram_code_written(uint32_t off, int size) {
    if (code_owner_at_.empty()) return;
    const uint32_t end = off + uint32_t(size);
    const uint32_t k0 = off >> kCodeChunkShift, k1 = (end - 1) >> kCodeChunkShift;
    for (uint32_t k = k0; k <= k1; ++k)
        for (uint32_t i = code_owner_at_[k]; i < code_owner_at_[k + 1]; ++i) {
            const CodeOwner& o = code_owners_[i];
            // Counted once even when a write spans two chunks of one range.
            if (off < o.hi && end > o.lo && (k == k0 || o.lo >= (k << kCodeChunkShift)))
                if (++sh2_fn_code_writes[o.fn] == 0) ++sdram_code_epoch;  // wrapped: check everything
        }
}

void Machine::remap_sh2() {
    for (int cpu = 0; cpu < 2; ++cpu) {
        sh2_ctx_[cpu] = Sh2BusCtx{this, cpu};
        sh2::Bus& b = sh2[cpu].bus;
        b.user = &sh2_ctx_[cpu];
        b.read8 = cb_r8; b.read16 = cb_r16; b.read32 = cb_r32;
        b.write8 = cb_w8; b.write16 = cb_w16; b.write32 = cb_w32;
        for (int i = 0; i < sh2::Bus::kPages; ++i) { b.rpage[i] = nullptr; b.wpage[i] = nullptr; }
        const uint32_t pg = 1u << sh2::Bus::kPageShift;
        // SDRAM 0x06000000-0x0603FFFF. Pages holding recompiled code keep the
        // slow write path so modifications can invalidate generated code.
        for (uint32_t off = 0; off < 0x40000; off += pg) {
            b.rpage[sh2::page_of(0x06000000 + off)] = sdram + off;
            bool watched = false;
            for (const auto& r : sdram_code_ranges)
                if (r.first < off + pg && r.second > off) watched = true;
            if (!watched) b.wpage[sh2::page_of(0x06000000 + off)] = sdram + off;
        }
        // Cartridge ROM 0x02000000-0x023FFFFF
        for (uint32_t off = 0; off < 0x400000; off += pg)
            b.rpage[sh2::page_of(0x02000000 + off)] = rom.data.data() + (off & (rom.data.size() - 1));
        // The cache data array (area 6), as sh2_read/sh2_write treat it;
        // granules holding recompiled code are written through sh2_write,
        // which notes changes to that code.
        uint8_t* cd = onchip[cpu].cache_data;
        b.cache = cd;
        const uint32_t gran = 1u << sh2::Bus::kCacheGranuleShift;
        for (uint32_t off = 0; off < 0x1000; off += gran)
            b.cache_w[off >> sh2::Bus::kCacheGranuleShift] = code_hit(cache_code_bits, off, int(gran)) ? nullptr : cd + off;
        b.code_writes = sh2_fn_code_writes.empty() ? nullptr : sh2_fn_code_writes.data();
    }
}

// ---------------------------------------------------------------------------
// Frame buffer
// ---------------------------------------------------------------------------
uint32_t Machine::fb_read(uint32_t off, int size) {
    off &= 0x1FFFF;
    const uint8_t* fb = mars.fb[mars.fb_display ^ 1];
    return be_read(fb + off, size);
}

void Machine::fb_write(uint32_t off, uint32_t v, int size, bool overwrite) {
    off &= 0x1FFFF;
    if (on_fb_write) on_fb_write(on_fb_write_user, off, v, size, overwrite);
    if (sprites && sprites->tracks_writes()) sprites->fb_write(*this, off, v, size, overwrite);
    uint8_t* fb = mars.fb[mars.fb_display ^ 1];
    if (wide_special) { fb_write_special(fb, off, v, size, overwrite); return; }
    if (!overwrite) { be_write(fb + off, v, size); return; }
    if (wide_active) { fb_write_wide(fb, off, v, size); return; }
    // Overwrite image: zero bytes are transparent (not written).
    for (int i = 0; i < size; ++i) {
        uint8_t b = uint8_t(v >> (8 * (size - 1 - i)));
        if (b) fb[(off + uint32_t(i)) & 0x1FFFF] = b;
    }
}

// Widescreen sprite writes (see patches.h): bytes outside the native columns
// of a 512-byte frame buffer line go to the host-side margin shadow.
void Machine::fb_write_wide(uint8_t* fb, uint32_t off, uint32_t v, int size) {
    uint8_t* shadow = fb_margin[mars.fb_display ^ 1];
    // The title card's sprites are drawn by the master SH-2 (card_exit.h):
    // a write by the slave or the 68K is never theirs.
    const int card_piece = sh2_slice_[0].running ? card_exit.current : 0;
    for (int i = 0; i < size; ++i) {
        uint8_t b = uint8_t(v >> (8 * (size - 1 - i)));
        if (!b) continue;
        uint32_t o = (off + uint32_t(i)) & 0x1FFFF;
        const int32_t rel = int32_t(o) - int32_t(patches::kFbLineBase);
        const int fline = rel >= 0 ? rel / int32_t(patches::kFbLineStride) : -1;
        const bool off_line = fline < 0 || fline >= kActiveLines;
        if (off_line || (uint32_t(rel) & (patches::kFbLineStride - 1)) >= uint32_t(kNativeWidth)) {
            shadow[o] = b;
            if (card_exit.running) card_exit::wrote(*this, o, card_piece);
        } else {
            fb[o] = b;
            if (card_exit.running && card_piece) card_exit::wrote_native(*this, o);
        }
    }
}

// The widened special stage (see patches.h): polygon pixels (everything but
// the overwrite image) are moved back by the shift its projection was given,
// and every byte outside the native columns of a line goes to the margin
// shadow.
bool Machine::fb_in_margin(uint32_t o) {
    const int32_t rel = int32_t(o) - int32_t(patches::kFbLineBase);
    const int fline = rel >= 0 ? rel / int32_t(patches::kFbLineStride) : -1;
    return fline < 0 || fline >= kActiveLines ||
           (uint32_t(rel) & (patches::kFbLineStride - 1)) >= uint32_t(kNativeWidth);
}

// A byte of one of the frame buffer's picture lines (line table entry y at
// 0x200 + 0x200 * y, 224 of them), as opposed to the header before them or
// the space after them.
bool Machine::fb_in_picture(uint32_t o) {
    return o >= patches::kFbLineBase && o < patches::kFbLineBase + patches::kFbLineStride * uint32_t(kActiveLines);
}

void Machine::fb_write_special(uint8_t* fb, uint32_t off, uint32_t v, int size, bool overwrite) {
    uint8_t* shadow = fb_margin[mars.fb_display ^ 1];
    for (int i = 0; i < size; ++i) {
        const uint8_t b = uint8_t(v >> (8 * (size - 1 - i)));
        if (overwrite && !b) continue;  // overwrite image: zero bytes are transparent
        const uint32_t raw = (off + uint32_t(i)) & 0x1FFFF;
        if (!fb_in_picture(raw)) {
            // Not a picture line: the line table, and the words the 68K and
            // the SH-2 pass each other there (the stage's result at $1FE,
            // issue #27). Written as the hardware would.
            fb[raw] = b;
            continue;
        }
        const uint32_t o = (raw - (overwrite ? 0u : uint32_t(special_shift))) & 0x1FFFF;
        (fb_in_margin(o) ? shadow : fb)[o] = b;
    }
}

// Clears the margin shadow around the frame buffer line starting at line_off
// (called when the game's auto fill clears that line).
void Machine::fb_margin_clear_line(uint32_t line_off, uint16_t fill) {
    uint8_t* shadow = fb_margin[mars.fb_display ^ 1];
    auto clear_margins = [&](uint32_t base) {
        for (int x = -patches::kMaxWideExtra; x < kNativeWidth + patches::kMaxWideExtra; ++x) {
            if (x == 0) x = kNativeWidth;
            uint32_t o = (base + uint32_t(x)) & 0x1FFFF;
            shadow[o] = uint8_t((o & 1) ? fill : fill >> 8);
            if (card_exit.running) card_exit::wrote(*this, o, 0);
        }
    };
    auto clear_full = [&](uint32_t base) {
        for (int x = -patches::kMaxWideExtra; x < kNativeWidth + patches::kMaxWideExtra; ++x) {
            uint32_t o = (base + uint32_t(x)) & 0x1FFFF;
            shadow[o] = uint8_t((o & 1) ? fill : fill >> 8);
            if (card_exit.running) card_exit::wrote(*this, o, 0);
        }
    };
    clear_margins(line_off);
    // The game only clears the active lines; the widescreen rows below the
    // last one live entirely in the shadow.
    const int fline = int((line_off - patches::kFbLineBase) / patches::kFbLineStride);
    if (fline == kActiveLines - 1)
        for (int k = 1; k <= patches::kMaxWideExtraBottom; ++k) clear_full(line_off + uint32_t(k) * patches::kFbLineStride);
}

// ---------------------------------------------------------------------------
// 32X VDP registers
// ---------------------------------------------------------------------------
uint32_t Machine::vdp32x_read(int who, uint32_t off) {
    switch (off & 0xE) {
    case 0x0: return 0x8000u | mars.bitmap_mode;  // bit15: 1 = NTSC
    case 0x2: return mars.screen_shift;
    case 0x4: return mars.fill_len;
    case 0x6: return mars.fill_addr;
    case 0x8: return mars.fill_data;
    case 0xA: {
        uint64_t now = who < 0 ? m68k_now_mclk() : sh2_now_mclk(who);
        int64_t pos = int64_t(now) - int64_t(line_start_mclk);
        bool vblank = line >= kActiveLines;
        bool hblank = pos >= 2600 || pos < 0;
        uint32_t v = mars.fb_display & 1;
        if (vblank) v |= 0x8000;
        if (hblank) v |= 0x4000;
        if (vblank || hblank || (mars.bitmap_mode & 3) == 0) v |= 0x2000;  // PEN
        return v;
    }
    default: return 0;
    }
}

int32_t Machine::sh2_read_stable_to(int cpu, uint32_t a, int size, int32_t at) const {
    // Only the 32X VDP registers, $4100-$41FF (mirrored every 16 bytes): reads
    // have no side effects, and only CPUs write them, so in one CPU's slice
    // nothing changes them but time, through the status word ($A): HBLK and
    // PEN follow the reader's own position in the line (vdp32x_read).
    // (Memory and the COMM ports, whose reads never change in a slice, are
    // recomp::sh2_pure_load's.)
    if ((a >> 29) > 1 || !sh2_slice_[cpu].running) return at;
    const uint32_t p = a & 0x1FFFFFFF;
    if (p < 0x4100 || p + uint32_t(size) > 0x4200) return at;
    // Only the status word's upper byte changes (the lower one holds FS).
    const bool status_high = (p & 0xF) == 0xA || (size == 4 && (p & 0xE) == 0x8);
    if (!status_high) return INT32_MIN;
    // The status word is a function of hblank alone within a slice (`line`,
    // the frame buffer and the bitmap mode stay as they are), and hblank
    // (pos >= 2600 || pos < 0) changes as pos passes 0 and then 2600.
    const SliceInfo& s = sh2_slice_[cpu];
    const uint64_t done = s.base + uint64_t(int64_t(s.budget) - at);  // SH-2 clock at `at`
    const int64_t pos = int64_t(done * 7 / 3) - int64_t(line_start_mclk);
    int64_t edge;
    if (pos < 0) edge = 0;
    else if (pos < 2600) edge = 2600;
    else return INT32_MIN;
    // The SH-2 clock x reaches the edge when x * 7 / 3 >= line_start + edge,
    // i.e. x >= ceil(3 * (line_start + edge) / 7); one before that is the
    // last clock with the value read at `at`.
    const uint64_t n = 3 * (line_start_mclk + uint64_t(edge));
    const uint64_t x_last = div_const<7>(n + 6) - 1;
    const int64_t c_last = int64_t(s.base) + int64_t(s.budget) - int64_t(x_last);
    return c_last < int64_t(INT32_MIN) ? INT32_MIN : int32_t(c_last);
}

void Machine::vdp32x_write(uint32_t off, uint32_t v, int size) {
    // Byte writes land in the addressed half of the word register.
    auto merge = [&](uint16_t& reg) {
        if (size == 1) {
            if (off & 1) reg = uint16_t((reg & 0xFF00) | (v & 0xFF));
            else reg = uint16_t((reg & 0x00FF) | ((v & 0xFF) << 8));
        } else {
            reg = uint16_t(v);
        }
    };
    switch (off & 0xE) {
    case 0x0: merge(mars.bitmap_mode); mars.bitmap_mode &= 0x00C3; break;
    case 0x2: merge(mars.screen_shift); mars.screen_shift &= 1; break;
    case 0x4: merge(mars.fill_len); mars.fill_len &= 0xFF; break;
    case 0x6: merge(mars.fill_addr); break;
    case 0x8: {
        merge(mars.fill_data);
        // Auto fill: (len+1) words starting at fill_addr, wrapping inside 256 words.
        uint8_t* fb = mars.fb[mars.fb_display ^ 1];
        uint32_t addr = mars.fill_addr;
        if (on_fb_fill) on_fb_fill(on_fb_write_user, addr, mars.fill_len + 1u, mars.fill_data);
        if (sprites && sprites->tracks_writes()) sprites->fb_fill(*this, addr, mars.fill_len + 1u, mars.fill_data);
        if (wide_special) {
            uint8_t* shadow = fb_margin[mars.fb_display ^ 1];
            if (patches::is_widened_clear(*this, addr, mars.fill_len + 1u, mars.fill_data)) {
                // The scene's clear (see patches.h): the whole widened line.
                const uint32_t line = (addr & 0xFF00) * 2u;
                for (int x = -patches::kMaxWideExtra; x < kNativeWidth + patches::kMaxWideExtra; ++x) {
                    const uint32_t o = (line + uint32_t(x)) & 0x1FFFF;
                    (fb_in_margin(o) ? shadow : fb)[o] = uint8_t((o & 1) ? mars.fill_data : mars.fill_data >> 8);
                }
                mars.fill_addr = uint16_t((addr & 0xFF00) | ((addr + mars.fill_len + 1u) & 0xFF));
                break;
            }
            // A polygon span: moved back by the projection's shift (even),
            // with the margins going to the shadow (see patches.h).
            for (uint32_t i = 0; i <= mars.fill_len; ++i) {
                const uint32_t raw = ((addr & 0xFFFF) * 2) & 0x1FFFF;
                const bool picture = fb_in_picture(raw);
                const uint32_t o = picture ? ((raw - uint32_t(special_shift)) & 0x1FFFF) : raw;
                uint8_t* dst = picture && fb_in_margin(o) ? shadow : fb;
                dst[o] = uint8_t(mars.fill_data >> 8);
                dst[o + 1] = uint8_t(mars.fill_data);
                addr = (addr & 0xFF00) | ((addr + 1) & 0xFF);
            }
            mars.fill_addr = uint16_t(addr);
            break;
        }
        if (!wide_active && !attract_wide) {
            // The same words as the loop below, as at most two runs: from
            // the start address to the end of its 256-word line, then from
            // the line's start (the address wraps inside the line).
            const uint32_t n = mars.fill_len + 1u, base = addr & 0xFF00, lo = addr & 0xFF;
            const uint32_t first = n < 256 - lo ? n : 256 - lo;
            const uint8_t hi8 = uint8_t(mars.fill_data >> 8), lo8 = uint8_t(mars.fill_data);
            auto run = [&](uint8_t* p, uint32_t words) {
                for (uint32_t i = 0; i < words; ++i, p += 2) { p[0] = hi8; p[1] = lo8; }
            };
            run(fb + (base | lo) * 2, first);
            run(fb + base * 2, n - first);
            mars.fill_addr = uint16_t(base | ((lo + n) & 0xFF));
            break;
        }
        for (uint32_t i = 0; i <= mars.fill_len; ++i) {
            uint32_t o = (addr & 0xFFFF) * 2;
            fb[o] = uint8_t(mars.fill_data >> 8);
            fb[o + 1] = uint8_t(mars.fill_data);
            if (((o - patches::kFbLineBase) & (patches::kFbLineStride - 1)) == 0 &&
                patches::fill_clears_margins(*this, o, mars.fill_len + 1u - i, mars.fill_data)) {
                fb_margin_clear_line(o, mars.fill_data);
                // The opening's margins are drawn into this picture (attract_wide.h).
                if (attract_wide) attract_wide::cleared(*this);
            }
            addr = (addr & 0xFF00) | ((addr + 1) & 0xFF);
        }
        mars.fill_addr = uint16_t(addr);
        break;
    }
    case 0xA: {
        uint16_t reg = mars.fb_select_req;
        merge(reg);
        mars.fb_select_req = reg & 1;
        if (line >= kActiveLines || (mars.bitmap_mode & 3) == 0) {
            // In V-blank (or display blanked) the swap happens immediately.
            if (mars.fb_display != mars.fb_select_req) {
                mars.fb_display = mars.fb_select_req;
                if (sprites) sprites->flipped(*this);
                card_exit::flipped(*this);
                intro_exit::flipped(*this);
            }
        }
        break;
    }
    default: break;
    }
}

// ---------------------------------------------------------------------------
// PWM
// ---------------------------------------------------------------------------
uint32_t Machine::pwm_read(uint32_t off) {
    switch (off & 0xE) {
    case 0x0: return pwm.ctrl;
    case 0x2: return pwm.cycle;
    case 0x4: return (pwm.count_l >= 3 ? 0x8000u : 0) | (pwm.count_l == 0 ? 0x4000u : 0);
    case 0x6: return (pwm.count_r >= 3 ? 0x8000u : 0) | (pwm.count_r == 0 ? 0x4000u : 0);
    case 0x8: {
        bool full = pwm.count_l >= 3 || pwm.count_r >= 3;
        bool empty = pwm.count_l == 0 && pwm.count_r == 0;
        return (full ? 0x8000u : 0) | (empty ? 0x4000u : 0);
    }
    default: return 0;
    }
}

void Machine::pwm_write(uint32_t off, uint32_t v) {
    auto push = [](uint16_t* f, int& n, uint16_t val) {
        if (n >= 3) { f[0] = f[1]; f[1] = f[2]; n = 2; }  // overwrite oldest when full
        f[n++] = val;
    };
    switch (off & 0xE) {
    case 0x0:
        pwm.ctrl = uint16_t(v & 0x0F8F);
        pwm.timer = ((pwm.ctrl >> 8) & 0xF) ? ((pwm.ctrl >> 8) & 0xF) : 16;
        break;
    case 0x2: pwm.cycle = uint16_t(v & 0x0FFF); break;
    case 0x4: push(pwm.fifo_l, pwm.count_l, uint16_t(v & 0xFFF)); break;
    case 0x6: push(pwm.fifo_r, pwm.count_r, uint16_t(v & 0xFFF)); break;
    case 0x8:
        push(pwm.fifo_l, pwm.count_l, uint16_t(v & 0xFFF));
        push(pwm.fifo_r, pwm.count_r, uint16_t(v & 0xFFF));
        break;
    default: break;
    }
}

void Machine::pwm_advance(uint32_t sh2_cycles) {
    if (pwm.cycle <= 1 || (pwm.ctrl & 0xF) == 0) return;
    const uint32_t period = uint32_t(pwm.cycle) - 1;
    pwm.accum += sh2_cycles;
    while (pwm.accum >= period) {
        pwm.accum -= period;
        auto pop = [](uint16_t* f, int& n, int16_t& out) {
            if (n) { out = int16_t(f[0]); f[0] = f[1]; f[1] = f[2]; --n; }
        };
        pop(pwm.fifo_l, pwm.count_l, pwm.out_l);
        pop(pwm.fifo_r, pwm.count_r, pwm.out_r);
        pwm.samples.push_back(pwm.out_l);
        pwm.samples.push_back(pwm.out_r);
        if (--pwm.timer <= 0) {
            pwm.timer = ((pwm.ctrl >> 8) & 0xF) ? ((pwm.ctrl >> 8) & 0xF) : 16;
            for (int c = 0; c < 2; ++c) { mars.irq_pending[c] |= 1; update_sh2_irq(c); }
            if (pwm.ctrl & 0x80) {  // RTP: DREQ1 to both SH-2 DMACs
                dma_try(0, 1, true);
                dma_try(1, 1, true);
            }
        }
    }
    if (pwm.samples.size() > 65536) pwm.samples.erase(pwm.samples.begin(), pwm.samples.begin() + 32768);
}

// ---------------------------------------------------------------------------
// 68K -> SH-2 DREQ FIFO
// ---------------------------------------------------------------------------
void Machine::fifo_push(uint16_t v) {
    if (!(mars.dreq_ctrl & 4)) return;  // 68S not set
    if (mars.fifo_count >= 8) { CHAOTIX_LOG_LIMITED(LogLevel::Warn, "32x", 8, "DREQ FIFO overflow"); return; }
    mars.fifo[(mars.fifo_rd + mars.fifo_count) & 7] = uint16_t(v);
    mars.fifo_count++;
    dreq_service();
}

void Machine::dreq_service() {
    // DREQ0 is asserted when at least 4 words are available.
    for (int guard = 0; guard < 8 && mars.fifo_count >= 4; ++guard) {
        int before = mars.fifo_count;
        dma_try(0, 0, true);
        if (mars.fifo_count == before) break;
    }
}

// ---------------------------------------------------------------------------
// 32X system registers
// ---------------------------------------------------------------------------
uint32_t Machine::mars_read(int who, uint32_t addr, int size) {
    uint32_t off;
    if (who < 0) {
        uint32_t x = addr - 0xA15100;
        if (x < 0x80) off = x;
        else if (x < 0x100) off = 0x100 + (x - 0x80);
        else off = 0x200 + (x - 0x100);
    } else {
        off = addr & 0x3FF;
    }
    if (size == 4) return (mars_read(who, addr, 2) << 16) | mars_read(who, addr + 2, 2);
    if (size == 1) {
        uint32_t w = mars_read(who, addr & ~1u, 2);
        return (addr & 1) ? (w & 0xFF) : (w >> 8);
    }
    off &= ~1u;
    if (off >= 0x200) return mars.pal[(off - 0x200) >> 1];
    if (off >= 0x100) return vdp32x_read(who, off);
    if (off >= 0x30 && off < 0x40) return pwm_read(off);
    if (off >= 0x20 && off < 0x30) return mars.comm[(off - 0x20) >> 1];
    switch (off) {
    case 0x00:
        if (who < 0) return (mars.adapter_ctrl & 0x8003) | 0x0080;  // REN=1
        return (mars.adapter_ctrl & 0x8000) | ((mars.adapter_ctrl & 1) << 9) | (mars.sh_int_mask[who] & 0x8F);
    case 0x02:
        if (who < 0) return mars.int_ctrl;
        return 0;
    case 0x04:
        if (who < 0) return mars.bank;
        return mars.hcount;
    case 0x06: {
        uint32_t v = mars.dreq_ctrl & 7;
        if (who < 0) { if (mars.fifo_count >= 8) v |= 0x80; }
        else { if (mars.fifo_count == 0) v |= 0x4000; if (mars.fifo_count >= 8) v |= 0x8000; }
        return v;
    }
    case 0x08: return (mars.dreq_src >> 16) & 0xFF;
    case 0x0A: return mars.dreq_src & 0xFFFE;
    case 0x0C: return (mars.dreq_dst >> 16) & 0xFF;
    case 0x0E: return mars.dreq_dst & 0xFFFF;
    case 0x10: return mars.dreq_len;
    case 0x12:
        if (who >= 0) {
            if (mars.fifo_count == 0) return 0;
            uint16_t v = mars.fifo[mars.fifo_rd];
            mars.fifo_rd = (mars.fifo_rd + 1) & 7;
            mars.fifo_count--;
            if (mars.dreq_words_left) {
                if (--mars.dreq_words_left == 0) mars.dreq_ctrl &= ~4;  // transfer complete: 68S clears
            }
            return v;
        }
        return 0;
    case 0x1A:
        if (who < 0) return mars.sega_tv;
        return 0;
    default: return 0;
    }
}

void Machine::mars_write(int who, uint32_t addr, uint32_t v, int size) {
    uint32_t off;
    if (who < 0) {
        uint32_t x = addr - 0xA15100;
        if (x < 0x80) off = x;
        else if (x < 0x100) off = 0x100 + (x - 0x80);
        else off = 0x200 + (x - 0x100);
    } else {
        off = addr & 0x3FF;
    }
    if (size == 4) {
        mars_write(who, addr, v >> 16, 2);
        mars_write(who, addr + 2, v & 0xFFFF, 2);
        return;
    }
    // Normalise byte writes into (word offset, merged word value, byte mask).
    const bool byte = size == 1;
    const bool lowbyte = byte && (off & 1);
    const uint32_t woff = off & ~1u;
    auto merge16 = [&](uint16_t old) -> uint16_t {
        if (!byte) return uint16_t(v);
        if (lowbyte) return uint16_t((old & 0xFF00) | (v & 0xFF));
        return uint16_t((old & 0x00FF) | ((v & 0xFF) << 8));
    };

    if (woff >= 0x200) {
        uint16_t& p = mars.pal[(woff - 0x200) >> 1];
        p = merge16(p);
        return;
    }
    if (woff >= 0x100) { vdp32x_write(off, v, size); return; }
    if (woff >= 0x30 && woff < 0x40) {
        uint16_t cur = uint16_t(pwm_read(woff));
        if (woff == 0x30) cur = pwm.ctrl;
        else if (woff == 0x32) cur = pwm.cycle;
        uint16_t nv = merge16(cur);
        if (who < 0 && woff == 0x30) nv = uint16_t((pwm.ctrl & 0x0F00) | (nv & 0x00FF));  // TM only from SH-2
        pwm_write(woff, nv);
        return;
    }
    if (woff >= 0x20 && woff < 0x30) {
        uint16_t& c = mars.comm[(woff - 0x20) >> 1];
        c = merge16(c);
        if (who < 0 && woff >= 0x28) {
            // The PWM notes the 68K passes on ($8F6EFA), kept for the music
            // player's keyboards (issue #102): the SH-2 takes them at once.
            const uint32_t at = (woff - 0x28) & ~1u;
            pwm_notes[at] = uint8_t(c >> 8);
            pwm_notes[at + 1] = uint8_t(c);
            ++pwm_note_writes;
            // A sample a file replaces: the host plays the file, and the
            // voice is given the game's silent sample, which stops what it
            // was playing as the note would have (audio/sample_mods.h).
            if (pwm_replacing && c && (size == 2 || (woff & 1))) {
                if (pwm_events.size() < 256) pwm_events.push_back({m68k_now_mclk(), uint8_t(at >> 1), c});
                if ((c & 0xFF) < pwm_replaced.size() && pwm_replaced[c & 0xFF])
                    c = uint16_t((c & 0xFF00) | audio::pwm::kSilence);
            }
        }
        return;
    }
    switch (woff) {
    case 0x00:
        if (who < 0) {
            uint16_t old = mars.adapter_ctrl;
            uint16_t nv = merge16(old);
            mars.adapter_ctrl = uint16_t(nv & 0x8003);
            if ((old ^ mars.adapter_ctrl) & 1) remap_m68k();
            if (!(old & 2) && (mars.adapter_ctrl & 2)) boot_hle_start_sh2();
        } else {
            uint16_t cur = uint16_t((mars.adapter_ctrl & 0x8000) | (mars.sh_int_mask[who] & 0x8F));
            uint16_t nv = merge16(cur);
            mars.adapter_ctrl = uint16_t((mars.adapter_ctrl & 0x7FFF) | (nv & 0x8000));
            mars.sh_int_mask[who] = nv & 0x8F;
            update_sh2_irq(who);
        }
        return;
    case 0x02:
        if (who < 0) {
            uint16_t nv = merge16(mars.int_ctrl);
            mars.int_ctrl = nv & 3;
            if (nv & 1) { mars.irq_pending[0] |= 2; update_sh2_irq(0); }
            if (nv & 2) { mars.irq_pending[1] |= 2; update_sh2_irq(1); }
        }
        return;
    case 0x04:
        if (who < 0) { mars.bank = merge16(mars.bank) & 3; remap_m68k(); }
        else mars.hcount = merge16(mars.hcount) & 0xFF;
        return;
    case 0x06:
        if (who < 0) {
            uint16_t nv = merge16(mars.dreq_ctrl);
            uint16_t old = mars.dreq_ctrl;
            mars.dreq_ctrl = nv & 7;
            if (!(old & 4) && (nv & 4)) {  // 68S set: start a DREQ transfer
                mars.fifo_count = 0;
                mars.fifo_rd = 0;
                mars.dreq_words_left = mars.dreq_len;
            }
        }
        return;
    case 0x08: if (who < 0) mars.dreq_src = (mars.dreq_src & 0xFFFF) | (uint32_t(merge16(uint16_t(mars.dreq_src >> 16)) & 0xFF) << 16); return;
    case 0x0A: if (who < 0) mars.dreq_src = (mars.dreq_src & 0xFF0000) | (merge16(uint16_t(mars.dreq_src)) & 0xFFFE); return;
    case 0x0C: if (who < 0) mars.dreq_dst = (mars.dreq_dst & 0xFFFF) | (uint32_t(merge16(uint16_t(mars.dreq_dst >> 16)) & 0xFF) << 16); return;
    case 0x0E: if (who < 0) mars.dreq_dst = (mars.dreq_dst & 0xFF0000) | merge16(uint16_t(mars.dreq_dst)); return;
    case 0x10: if (who < 0) mars.dreq_len = merge16(mars.dreq_len) & 0xFFFC; return;
    case 0x12: if (who < 0) fifo_push(merge16(0)); return;
    case 0x14: if (who >= 0) { mars.irq_pending[who] &= ~0x10; update_sh2_irq(who); } return;
    case 0x16: if (who >= 0) { mars.irq_pending[who] &= ~0x08; update_sh2_irq(who); } return;
    case 0x18: if (who >= 0) { mars.irq_pending[who] &= ~0x04; update_sh2_irq(who); } return;
    case 0x1A:
        if (who < 0) mars.sega_tv = merge16(mars.sega_tv) & 1;
        else { mars.irq_pending[who] &= ~0x02; mars.int_ctrl &= ~(1u << who); update_sh2_irq(who); }
        return;
    case 0x1C: if (who >= 0) { mars.irq_pending[who] &= ~0x01; update_sh2_irq(who); } return;
    default:
        CHAOTIX_LOG_LIMITED(LogLevel::Debug, "32x", 16, "unhandled reg write %s off %03X = %04X", who < 0 ? "68K" : "SH2", off, v);
        return;
    }
}

// ---------------------------------------------------------------------------
// SH-2 bus
// ---------------------------------------------------------------------------
uint32_t Machine::sh2_read(int cpu, uint32_t a, int size) {
    const uint32_t area = a >> 29;
    if (area <= 1) {
        uint32_t p = a & 0x1FFFFFFF;
        if (p < 0x4000) return be_read(bios_stub + p, size);
        if (p < 0x4400) return mars_read(cpu, 0x4000 + (p & 0x3FF), size);
        if (p >= 0x02000000 && p < 0x04000000) return be_read(rom.data.data() + (p & 0x3FFFFF & (rom.data.size() - 1)), size);
        if (p >= 0x04000000 && p < 0x06000000) return fb_read(p & 0x1FFFF, size);
        if (p >= 0x06000000 && p < 0x08000000) return be_read(sdram + (p & 0x3FFFF), size);
        CHAOTIX_LOG_LIMITED(LogLevel::Debug, "sh2", 32, "SH2%c unmapped read%d %08X", cpu ? 'S' : 'M', size * 8, a);
        return 0;
    }
    if (area == 6) return be_read(onchip[cpu].cache_data + (a & 0xFFF), size);
    if (a >= 0xFFFFFE00) return onchip_read(cpu, a, size);
    if (area == 3) return 0;  // cache address array
    CHAOTIX_LOG_LIMITED(LogLevel::Debug, "sh2", 32, "SH2%c unmapped read%d %08X", cpu ? 'S' : 'M', size * 8, a);
    return 0;
}

void Machine::sh2_write(int cpu, uint32_t a, uint32_t v, int size) {
    const uint32_t area = a >> 29;
    if (area <= 1) {
        uint32_t p = a & 0x1FFFFFFF;
        if (p >= 0x4000 && p < 0x4400) { mars_write(cpu, 0x4000 + (p & 0x3FF), v, size); return; }
        if (p >= 0x04000000 && p < 0x06000000) { fb_write(p & 0x1FFFF, v, size, (p & 0x20000) != 0); return; }
        if (p >= 0x06000000 && p < 0x08000000) {
            uint32_t off = p & 0x3FFFF;
            if (code_hit(sdram_code_bits, off, size) && changes(sdram + off, v, size)) sdram_code_written(off, size);
            be_write(sdram + off, v, size);
            return;
        }
        CHAOTIX_LOG_LIMITED(LogLevel::Debug, "sh2", 32, "SH2%c unmapped write%d %08X=%X", cpu ? 'S' : 'M', size * 8, a, v);
        return;
    }
    if (area == 2) return;  // cache purge
    if (area == 3) return;  // cache address array
    if (area == 6) {
        uint32_t off = a & 0xFFF;
        uint8_t* q = onchip[cpu].cache_data + off;
        if (code_hit(cache_code_bits, off, size) && changes(q, v, size)) ++cache_code_epoch[cpu];
        be_write(q, v, size);
        return;
    }
    if (a >= 0xFFFFFE00) { onchip_write(cpu, a, v, size); return; }
    if ((a & 0xFFFF0000) == 0xFFFF0000) return;  // SDRAM mode register setup
    CHAOTIX_LOG_LIMITED(LogLevel::Debug, "sh2", 32, "SH2%c unmapped write%d %08X=%X", cpu ? 'S' : 'M', size * 8, a, v);
}

} // namespace chaotix
