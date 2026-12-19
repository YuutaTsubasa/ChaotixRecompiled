// See boss_skip.h.
#include "runtime/boss_skip.h"

#include "runtime/patches.h"
#include "runtime/system.h"

namespace chaotix::boss_skip {

namespace {

constexpr uint16_t kBossObject = 0x110;
constexpr unsigned kBossLevel = 5, kAttractions = 5;
constexpr uint32_t kBossList = 6;
constexpr uint32_t kSpeedSlider = 1;
constexpr uint8_t kLastHitStep = 0x08;   // $8B3F4C: the hit, 90 frames, the end
constexpr uint8_t kHit = 0x80;           // +29 bit 7

unsigned rd16(const Machine& m, uint32_t off) { return unsigned(m.wram[off] << 8 | m.wram[off + 1]); }

bool in_force(const Machine& m) {
    return m.bosses_off && rd16(m, patches::kSceneLevel) == kBossLevel && rd16(m, patches::kSceneZone) < kAttractions;
}

} // namespace

void on_make(Machine& m, m68k::State* c) {
    if (in_force(m)) c->d[0] = kBossList;
}

void on_made(Machine& m, m68k::State* c) {
    if (!in_force(m)) return;
    const uint32_t o = c->a[0] & 0xFFFF;
    auto put = [&](uint32_t off, uint8_t v) { m.wram[(o + off) & 0xFFFF] = v; };
    put(0x06, uint8_t(kBossObject >> 8));
    put(0x07, uint8_t(kBossObject));
    put(0x24, 0);       // the boss itself, not one of its parts
    put(0x25, kLastHitStep);
    put(0x28, 0);
    put(0x29, kHit);
}

void on_zone_read(Machine& m, m68k::State* c) {
    if (in_force(m)) c->d[0] = (c->d[0] & 0xFFFF0000u) | kSpeedSlider;
}

} // namespace chaotix::boss_skip
