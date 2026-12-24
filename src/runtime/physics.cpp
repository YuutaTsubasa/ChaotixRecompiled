// GAMEPLAY > PHYSICS (issue #223). See physics.h and docs/PHYSICS.md.
#include "runtime/physics.h"
#include "cpu/m68k/m68k.h"
#include "runtime/system.h"
#include "runtime/tether.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace chaotix::physics {

namespace {

uint16_t rd16(const Machine& m, uint32_t off) {
    off &= 0xFFFF;
    return uint16_t(m.wram[off] << 8 | m.wram[(off + 1) & 0xFFFF]);
}
void wr16(Machine& m, uint32_t off, uint16_t v) {
    off &= 0xFFFF;
    m.wram[off] = uint8_t(v >> 8);
    m.wram[(off + 1) & 0xFFFF] = uint8_t(v);
}
int32_t rd32s(const Machine& m, uint32_t off) { return int32_t(uint32_t(rd16(m, off)) << 16 | rd16(m, off + 2)); }
void set_low_word(uint32_t& r, uint32_t v) { r = (r & 0xFFFF0000u) | (v & 0xFFFFu); }
int16_t clamp16(int32_t v) { return int16_t(std::clamp(v, int32_t(-0x8000), int32_t(0x7FFF))); }

// The character's object (a6) and record (a4, a 68K address in ROM).
constexpr uint32_t kObjState = 0x07;
constexpr uint32_t kObjXVel = 0x18, kObjYVel = 0x1C;  // 16.16
constexpr uint32_t kObjFlags24 = 0x24;  // bit 0: a forced roll (tubes)
constexpr uint32_t kObjStatus = 0x25;   // bit 3: facing left
constexpr uint32_t kObjAngle = 0x2A;
constexpr uint32_t kObjSpeed = 0x2C;    // ground speed, 8.8, along the facing
constexpr uint32_t kObjCharge = 0x34;   // the spin dash's charge
constexpr uint32_t kObjStatusObj = 0x3A;
constexpr uint32_t kStatusShoes = 0x34; // speed shoes' timer, in the status object
constexpr uint32_t kRecSpeedCap = 0x04, kRecAccel = 0x06, kRecGravity = 0x0A, kRecJump = 0x16;
constexpr uint32_t kRecSpinMin = 0x18, kRecRollFriction = 0x36;
constexpr uint8_t kStateRoll = 0x06;
// The direction held, -1, 0 or 1, in the character's button record (a5).
constexpr uint32_t kPadDirection = 0x08;

uint16_t rec16(m68k::State* c, uint32_t off) { return uint16_t(m68k::rd16(c, c->a[4] + off)); }

bool shoes(const Machine& m, uint32_t obj) {
    const uint32_t status = rd16(m, obj + kObjStatusObj);
    return status && rd16(m, status + kStatusShoes) != 0;
}

// The top speed of the character whose code is running, shoes included.
int32_t top_of(const Machine& m, m68k::State* c, uint32_t obj) {
    const int32_t top = top_speed(rec16(c, kRecSpeedCap));
    return shoes(m, obj) ? top * 2 : top;
}

// A held direction while running: no more speed past the top, and none
// taken away for being above it (the speed came from a slope, a spin dash
// or an object).
void cap_ground(Machine& m, m68k::State* c) {
    if (!m.physics_accel) return;
    m.physics_accel = false;
    const uint32_t obj = c->a[6] & 0xFFFF;
    const int32_t was = int16_t(rd16(m, obj + kObjSpeed)), now = int16_t(c->d[0]);
    const int32_t top = top_of(m, c, obj);
    if (was >= top) set_low_word(c->d[0], uint32_t(was));
    else if (now > top) set_low_word(c->d[0], uint32_t(top));
}

// The X speed in the air: S3&K's acceleration up to the top speed, nothing
// when no direction is held, and the air drag near the top of a jump. d0 is
// what the game is about to add; it becomes what S3&K would.
void air(Machine& m, m68k::State* c) {
    const uint32_t obj = c->a[6] & 0xFFFF;
    const int32_t was = rd32s(m, obj + kObjXVel);
    int32_t x = was;
    const int16_t dir = int16_t(m68k::rd16(c, c->a[5] + kPadDirection));
    const int32_t top = top_of(m, c, obj) << 8;
    int32_t acc = int32_t(rec16(c, kRecAccel)) * 2 << 8;
    if (shoes(m, obj)) acc *= 2;
    if (dir > 0 && x < top) x = std::min(x + acc, top);
    if (dir < 0 && x > -top) x = std::max(x - acc, -top);
    // The drag works on the rise before this frame's gravity, which the
    // game has already added (S3&K adds it after).
    const int32_t gravity = int32_t(uint32_t(rec16(c, kRecGravity)) << 16 | rec16(c, kRecGravity + 2));
    const int32_t rise = rd32s(m, obj + kObjYVel) - gravity;
    if (rise < 0 && rise >= -kAirDragRise) {
        const int32_t drag = (x >> 8) >> 5;
        x -= drag * 256;
    }
    c->d[0] = uint32_t(x - was);
}

// S3&K's landing: by the floor's angle, the X speed (flat, or moving more
// across than down), else half the fall (slopes) or all of it (steep), down
// the slope. Walls and ceilings keep the game's projection.
void land(Machine& m, m68k::State* c) {
    const uint32_t obj = c->a[6] & 0xFFFF;
    const int8_t angle = int8_t(m.wram[obj + kObjAngle]);
    const int a = angle < 0 ? -int(angle) : int(angle);
    if (a > 0x3F) return;
    const int32_t xs = clamp16(rd32s(m, obj + kObjXVel) >> 8), ys = clamp16(rd32s(m, obj + kObjYVel) >> 8);
    int32_t along = xs;  // along the floor, in the direction of the game's cos
    if (a > 0x0F && !(std::abs(xs) > ys)) {
        const int32_t fall = a > 0x1F ? ys : ys >> 1;
        along = m.physics_land_sin < 0 ? -fall : fall;
    }
    if (m.wram[obj + kObjStatus] & 0x08) along = -along;
    set_low_word(c->d[0], uint32_t(clamp16(along)));
}

// Rolling on a slope: S3&K's factor, larger downhill than uphill.
void roll_slope(Machine& m, m68k::State* c) {
    const uint32_t obj = c->a[6] & 0xFFFF;
    if (m.wram[obj + kObjState] != kStateRoll) return;
    const int16_t add = int16_t(c->d[1]);
    if (!add) return;
    const int32_t speed = int16_t(rd16(m, obj + kObjSpeed));
    const bool downhill = speed == 0 || (speed > 0) == (add > 0);
    int32_t s3k = (int32_t(m.physics_slope_sin) * (downhill ? kRollDownhill : kRollUphill)) >> 14;
    if (m.wram[obj + kObjStatus] & 0x08) s3k = -s3k;
    set_low_word(c->d[1], uint32_t(s3k));
}

} // namespace

int parse_mode(const char* text) {
    std::string low;
    for (const char* p = text; *p; ++p) low += char(std::tolower(static_cast<unsigned char>(*p)));
    while (!low.empty() && std::isspace(static_cast<unsigned char>(low.back()))) low.pop_back();
    for (int i = 0; i < kModeCount; ++i) {
        std::string name = kModeNames[i];
        for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if (low == kModeKeys[i] || low == name) return i;
    }
    if (!low.empty() && std::isdigit(static_cast<unsigned char>(low[0]))) {
        const int i = std::atoi(low.c_str());
        if (i >= 0 && i < kModeCount) return i;
    }
    return -1;
}

bool active(const Machine& m) { return Mode(m.physics) == Mode::S3K && tether::in_scope(m); }

uint16_t top_speed(uint16_t speed_cap) { return uint16_t(uint32_t(kTopSpeed) * speed_cap / kReferenceCap); }

uint16_t jump_release(uint16_t jump) {
    return jump >= kFullJump ? kReleaseRise : uint16_t(uint32_t(kReleaseRise) * jump / kFullJump);
}

uint16_t roll_friction(uint16_t acceleration) { return uint16_t(std::max(1, acceleration / 2)); }

void on_hook(Machine& m, m68k::State* c, uint32_t pc) {
    if (Mode(m.physics) != Mode::S3K) return;
    // Set by the first hook of a pair and used by the second, a few
    // instructions on: never across frames, so not in save states.
    switch (pc) {
    case kGroundAccel:
    case kHoldAccel: m.physics_accel = active(m); return;
    case kGroundStore:
    case kHoldStore: cap_ground(m, c); return;
    case kLandTrig:
        m.physics_land_sin = int16_t(c->d[1]);
        return;
    case kSlopeSin:
        m.physics_slope_sin = int16_t(c->d[1]);
        return;
    case kSpinPress:
        m.physics_charge = uint16_t(c->d[0]);
        return;
    default: break;
    }
    if (!active(m)) return;
    const uint32_t obj = c->a[6] & 0xFFFF;
    switch (pc) {
    case kJumpAirAdd:
    case kAirAdd:
    case kHoldAirAdd: air(m, c); return;
    case kJumpRelease: set_low_word(c->d[0], jump_release(rec16(c, kRecJump))); return;
    case kLandStore: land(m, c); return;
    case kSlopeAdd: roll_slope(m, c); return;
    case kRollFriction:
        if (rec16(c, kRecRollFriction) != 0xFFFF) set_low_word(c->d[0], roll_friction(rec16(c, kRecAccel)));
        return;
    case kRollFrictionCmp:
        // d1 is |speed| and is not used after the compare: it becomes a
        // number that compares with the record's friction as |speed| does
        // with S3&K's.
        if (rec16(c, kRecRollFriction) != 0xFFFF)
            set_low_word(c->d[1], (c->d[1] & 0xFFFF) >= roll_friction(rec16(c, kRecAccel)) ? 0xFFFF : 0);
        return;
    case kRollStore: {
        const int16_t v = int16_t(c->d[0]);
        if ((v < 0 ? -v : v) < kUnrollSpeed && !(m.wram[obj + kObjFlags24] & 0x01)) set_low_word(c->d[0], 0);
        return;
    }
    case kSpinDecay: {
        const uint16_t charge = rd16(m, obj + kObjCharge), least = rec16(c, kRecSpinMin);
        set_low_word(c->d[0], charge > least ? uint16_t(charge - ((charge - least) >> 5)) : charge);
        return;
    }
    case kSpinStep: set_low_word(c->d[0], m.physics_charge); return;
    case kSpinRelease: {
        const uint16_t charge = rd16(m, obj + kObjCharge), least = rec16(c, kRecSpinMin);
        if (charge > least) wr16(m, obj + kObjCharge, uint16_t(least + ((charge - least) & ~0x7F)));
        return;
    }
    default: return;
    }
}

} // namespace chaotix::physics
