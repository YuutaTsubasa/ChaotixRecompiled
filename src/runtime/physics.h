// GAMEPLAY > PHYSICS (issue #223): the characters run, jump and roll by the
// rules of Sonic 3 & Knuckles instead of Chaotix's own. See docs/PHYSICS.md
// for how Chaotix moves its characters (the 68K routines, the stats record
// at $88BE58), how that differs from S3&K, and what the option changes.
//
// In brief, the shared player code ($889DF2-$88BE58, one state machine on
// object byte +7; CHARACTERS.md section 3) with the S3&K option:
//
//  - Running has a top speed. Chaotix adds the acceleration to the ground
//    speed for as long as a direction is held, so a character only stops
//    gaining speed at the per-axis cap (16 px a frame for Mighty); S3&K stops
//    adding at 6 px a frame and never takes speed away for being above it.
//    Each character's top speed is S3&K's 6 px scaled by its own speed cap
//    (Mighty 6, Heavy 2.25), twice that with speed shoes, as in S3&K.
//  - In the air, a held direction adds twice the ground acceleration (S3&K's
//    rule; Chaotix adds 1/16 px for everyone), only up to the top speed; with
//    nothing held the speed is kept (Chaotix slows it by 1/16 px a frame);
//    and near the top of a jump S3&K's air drag takes 1/32 of it each frame.
//  - Letting go of jump early cuts the rise to 4 px a frame (S3&K), scaled
//    down for characters whose jump is weaker than 6 px.
//  - Landing turns the fall into ground speed by S3&K's angle ranges (flat:
//    the X speed; slopes: half the fall, or all of it on steep ones) instead
//    of Chaotix's projection onto the slope.
//  - Rolling: S3&K's slope factors (more downhill, less uphill: 0x50 and
//    0x14 against Chaotix's 0x20 both ways), friction half the acceleration,
//    and the roll ends below 0.5 px a frame.
//  - The spin dash charges: in Chaotix each press is lost (the sound request
//    at $88A910 overwrites the charge in d0, which the next frame puts back
//    to the minimum), so it is always released at 8 px a frame. With S3&K
//    each press adds 1 px up to 12, the charge drains as in S3&K, and the
//    release speed is rounded to S3&K's half pixels.
//
// Everything else is the game's: the acceleration, deceleration, gravity and
// jump strength of each character (Mighty's, Bomb's and Espio's are S3&K's
// Sonic's already, Knuckles' jump is S3&K's Knuckles'), every move of its
// own (glide, climb, flight, air dash, cling), the tether, springs and every
// object that sets a speed itself.
//
// Applied by patch hooks on the 68K (runtime/patches.h) that change a
// register or the character's object just before the game uses it, in the
// five attractions' levels only (tether::in_scope: not the lobby, the bonus
// or special stages); they depend only on machine state and the setting, so
// lockstep holds. With ORIGINAL every hook returns at once and the game runs
// exactly as before.
#pragma once
#include <cstdint>

namespace m68k {
struct State;
}

namespace chaotix {

class Machine;

namespace physics {

enum class Mode : uint8_t { Original = 0, S3K = 1 };
inline constexpr int kModeCount = 2;
// Menu and config names, indexed by Mode.
// The menu's large letters fit about ten to a value on a phone held
// upright, and its font has no "&": hence S3K, which the row's hint spells
// out.
inline constexpr const char* kModeNames[] = {"ORIGINAL", "S3K"};
// Short names for chaotix.ini and the command line (any case; the menu's
// names are taken too).
inline constexpr const char* kModeKeys[] = {"original", "s3k"};
// A key or a menu name (any case) or the number; -1 if it is none of them.
int parse_mode(const char* text);

// 68K addresses (the hooks are in patches::kM68kHooks). States: object +7.
enum : uint32_t {
    // Ground (state 02): the accelerating path (a direction held the way the
    // character faces) loads the acceleration here, and the new ground speed
    // is stored at kGroundStore, which other paths (friction, turning) reach
    // too.
    kGroundAccel = 0x88A006,     // move.w 6(a4),d0
    kGroundStore = 0x88A01A,     // move.w d0,$2C(a6)
    // Rolling (state 06): friction with nothing held (kRollFriction, then
    // compared with the speed at kRollFrictionCmp) and the new speed.
    kRollFriction = 0x88A226,    // neg.w d0, d0 = roll friction ($36)
    kRollFrictionCmp = 0x88A234, // cmp.w $36(a4),d1, d1 = |speed|
    kRollStore = 0x88A2A4,       // move.w d0,$2C(a6)
    // Holding the partner on the ground (state 0A): as kGroundAccel/Store.
    kHoldAccel = 0x88A446,
    kHoldStore = 0x88A44E,
    // In the air: the change of X speed for this frame, about to be added
    // (jump 04, airborne 08, holding the partner 0C).
    kJumpAirAdd = 0x88A63C,      // add.l d0,$18(a6)
    kJumpRelease = 0x88A64E,     // neg.w d0, d0 = the jump-release cap ($14)
    kAirAdd = 0x88A778,
    kHoldAirAdd = 0x88A802,
    // The spin dash (state 10): the decayed charge (kSpinDecay), the press
    // (kSpinPress, before the sound request at $88A910 overwrites d0;
    // kSpinStep, after it) and the release (kSpinRelease).
    kSpinDecay = 0x88A8FE,       // cmp.w $18(a4),d0
    kSpinPress = 0x88A908,       // btst #5,3(a5)
    kSpinStep = 0x88A918,        // add.w $1C(a4),d0
    kSpinRelease = 0x88A940,     // move.w $34(a6),$2C(a6)
    // Landing ($88F334): the floor's cos and sin (kLandTrig) and the ground
    // speed made from the fall (kLandStore).
    kLandTrig = 0x88F3E8,        // muls.w $18(a6),d0
    kLandStore = 0x88F400,       // move.w d0,$2C(a6)
    // The slope factor ($88F4A2, every state on the ground): the sine
    // (kSlopeSin) and the speed it adds (kSlopeAdd).
    kSlopeSin = 0x88F4E0,        // asr.w #8,d1
    kSlopeAdd = 0x88F4EE,        // add.w d1,$2C(a6)
};

// The numbers the option uses (8.8: 256 is a pixel a frame), from the Sonic
// Physics Guide's Sonic 3 & Knuckles values.
inline constexpr uint16_t kTopSpeed = 0x600;       // running top speed (6 px)
inline constexpr uint16_t kReferenceCap = 0x1000;  // the speed cap kTopSpeed goes with (Mighty's, Espio's)
inline constexpr uint16_t kReleaseRise = 0x400;    // rise kept when jump is let go (4 px)
inline constexpr uint16_t kFullJump = 0x600;       // jumps this strong or more keep kReleaseRise
inline constexpr uint16_t kRollDownhill = 0x50;    // rolling slope factor, downhill
inline constexpr uint16_t kRollUphill = 0x14;      // and uphill
inline constexpr uint16_t kUnrollSpeed = 0x80;     // a roll ends below this (0.5 px)
inline constexpr int32_t kAirDragRise = 0x40000;   // air drag while rising slower than 4 px (16.16)

// The setting the frame is played with: nothing changed in TIME ATTACK or a
// VS RACE (as the tether options), otherwise GAMEPLAY's.
inline Mode in_force(int setting, bool time_attack, bool vs_race) {
    if (time_attack || vs_race) return Mode::Original;
    return setting == int(Mode::S3K) ? Mode::S3K : Mode::Original;
}

// Whether the option is on and applies to this frame (tether::in_scope).
bool active(const Machine& m);

// The numbers a character gets, from its own record (CHARACTERS.md section
// 3; a character mod's [Stats] included): exposed for tests and the doc.
uint16_t top_speed(uint16_t speed_cap);
uint16_t jump_release(uint16_t jump);
uint16_t roll_friction(uint16_t acceleration);

// The hooks (called from patches::m68k_hook).
void on_hook(Machine& m, m68k::State* c, uint32_t pc);

} // namespace physics
} // namespace chaotix
