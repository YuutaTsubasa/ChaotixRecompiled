// Controller rumble (issue #194): OPTIONS > INPUT > RUMBLE, OFF by default.
// The original game has none; this adds it from the outside. Once a pass round
// the main loop (a frame at the normal speed) the front end shows the Detector
// the game's work RAM, the Detector says what happened since it last looked,
// and the front end turns that into
// SDL_RumbleGamepad calls on the pads of the player it happened to (or, on
// Android, when none of player 1's pads has motors -- a phone with no pad, a
// handheld such as the AYN Thor whose built-in controls are a pad without
// any -- the device's own vibrator; use_device_vibrator). Nothing is written
// anywhere: the game, its timing, saves, netplay and lockstep are the same
// with rumble on or off. See docs/RUMBLE.md for how each event was found.
//
// The events, all read from 68K work RAM (FFxxxx):
//
//  - Enemy: an enemy was defeated. Every badnik, when it is destroyed, adds
//    100 to the score (FFE00A, long: `addi.l #100,$E00A.w` then the explosion
//    sound $3F, at some thirty places such as $894D76 and $89C722); a boss
//    adds 10000 ($8B284A ...). Nothing else adds to it while a level is
//    played: the results screen's tally comes after the goal (FFFDC5 = 0xFF),
//    which is left out. So a rise of the score is that many enemies.
//  - Hurt: a character was hit (an enemy, spikes, anything): its state, object
//    byte +7, becomes 0x12 (CHARACTERS.md, RING_TETHER.md). The player's
//    object is [FFE034], the partner's [FFE036]. Spikes go through the same
//    state and are not told apart.
//  - Rings: rings were lost to a hit: the ring count (FFE008, signed word)
//    went down while a character is hurt. The other ways it goes down are left
//    out: CALL's ten rings (the partner flies back, no one is hurt), CHAOS
//    FORMS' ring a second, and a new level's count starting again at 0.
//  - Tether: the ring between the two is pulled hard. FFFCE2 is the tether's
//    force, (4 x stretch in px) + 1 up to 0x100, and -1 (0xFFFF) once it is
//    past its limit and one of the two is yanked back (RING_TETHER.md). Only
//    the top of that range counts (kTetherBands), and only on the way up into
//    a band: holding the ring taut is felt once, not all along. Walking with
//    the partner a little behind stays below it.
//
// Nothing happens unless a level (or the INTRODUCTION) is being played: not in
// the attract demo (mode 0x38, or FFFCEA bit 7, the demo's scripted buttons),
// the title, the game's own menus, the selection screens, nor while the game
// is paused (the sound driver's pause flag, Z80 RAM 1C10). After any of those,
// or a new scene, the first frame only sets what the next is compared with, so
// what changed meanwhile is never felt.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace chaotix {

class Machine;

namespace rumble {

// The RUMBLE setting ([Input] Rumble in chaotix.ini).
enum class Level : uint8_t { Off = 0, Light = 1, Strong = 2 };
inline constexpr int kLevelCount = 3;
inline constexpr const char* kLevelNames[] = {"OFF", "LIGHT", "STRONG"};
// "Off", "Light", "Strong" (any case) or 0-2; anything else is OFF.
Level parse_level(const char* text);
const char* level_name(Level l);  // as the file keeps it: Off | Light | Strong

enum class Event : uint8_t { Enemy, Hurt, Rings, Tether };
const char* event_name(Event e);  // "enemy", "hurt", "rings", "tether"

// Whose character it happened to: the player's (player 1's) or the partner's
// (player 2's when two play). Enemies and the tether are both of theirs.
enum class Who : uint8_t { Player = 0, Partner = 1, Both = 2 };

struct Hit {
    Event event = Event::Enemy;
    Who who = Who::Both;
    // Enemy: how many (bosses count as kBossEnemies). Rings: how many were
    // lost. Tether: the band, 1 (pulled hard) to 3 (past the limit). Hurt: 1.
    int amount = 1;
};

// One SDL_RumbleGamepad call: the two motors (0-0xFFFF) and how long.
struct Pulse {
    uint16_t low = 0, high = 0;
    uint32_t ms = 0;
    bool none() const { return ms == 0 || (low == 0 && high == 0); }
};
// What a hit feels like at a setting: nothing when OFF; STRONG is stronger and
// a little longer than LIGHT.
Pulse pulse(const Hit& h, Level level);
// Two pulses at once on one pad (a hit that also loses rings): the stronger
// of each motor, the longer of the two.
Pulse combine(const Pulse& a, const Pulse& b);

// Where a frame's hits are felt: [0] on player 1's pads, [1] on player 2's.
// With two players each feels their own character's (Who::Player is player
// 1's, Who::Partner player 2's) and both feel Who::Both; with one, player 1
// feels them all. In netplay (`netplay_local` 0 on the host, 1 on the side
// that joined; -1 outside it) a machine only rumbles its own pads, which
// drive its player 1: it feels its own character's hits and the shared ones.
std::array<Pulse, 2> route(const std::vector<Hit>& hits, Level level, bool two_players, int netplay_local = -1);

// What a setting feels like when it is picked in the menu: a hit's pulse,
// so LIGHT and STRONG can be told apart; nothing when OFF.
Pulse sample(Level level);

// Which motors feel a player's pulse. `pads_rumbled` is how many of the
// player's pads took it: pads SDL says have motors
// (SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN) and SDL_RumbleGamepad accepted.
// `device_vibrator` is whether the device has a vibrator of its own to fall
// back on (Android). Player 1 gets the device's vibrator when none of their
// pads took the pulse: a phone's touch screen (no pad at all), and a handheld
// whose built-in controls are a pad without motors of its own, as the AYN
// Thor's are (issue #194: Android lists them as a gamepad with no vibrator,
// while the handheld's one motor is the device's). A pad with motors keeps
// the pulse to itself. Player 2 never gets the device: it is player 1's.
bool use_device_vibrator(int player, int pads_rumbled, bool device_vibrator);

// Work RAM (offsets in FF0000-FFFFFF) and the rest the detector reads.
inline constexpr uint32_t kMode = 0xDFDE, kZone = 0xDFF2, kLevel = 0xDFF4;
inline constexpr uint32_t kRings = 0xE008, kScore = 0xE00A;
inline constexpr uint32_t kPlayerObj = 0xE034, kPartnerObj = 0xE036;
inline constexpr uint32_t kPartnerPad = 0xE05C;   // 0x10 while a second player has the partner
inline constexpr uint32_t kGoal = 0xFDC5;         // 0xFF from the goal to the next scene
inline constexpr uint32_t kCombiFlags = 0xFCEA;   // bit 0 both in play, bit 2 tether on, bit 7 demo
inline constexpr uint32_t kTetherForce = 0xFCE2;  // 1..0x100, 0xFFFF past the limit
inline constexpr uint32_t kZ80Paused = 0x1C10;    // Z80 RAM: the game is paused
inline constexpr uint8_t kStateHurt = 0x12;
inline constexpr uint16_t kModeLevel = 0x18, kModeIntro = 0x58;
// The force from which each tether band starts (band 3 is past the limit).
// 0xC1 is 48 px over the ring's rest length, 0xF1 60 px.
inline constexpr uint16_t kTetherBands[] = {0xC1, 0xF1};
// Frames after a tether pulse before one of the same band again.
inline constexpr int kTetherCooldown = 20;
// A boss counts as this many enemies (its 10000 points).
inline constexpr int kBossEnemies = 8;

class Detector {
public:
    // Forget the last frame: the next one only sets what is compared with.
    // For a save state loaded, a rewind, anything that jumps in time.
    void reset();
    // The events between the last frame seen and this one. `wram` is 68K work
    // RAM (64 KB), `zram` Z80 RAM (8 KB).
    std::vector<Hit> update(const uint8_t* wram, const uint8_t* zram);
    std::vector<Hit> update(const Machine& m);
    // Whether a second player has the partner (FFE05C = 0x10), as of the last
    // frame seen.
    bool two_players() const { return two_players_; }

private:
    struct Character {
        uint16_t object = 0;
        uint8_t state = 0;
    };
    bool have_ = false;
    uint16_t mode_ = 0, zone_ = 0, level_ = 0;
    int16_t rings_ = 0;
    uint32_t score_ = 0;
    Character chars_[2];
    int tether_felt_ = 0;     // the highest band since the ring last eased off
    int tether_fired_ = 0;    // the band of the last pulse, while kTetherCooldown runs
    int tether_cooldown_ = 0;
    bool two_players_ = false;
};

} // namespace rumble
} // namespace chaotix
