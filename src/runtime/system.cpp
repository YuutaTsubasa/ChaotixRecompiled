#include "system.h"
#include "log.h"
#include "cpu/m68k/m68k_interp.h"
#include "runtime/patches.h"
#include "runtime/attract_wide.h"
#include "runtime/chaos_forms.h"
#include "runtime/divide.h"
#include "audio/gain_ramp.h"
#include "cpu/sh2/sh2_interp.h"
#include "runtime/sprite_record.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>

namespace chaotix {

namespace {

// Scoped wall-clock timer that only measures when profiling is enabled.
struct ProfScope {
    uint64_t* slot;
    std::chrono::steady_clock::time_point t0;
    ProfScope(bool on, uint64_t* s) : slot(on ? s : nullptr) { if (slot) t0 = std::chrono::steady_clock::now(); }
    ~ProfScope() {
        if (slot) *slot += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
    }
};

void m68k_irq_ack(void* user, int level) {
    Machine* m = static_cast<Machine*>(user);
    if (level == 6) m->vdp.vint_pending = false;
    else if (level == 4) m->vdp.hint_pending = false;
    m->update_m68k_irq();
}

uint16_t vdp_dma_read(void* user, uint32_t addr) {
    return uint16_t(static_cast<Machine*>(user)->m68k_read16(addr));
}

uint8_t z80_rd(void* u, uint16_t a) { return static_cast<Machine*>(u)->z80_bus_read(a); }
void z80_wr(void* u, uint16_t a, uint8_t v) { static_cast<Machine*>(u)->z80_bus_write(a, v); }
uint8_t z80_in(void*, uint16_t) { return 0xFF; }
void z80_out(void*, uint16_t, uint8_t) {}

} // namespace

Machine::Machine() {
    std::memset(sram, 0xFF, sizeof sram);
    exec.m68k_block = m68k::interp_block;
    exec.sh2_block = sh2::interp_block;
    std::memset(framebuffer, 0, sizeof framebuffer);
    // reset() clears these too, but tooling and tests read a Machine that was
    // never reset; heap memory reused from an earlier Machine is not zero.
    std::memset(wram, 0, sizeof wram);
    std::memset(sdram, 0, sizeof sdram);
    std::memset(zram, 0, sizeof zram);
}

Machine::~Machine() = default;

bool Machine::load_rom(const std::string& path, std::string* err) {
    Rom r;
    if (!r.load(path, err)) return false;
    load_rom(std::move(r));
    return true;
}

void Machine::load_rom(Rom&& r) {
    rom = std::move(r);
    if (rom.version == RomVersion::Unknown)
        LOGW("rom", "unrecognised ROM (sha1 %s); continuing, but behaviour is unverified", rom.sha1.c_str());
    else
        LOGI("rom", "%s (sha1 %s)", rom_version_name(rom.version), rom.sha1.c_str());
}

void Machine::reset() {
    std::memset(wram, 0, sizeof wram);
    std::memset(sdram, 0, sizeof sdram);
    std::memset(zram, 0, sizeof zram);
    std::memset(fb_margin, 0, sizeof fb_margin);
    // The 32X boot ROMs are not used (boot is high-level emulated). The SH-2
    // BIOS area reads as an infinite loop in case anything jumps there.
    for (size_t i = 0; i < sizeof bios_stub; i += 4) {
        bios_stub[i] = 0xAF; bios_stub[i + 1] = 0xFE;  // bra $
        bios_stub[i + 2] = 0x00; bios_stub[i + 3] = 0x09;  // nop
    }
    vdp.reset();
    vdp.host.user = this;
    vdp.host.dma_read16 = vdp_dma_read;
    mars.~Mars();
    new (&mars) Mars{};
    pwm.ctrl = pwm.cycle = 0;
    pwm.count_l = pwm.count_r = 0;
    pwm.timer = 16;
    pwm.accum = 0;
    pwm.out_l = pwm.out_r = 0;
    pwm.samples.clear();
    for (auto& o : onchip) o = Sh2OnChip{};
    z80_busreq = 0;
    z80_reset = 1;
    z80_bank = 0;
    z80.bus = z80::Bus{this, z80_rd, z80_wr, z80_in, z80_out};
    z80::reset(&z80);
    z80_clock = 0;
    ym.reset();
    psg.reset();
    audio_out.clear();
    audio_pos = 0;
    psg_frac = 0;
    dc_x[0] = dc_x[1] = dc_y[0] = dc_y[1] = 0;
    sram_ctrl = 0;  // SRAM contents persist across resets (battery backed)
    std::memset(io_ctrl, 0, sizeof io_ctrl);
    std::memset(io_data, 0x7F, sizeof io_data);
    pad_th_count[0] = pad_th_count[1] = 0;

    mclk = 0;
    m68k_clock = 0;
    sh2_clock[0] = sh2_clock[1] = 0;
    line = 0;
    line_start_mclk = 0;
    frame_count = 0;
    boot_hle_done = false;
    stats = FrameStats{};

    m68k.irq_ack = m68k_irq_ack;
    m68k.irq_user = this;
    remap_m68k();
    patches::install(*this);
    m68k::reset(&m68k);
    for (int c = 0; c < 2; ++c) {
        sh2[c] = sh2::State{};
        sh2[c].id = uint8_t(c);
    }
    remap_sh2();
    update_m68k_irq();
}

// ---------------------------------------------------------------------------
// Interrupts
// ---------------------------------------------------------------------------
void Machine::update_m68k_irq() {
    int lvl = 0;
    if (vdp.vint_pending && vdp.vint_enabled()) lvl = 6;
    else if (vdp.hint_pending && vdp.hint_enabled()) lvl = 4;
    m68k.irq_level = uint8_t(lvl);
}

void Machine::update_sh2_irq(int cpu) {
    int lvl = 0, vec = 0;
    const uint8_t pend = mars.irq_pending[cpu];
    const uint8_t en = uint8_t((pend & (mars.sh_int_mask[cpu] & 0x0F)) | (pend & 0x10));
    if (en & 0x10) lvl = 14;
    else if (en & 0x08) lvl = 12;
    else if (en & 0x04) lvl = 10;
    else if (en & 0x02) lvl = 8;
    else if (en & 0x01) lvl = 6;
    if (lvl) vec = 64 + lvl / 2;

    const Sh2OnChip& o = onchip[cpu];
    auto cand = [&](int l, int v) { if (l > lvl) { lvl = l; vec = v; } };
    if ((o.dvcr & 3) == 3) cand((o.ipra >> 12) & 15, o.vcrdiv & 0x7F);
    for (int ch = 0; ch < 2; ++ch)
        if ((o.dma[ch].chcr & 6) == 6) cand((o.ipra >> 8) & 15, int(o.dma[ch].vcr & 0x7F));
    if ((o.wtcsr & 0xA0) == 0xA0 && !(o.wtcsr & 0x40)) cand((o.ipra >> 4) & 15, (o.vcrwdt >> 8) & 0x7F);
    const int frt_lvl = (o.iprb >> 8) & 15;
    if ((o.ftcsr & 0x80) && (o.tier & 0x80)) cand(frt_lvl, (o.vcrc >> 8) & 0x7F);
    if (((o.ftcsr & 0x08) && (o.tier & 0x08)) || ((o.ftcsr & 0x04) && (o.tier & 0x04))) cand(frt_lvl, o.vcrc & 0x7F);
    if ((o.ftcsr & 0x02) && (o.tier & 0x02)) cand(frt_lvl, (o.vcrd >> 8) & 0x7F);

    sh2[cpu].irq_level = uint8_t(lvl);
    sh2[cpu].irq_vector = uint8_t(vec);
}

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------
uint64_t Machine::m68k_now_mclk() const {
    uint64_t c = m68k_clock;
    if (m68k_slice_.running) c = m68k_slice_.base + uint64_t(int64_t(m68k_slice_.budget) - m68k.cycles);
    return c * 7;
}

uint64_t Machine::sh2_now_mclk(int cpu) const {
    uint64_t c = sh2_clock[cpu];
    if (sh2_slice_[cpu].running) c = sh2_slice_[cpu].base + uint64_t(int64_t(sh2_slice_[cpu].budget) - sh2[cpu].cycles);
    return c * 7 / 3;
}

int Machine::hpos_mclk() const {
    int64_t p = int64_t(m68k_now_mclk()) - int64_t(line_start_mclk);
    if (p < 0) p = 0;
    if (p >= kMclkPerLine) p = kMclkPerLine - 1;
    return int(p);
}

// ---------------------------------------------------------------------------
// Boot HLE: replaces the three 32X boot ROMs.
// ---------------------------------------------------------------------------
void Machine::boot_hle_start_sh2() {
    const MarsHeader& h = rom.mars;
    LOGI("boot", "SH-2 reset released: copying %u bytes ROM %06X -> SDRAM %06X; M=%08X S=%08X",
         h.size, h.source, h.dest, h.master_entry, h.slave_entry);
    for (uint32_t i = 0; i < h.size; ++i)
        sdram[(h.dest + i) & 0x3FFFF] = rom.data[(h.source + i) & (rom.data.size() - 1)];

    const uint32_t entry[2] = {h.master_entry, h.slave_entry};
    const uint32_t vbr[2] = {h.master_vbr, h.slave_vbr};
    for (int c = 0; c < 2; ++c) {
        sh2::State& s = sh2[c];
        uint32_t sp = sh2::rd32(&s, vbr[c] + 4);  // reset SP from the game's vector table
        sh2::reset(&s, entry[c], sp, vbr[c]);
        sh2_slice_[c] = SliceInfo{};
        sh2_clock[c] = m68k_clock * 3;
    }
    // Hand-shake values the real boot ROMs leave in the communication ports.
    mars.comm[0] = 0x4D5F; mars.comm[1] = 0x4F4B;  // "M_OK"
    mars.comm[2] = 0x535F; mars.comm[3] = 0x4F4B;  // "S_OK"
    uint16_t sum = rom.compute_checksum();
    if (sum != rom.header_checksum)
        LOGW("boot", "ROM checksum %04X does not match header %04X", sum, rom.header_checksum);
    mars.comm[4] = sum;  // master BIOS reports the cartridge checksum in COMM8
    boot_hle_done = true;
}

// ---------------------------------------------------------------------------
// Scheduler
// ---------------------------------------------------------------------------
void Machine::run_slice(uint64_t end_mclk) {
    // 68000
    {
        ProfScope ps(profile, &stats.prof_ns[PROF_M68K]);
        uint64_t target = div_const<7>(end_mclk);
        if (target > m68k_clock) {
            int32_t budget = int32_t(target - m68k_clock);
            m68k.cycles = budget;
            m68k_slice_ = SliceInfo{true, m68k_clock, budget};
            while (m68k.cycles > 0) {
                m68k::check_irq(&m68k);
                if (m68k.stopped) { m68k.cycles = 0; break; }
                if (on_block) on_block(0, m68k.pc);
                exec.m68k_block(&m68k);
            }
            m68k_slice_.running = false;
            uint64_t done = uint64_t(int64_t(budget) - m68k.cycles);
            m68k_clock += done;
            stats.m68k_cycles += done;
        }
    }
    // Z80 (sound CPU), unless held in reset or its bus is taken by the 68K.
    // The 68K's writes to BUSREQ and RESET in this slice already ran it up
    // to their time (z80_sync).
    {
        ProfScope ps(profile, &stats.prof_ns[PROF_Z80]);
        z80_sync(end_mclk);
    }
    // SH-2 master then slave (only after the 68K releases them from reset)
    const uint64_t sh_target = div_const<7>(end_mclk * 3);
    for (int c = 0; c < 2; ++c) {
        if (!boot_hle_done || !(mars.adapter_ctrl & 2)) { sh2_clock[c] = sh_target; continue; }
        if (sh_target <= sh2_clock[c]) continue;
        ProfScope ps(profile, &stats.prof_ns[c ? PROF_SSH2 : PROF_MSH2]);
        sh2::State& s = sh2[c];
        int32_t budget = int32_t(sh_target - sh2_clock[c]);
        s.cycles = budget;
        sh2_slice_[c] = SliceInfo{true, sh2_clock[c], budget};
        while (s.cycles > 0) {
            sh2::check_irq(&s);
            if (s.sleeping) { s.cycles = 0; break; }
            if (on_block) on_block(1 + c, s.pc);
            exec.sh2_block(&s);
        }
        sh2_slice_[c].running = false;
        uint64_t done = uint64_t(int64_t(budget) - s.cycles);
        sh2_clock[c] += done;
        (c ? stats.ssh2_cycles : stats.msh2_cycles) += done;
        onchip_advance(c, uint32_t(done));
    }
    uint64_t start = mclk;
    mclk = end_mclk;
    ProfScope ps(profile, &stats.prof_ns[PROF_AUDIO]);
    if (boot_hle_done) pwm_advance(uint32_t(sh_target - div_const<7>(start * 3)));
    audio_advance(end_mclk);
}

void Machine::z80_sync(uint64_t now_mclk) {
    const uint64_t target = now_mclk / 15;
    if (target <= z80_clock) return;
    const int32_t budget = int32_t(target - z80_clock);
    // Advanced first: a Z80 write through its bank window that reaches
    // BUSREQ or RESET syncs again, and must find nothing left to run.
    z80_clock = target;
    if (!z80_reset && !z80_busreq) z80::run(&z80, budget);
}

void Machine::z80_catch_up() {
    // Up to the 68K's time, but not past this line: the 68K may have run
    // ahead of its slice, and the Z80's interrupt line changes at line starts.
    z80_sync(std::min<uint64_t>(m68k_now_mclk(), line_start_mclk + kMclkPerLine));
}

void Machine::set_z80_busreq(bool requested) {
    z80_catch_up();
    z80_busreq = requested ? 1 : 0;
}

void Machine::audio_advance(uint64_t end_mclk) {
    const uint64_t target = div_const<kMclkPerAudioSample>(end_mclk);
    if (target <= audio_pos) return;
    const int n = int(target - audio_pos);
    audio_pos = target;
    if (!audio_enabled) { ym.tick_timers(n); return; }
    size_t base = audio_out.size();
    ym.generate(n, audio_out);
    // The three sources are mixed at PicoDrive's levels (docs/AUDIO_MIX.md):
    // an FM channel reaches +-8191, a PSG tone +-2304, and PWM the full
    // +-32768; the sum is then taken down by 1/8 before it is clipped.
    // PWM: 12-bit pulse widths centred on cycle/2; LMD/RMD route the FIFOs.
    // A width past the cycle is a pulse that never ends: full scale.
    auto pwm_level = [&](int sel) -> int32_t {
        if (pwm.cycle <= 1) return 0;
        int32_t v = sel == 1 ? pwm.out_l : sel == 2 ? pwm.out_r : int32_t(pwm.cycle / 2);
        v = std::min(v, int32_t(pwm.cycle));
        return (v - int32_t(pwm.cycle / 2)) * 65536 / int32_t(pwm.cycle);
    };
    // Confirmed stereo routes: 0x05 keeps L/R independent; 0x0a swaps them.
    // Preserve other modes pending hardware verification: reference emulators
    // disagree on the single-source routing (see docs/AUDIO_PWM.md).
    const int route = pwm.ctrl & 0x0f;
    const int right_source = route == 0x05 ? 2 : route == 0x0a ? 1 : (pwm.ctrl >> 2) & 3;
    const int32_t pwm_in[2] = {pwm_level(pwm.ctrl & 3), pwm_level(right_source)};
    for (int i = 0; i < n; ++i) {
        psg_frac += kMclkPerAudioSample;
        int clocks = psg_frac / 15;
        psg_frac -= clocks * 15;
        // Ym2612::generate gives a channel +-3072 (its 9-bit DAC x 12) and
        // Sn76489::run a tone +-4096: scaled here to the levels above.
        int32_t p = psg.run(clocks) * 9 / 16;
        const float pg = audio::ease_gain(pwm_gain_now, pwm_gain);
        for (int ch = 0; ch < 2; ++ch) {
            // One-pole DC blocker (~17 Hz corner at 53 kHz).
            float x = (float(audio_out[base + size_t(i) * 2 + size_t(ch)] * 8 / 3 + p) + float(pwm_in[ch]) * pg) * 0.875f;
            float y = x - dc_x[ch] + 0.998f * dc_y[ch];
            dc_x[ch] = x;
            dc_y[ch] = y;
            audio_out[base + size_t(i) * 2 + size_t(ch)] = int16_t(std::clamp(int32_t(y), -32768, 32767));
        }
    }
    if (audio_out.size() > 1 << 20) audio_out.erase(audio_out.begin(), audio_out.begin() + (1 << 19));
}

void Machine::start_line() {
    vdp.on_line_start(line, kActiveLines);
    z80.irq_line = line == kActiveLines ? 1 : 0;  // Z80 /INT for one line at V-blank
    if (line == kActiveLines) {
        // V-blank start: 32X frame buffer swap and V interrupt.
        if (mars.fb_display != mars.fb_select_req) {
            mars.fb_display = mars.fb_select_req;
            if (sprites) sprites->flipped(*this);
            card_exit::flipped(*this);
            intro_exit::flipped(*this);
        }
        for (int c = 0; c < 2; ++c) mars.irq_pending[c] |= 0x08;
    }
    // 32X H interrupt every (HCOUNT + 1) lines.
    if (line == 0) mars.hcount_counter = mars.hcount;
    else if (--mars.hcount_counter < 0) {
        mars.hcount_counter = mars.hcount;
        for (int c = 0; c < 2; ++c)
            if (line < kActiveLines || (mars.sh_int_mask[c] & 0x80)) mars.irq_pending[c] |= 0x04;
    }
    update_m68k_irq();
    update_sh2_irq(0);
    update_sh2_irq(1);
}

// Renders one scanline of the emulated display into output row dst_row.
// src_line may be outside the active area: widescreen adds rows above and
// below, which the VDP renderer produces from the same plane data.
void Machine::render_output_line(int src_line, int dst_row) {
    const int extra = std::clamp(wide_extra, 0, patches::kMaxWideExtra);
    const int n = vdp.width() + 2 * extra;
    uint32_t md[Vdp::kMaxWidth];
    uint8_t bg[Vdp::kMaxWidth];
    // The bonus stage, the results screen and the final boss use the whole
    // screen.
    const patches::PolyScene scene = patches::PolyScene(poly_scene);
    // The way into the stage is framed like the stage (issue #91).
    const bool stage = special_entry || (wide_special && scene != patches::PolyScene::Bonus &&
                                         scene != patches::PolyScene::Results && scene != patches::PolyScene::Boss);
    vdp.hidden_frame_tile = stage ? patches::kSpecialFrameTile : 0xFFFF;
    vdp.radial_lut = radial_lut;
    vdp.radial_len = radial_len;
    vdp.radial_cx2 = kNativeWidth;
    vdp.radial_cy2 = kActiveLines;
    vdp.alt_cram = wide_active && lobby_alt ? lobby_cram : nullptr;
    vdp.alt_x0 = lobby_alt_x0;
    vdp.alt_x1 = lobby_alt_x1;
    // The final boss's picture in plane A, worked out once a frame.
    if (!wide_special || scene != patches::PolyScene::Boss) vdp.plane_a_hide_n = 0;
    else if (src_line == 0) patches::boss_plane_a_margins(vdp, extra);
    // A widened level's margins (black where nothing is there to show).
    const patches::MarginCut level_cut =
        extra && wide_active && !wide_special ? patches::margin_cut(*this, extra, src_line) : patches::MarginCut{};
    // A room one screen wide (patches::kRoomFloorY).
    const bool room = extra && wide_active && !wide_special && room_on;
    vdp.room_left = room && lobby_room_left;
    vdp.room_right = room && lobby_room_right;
    vdp.room_floor_line = room_floor_line;
    vdp.room_ext_n = room ? std::min(room_pillar_n, Vdp::kRoomExtMax) : 0;
    for (int i = 0; i < vdp.room_ext_n; ++i) {
        vdp.room_ext_x0[i] = room_pillar_x0[i], vdp.room_ext_x1[i] = room_pillar_x1[i];
        vdp.room_ext_mirror[i] = room_pillar_mirror[i] == patches::kNoMirror ? Vdp::kNoMirror : room_pillar_mirror[i];
        vdp.room_ext_src[i] = room_pillar_src[i], vdp.room_ext_period[i] = room_pillar_period[i];
    }
    // Left of the lobby's origin, plane B only (patches::MarginCut).
    if (level_cut.backdrop > level_cut.left) {
        vdp.plane_a_hide_n = 1;
        vdp.plane_a_hide_x0[0] = -extra;
        vdp.plane_a_hide_x1[0] = level_cut.backdrop - extra;
    }
    vdp.shown_extra = wide_active ? extra : 0;
    vdp.shown_extra_bottom =
        wide_active && !wide_special ? std::clamp(wide_extra_bottom, 0, patches::kMaxWideExtraBottom) : 0;
    uint8_t top[Vdp::kMaxWidth];
    const bool indexed = vdp.render_line_indexed(src_line, top, md, bg, extra);
    const uint32_t* cram_rgb = vdp.palette_rgb();
    uint32_t* row = framebuffer + dst_row * kScreenWidth;
    // Merge: render_line32x marks 32X pixels that should be shown with
    // alpha 0xFE; 0xFD means "only where the MD pixel is the backdrop".
    // With the Mega Drive line as CRAM indices (bit 6 for the backdrop) as
    // wide as the 32X's, render_line32x merges each pixel as it goes.
    // DATA LOAD, TRAINING, PLAY STYLE and PLAYER SELECT (issue #135): the 32X
    // backdrop is tiled, so it goes on into the margins.
    if (src_line == 0) menu_tiled = extra && wide_enabled && patches::menu_margins(*this) && patches::menu_backdrop_tiled(*this);
    const bool menu = menu_tiled && extra && !wide_active && !wide_special && !stage;
    const bool merged = indexed && debug_layer == 0 && n == kNativeWidth + 2 * extra && !menu;
    // The opening's margins (issue #180) come from the shadow as a level's.
    const bool wide_src = wide_active || (extra && attract_wide::shown(*this));
    render_line32x(src_line, row, extra, wide_src, merged ? top : nullptr, cram_rgb,
                   menu ? patches::kMenuTile : 0);
    if (menu) {
        // Their Mega Drive planes are 512 px wide, and a banner running off
        // one side of the screen comes round again on the other. In the
        // margins the planes are shown only where they carry on from the
        // screen's edge without a gap on the line (the banner going on past
        // the edge); anything else there is the backdrop.
        const uint8_t bd = uint8_t(vdp.reg[7] & 0x3F);
        auto shows = [&](int x) { return indexed ? !(top[x] & 0x40) : bg[x] == 0; };
        auto clear = [&](int x) {
            if (indexed) top[x] = uint8_t(0x40 | bd);
            else {
                bg[x] = 1;
                md[x] = Vdp::cram_to_rgb(vdp.cram[bd]);
            }
        };
        bool on = shows(extra);
        for (int x = extra - 1; x >= 0; --x) {
            on = on && shows(x);
            if (!on) clear(x);
        }
        on = shows(extra + kNativeWidth - 1);
        for (int x = extra + kNativeWidth; x < n; ++x) {
            on = on && shows(x);
            if (!on) clear(x);
        }
    }
    if (merged) {
        // Done.
    } else if (indexed && debug_layer == 0) {
        for (int x = 0; x < n; ++x) {
            const uint32_t p = row[x], a = p >> 24, t = top[x];
            const bool show32x = a == 0xFE || (a == 0xFD && (t & 0x40));
            row[x] = show32x ? (p | 0xFF000000u) : cram_rgb[t & 0x3F];
        }
    } else if (debug_layer == 0) {
        for (int x = 0; x < n; ++x) {
            const uint32_t p = row[x], a = p >> 24;
            const bool show32x = a == 0xFE || (a == 0xFD && bg[x] != 0);
            row[x] = show32x ? (p | 0xFF000000u) : md[x];
        }
    } else for (int x = 0; x < n; ++x) {
        if (indexed) {
            md[x] = cram_rgb[top[x] & 0x3F];
            bg[x] = uint8_t(top[x] >> 6);
        }
        uint32_t p = row[x];
        bool show32x = (p >> 24) == 0xFE;
        bool mdbg = bg[x] != 0;
        if (show32x || ((p >> 24) == 0xFD && mdbg)) row[x] = 0xFF000000u | (p & 0xFFFFFF);
        else row[x] = md[x];
        // Debugging: one layer alone, the other shown as magenta.
        if (debug_layer == 1) row[x] = md[x];
        else if (debug_layer == 2 && !(show32x || ((p >> 24) == 0xFD && mdbg))) row[x] = 0xFFFF00FFu;
    }
    if (room) {
        // Beside a room: its planes alone, nothing of the 32X, and black below
        // the floor row but for the pillars carried down (patches::kRoomFloorY).
        auto beside = [&](int x) {
            row[x] = vdp.room_black[x] ? 0xFF000000u : 0xFF000000u | (indexed ? cram_rgb[top[x] & 0x3F] : md[x]);
        };
        if (vdp.room_left) for (int x = 0; x < extra; ++x) beside(x);
        if (vdp.room_right) for (int x = n - extra; x < n; ++x) beside(x);
    }
    if (extra) {
        // Scenes without widescreen support: black side bars. In a level,
        // black out margin columns outside the level's camera range. The
        // title shows its horizon in them (patches::title_margins).
        patches::MarginCut cut{extra, extra};
        // The special stage's frame: black above and below its rectangle.
        if (wide_special && !stage) cut = patches::MarginCut{};
        else if (stage) cut = src_line < patches::kSpecialRect[2] || src_line > patches::kSpecialRect[3]
                                    ? patches::MarginCut{extra, extra} : patches::MarginCut{};
        else if (wide_active) cut = level_cut;
        // The title's horizon (issue #77): the game draws it wider than the
        // screen, so its margins are shown as they are.
        else if (wide_enabled && patches::title_margins(*this)) cut = patches::MarginCut{};
        // The SEGA logo's zoom (issue #180): its margins are the shadow's,
        // black where the logo is not (the Mega Drive layer is black there).
        else if (attract_wide::shown(*this)) cut = patches::MarginCut{};
        else if (menu) cut = patches::MarginCut{};
        for (int x = 0; x < cut.left; ++x) row[x] = 0xFF000000u;
        for (int x = 0; x < cut.right; ++x) row[n - 1 - x] = 0xFF000000u;
    }
}

void Machine::end_line() {
    ProfScope ps(profile, &stats.prof_ns[PROF_VIDEO]);
    if (line >= kActiveLines) return;
    render_output_line(line, line);
    if (line != kActiveLines - 1) return;
    // Widescreen rows below the active area, rendered with the state at the
    // bottom of the frame.
    const int eb = std::clamp(wide_extra_bottom, 0, patches::kMaxWideExtraBottom);
    const int n = vdp.width() + 2 * std::clamp(wide_extra, 0, patches::kMaxWideExtra);
    for (int k = 0; k < eb; ++k) {
        if (wide_active && !wide_special) { render_output_line(kActiveLines + k, kActiveLines + k); continue; }
        uint32_t* row = framebuffer + (kActiveLines + k) * kScreenWidth;
        for (int x = 0; x < n; ++x) row[x] = 0xFF000000u;
    }
}

namespace {
void machine_sh2_hook(sh2::State* c, uint32_t pc) {
    Machine* m = static_cast<Machine*>(c->hook_user);
    patches::sh2_hook(*m, *c, pc);
    if (m->sprites) sprite_sh2_hook(c, pc);
}
} // namespace

void Machine::run_frame() {
    chaos_forms::begin_frame(*this);
    patches::begin_frame(*this);
    card_exit::begin_frame(*this);
    intro_exit::begin_frame(*this);
    // The sprite recorder's hooks, on the master SH-2 (the only one that
    // draws). Set every frame: a copy of a machine shares the recorder but
    // must report its own state.
    // The widened bonus stage moves its items' X there too (patches.h,
    // kBonusItemReturn), before the recorder sees them.
    sh2::State& ms = sh2[0];
    const bool bonus = wide_special && patches::PolyScene(poly_scene) == patches::PolyScene::Bonus;
    // A widened level's polygons too (patches.h, level_polygon_margins).
    ms.hook = bonus || level_poly_on || attract_wide ? machine_sh2_hook : sprites ? sprite_sh2_hook : nullptr;
    ms.hook_user = this;
    ms.hook_pcs = patches::kSh2Hooks;
    ms.hook_count = patches::kSh2HookCount;
    for (line = 0; line < kLinesPerFrameNTSC; ++line) {
        line_start_mclk = mclk;
        start_line();
        for (int s = 1; s <= kSlicesPerLine; ++s)
            run_slice(line_start_mclk + uint64_t(s) * kMclkPerLine / kSlicesPerLine);
        end_line();
    }
    line = 0;
    fb_extra = std::clamp(wide_extra, 0, patches::kMaxWideExtra);
    fb_extra_bottom = std::clamp(wide_extra_bottom, 0, patches::kMaxWideExtraBottom);
    fb_width = vdp.width() + 2 * fb_extra;
    fb_height = kActiveLines + fb_extra_bottom;
    ++frame_count;
    stats.frame = frame_count;
}

} // namespace chaotix
