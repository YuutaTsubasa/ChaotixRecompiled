#include "frontend/rumble.h"

#include "runtime/system.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace chaotix::rumble {

namespace {

uint16_t rd16(const uint8_t* wram, uint32_t off) { return uint16_t(wram[off & 0xFFFF] << 8 | wram[(off + 1) & 0xFFFF]); }
uint32_t rd32(const uint8_t* wram, uint32_t off) { return uint32_t(rd16(wram, off)) << 16 | rd16(wram, off + 2); }

// The band of a tether force: 0 slack or pulled gently, then kTetherBands,
// and 3 past the limit.
int tether_band(uint16_t force) {
    if (force == 0xFFFF) return 3;
    if (force > 0x100) return 0;  // not a force the game writes
    int band = 0;
    for (uint16_t from : kTetherBands)
        if (force >= from) ++band;
    return band;
}

uint16_t scale(uint32_t v, Level level) {
    // STRONG: one and three quarter times as strong.
    if (level == Level::Strong) v = v * 7 / 4;
    return uint16_t(std::min<uint32_t>(v, 0xFFFF));
}

} // namespace

Level parse_level(const char* text) {
    std::string s;
    for (const char* p = text ? text : ""; *p; ++p)
        if (!std::isspace(static_cast<unsigned char>(*p))) s += char(std::tolower(static_cast<unsigned char>(*p)));
    if (s == "light" || s == "1") return Level::Light;
    if (s == "strong" || s == "2") return Level::Strong;
    return Level::Off;
}

const char* level_name(Level l) {
    switch (l) {
    case Level::Light: return "Light";
    case Level::Strong: return "Strong";
    default: return "Off";
    }
}

const char* event_name(Event e) {
    switch (e) {
    case Event::Enemy: return "enemy";
    case Event::Hurt: return "hurt";
    case Event::Rings: return "rings";
    default: return "tether";
    }
}

Pulse pulse(const Hit& h, Level level) {
    if (level == Level::Off) return {};
    Pulse p;
    switch (h.event) {
    case Event::Enemy:
        // A short, sharp knock; a boss a long, heavy one.
        if (h.amount >= kBossEnemies) p = {0x9000, 0xB000, 450};
        else p = {uint16_t(0x2400 + 0x800 * std::min(h.amount - 1, 3)), 0x6000, 90};
        break;
    case Event::Hurt:
        p = {0x7000, 0x5000, 220};
        break;
    case Event::Rings: {
        // The more rings, the longer the rattle (up to 50 of them).
        const uint32_t n = uint32_t(std::clamp(h.amount, 1, 50));
        p = {uint16_t(0x3000 + n * 0x100), 0x8000, 180 + n * 4};
        break;
    }
    case Event::Tether:
        // Light and short: the ring is often taut.
        if (h.amount >= 3) p = {0x4000, 0x2800, 110};
        else if (h.amount == 2) p = {0x2400, 0x1000, 70};
        else p = {0x1600, 0, 50};
        break;
    }
    p.low = scale(p.low, level);
    p.high = scale(p.high, level);
    if (level == Level::Strong) p.ms = p.ms * 5 / 4;
    return p;
}

Pulse combine(const Pulse& a, const Pulse& b) {
    if (a.none()) return b;
    if (b.none()) return a;
    return {std::max(a.low, b.low), std::max(a.high, b.high), std::max(a.ms, b.ms)};
}

std::array<Pulse, 2> route(const std::vector<Hit>& hits, Level level, bool two_players, int netplay_local) {
    std::array<Pulse, 2> out{};
    for (const Hit& h : hits) {
        const Pulse p = pulse(h, level);
        if (netplay_local >= 0) {
            // This machine's own pads are its player 1's.
            if (h.who == Who::Both || int(h.who) == netplay_local) out[0] = combine(out[0], p);
            continue;
        }
        if (!two_players || h.who != Who::Partner) out[0] = combine(out[0], p);
        if (two_players && h.who != Who::Player) out[1] = combine(out[1], p);
    }
    return out;
}

Pulse sample(Level level) { return pulse({Event::Hurt, Who::Player, 1}, level); }

bool use_device_vibrator(int player, int pads_rumbled, bool device_vibrator) {
    return device_vibrator && player == 0 && pads_rumbled == 0;
}

void Detector::reset() {
    have_ = false;
    tether_felt_ = tether_fired_ = tether_cooldown_ = 0;
}

std::vector<Hit> Detector::update(const Machine& m) { return update(m.wram, m.zram); }

std::vector<Hit> Detector::update(const uint8_t* wram, const uint8_t* zram) {
    std::vector<Hit> out;
    const uint16_t mode = rd16(wram, kMode), zone = rd16(wram, kZone), level = rd16(wram, kLevel);
    const uint8_t flags = wram[kCombiFlags];
    two_players_ = wram[kPartnerPad] == 0x10;
    // Being played: a level or the INTRODUCTION, not the demo, not paused.
    const bool playing = (mode == kModeLevel || mode == kModeIntro) && !(flags & 0x80) && zram[kZ80Paused] == 0;
    if (!playing) {
        reset();
        return out;
    }
    const int16_t rings = int16_t(rd16(wram, kRings));
    const uint32_t score = rd32(wram, kScore);
    const bool goal = wram[kGoal] == 0xFF;
    Character now[2];
    for (int i = 0; i < 2; ++i) {
        now[i].object = rd16(wram, i ? kPartnerObj : kPlayerObj);
        // An object is in the upper half of work RAM; anything else is not
        // (yet) a character.
        now[i].state = now[i].object >= 0x8000 ? wram[(now[i].object + 7) & 0xFFFF] : 0;
    }
    const uint16_t force = rd16(wram, kTetherForce);
    // The tether only pulls with both in play and its physics on.
    const int band = (flags & 0x05) == 0x05 ? tether_band(force) : 0;

    const bool same_scene = have_ && mode == mode_ && zone == zone_ && level == level_;
    if (same_scene) {
        // Enemies: the score's rise, before the goal and its tally.
        if (!goal && score > score_) {
            const uint32_t gained = score - score_;
            if (gained >= 100 && gained < 1000000) {
                const int enemies = gained >= 10000 ? kBossEnemies : int(std::min<uint32_t>(gained / 100, kBossEnemies - 1));
                out.push_back({Event::Enemy, Who::Both, enemies});
            }
        }
        // Hurt: into state 0x12. A character whose object changed (the Combi
        // Catcher's next partner) is new, not hurt.
        bool hurt[2] = {false, false};
        for (int i = 0; i < 2; ++i) {
            hurt[i] = now[i].state == kStateHurt;
            if (hurt[i] && now[i].object == chars_[i].object && chars_[i].state != kStateHurt)
                out.push_back({Event::Hurt, Who(i), 1});
        }
        // Rings lost to a hit.
        if (rings < rings_ && (hurt[0] || hurt[1]))
            out.push_back({Event::Rings, hurt[0] ? Who::Player : Who::Partner, int(rings_) - int(rings)});
        // The tether: on the way up into a band higher than any felt since
        // the ring last eased off. A band the last pulse already reached is
        // not felt again for kTetherCooldown frames; a higher one at once,
        // as a pull that keeps growing gets stronger.
        if (tether_cooldown_ > 0 && --tether_cooldown_ == 0) tether_fired_ = 0;
        if (band < tether_felt_) tether_felt_ = band;
        if (band > tether_felt_) {
            tether_felt_ = band;
            if (band > tether_fired_) {
                out.push_back({Event::Tether, Who::Both, band});
                tether_fired_ = band;
                tether_cooldown_ = kTetherCooldown;
            }
        }
    } else {
        // A new scene, or the first frame: a ring already taut is not a pull.
        tether_felt_ = band;
    }
    have_ = true;
    mode_ = mode;
    zone_ = zone;
    level_ = level;
    rings_ = rings;
    score_ = score;
    chars_[0] = now[0];
    chars_[1] = now[1];
    return out;
}

} // namespace chaotix::rumble
