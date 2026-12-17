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
//  - Approach: a character sent out of play towards the screen: its state
//    becomes 0x14 ("away", $88FECE) with a return to come (+32 neither 0 nor
//    -1), as the other one is when one is hit without rings: it is drawn
//    larger and larger as it falls towards the camera. The Combi Catcher's
//    and SOLO's away for good (+32 = -1) is not felt, nor a jump into a giant
//    ring (state 0x14 with +32 = 0; felt as a warp, below).
//
// The rest are told by the sound the game asks for and the code that asks
// (issue #194's second list): every request goes through $8F6E76, and the
// patch hook there notes the id with the call's return address and the
// caller's a0 and a6 (Machine::sound_calls, only while rumble is on; read
// only). kSites lists them: a spring, a monitor, a warp into a giant ring or
// the bonus stage's ring, the partner thrown, a spin dash revved, a boss's
// explosions, the Combi Catcher's capsule exploding (the lobby's, and the
// INTRODUCTION's that lets Espio out), the special stage's bumpers, mines and
// COURSE OUT, the bonus stage's bumpers, spikes and EXIT, the lobby's
// selector bumper and its dash panel (held while it carries the two, then
// the launch). docs/RUMBLE.md says how each was found.
//
// TECHNO TOWER's driller (issue #194's third list): the drill car the two
// ride through a wall in its level 5 (object 0x128, $8994CC). Held while it
// drills the wall (its state, object word +$2A, is 0x10; read from the
// object list at FFE02C, not from a sound: it asks for none while it
// drills), and when it blows up afterwards (state 0x14) its first
// explosion is one strong pulse, the rest a beat (Explosion).
//
// Nothing happens unless a level (or the INTRODUCTION) is being played: not in
// the attract demo (mode 0x38, or FFFCEA bit 7, the demo's scripted buttons),
// the title, the game's own menus, the selection screens, nor while the game
// is paused (the sound driver's pause flag, Z80 RAM 1C10). The special and
// bonus stages count as play in either game mode they run in (0x18 from a
// level, 0x20 and 0x50 from the stage select), for their sounds. After any
// of those, or a new scene, the first frame only sets what the next is
// compared with, so what changed meanwhile is never felt.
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

enum class Event : uint8_t {
    Enemy, Hurt, Rings, Tether,
    // Issue #194's second list (kSites, and Approach from the state).
    Spring, Monitor, Warp, Throw, Spindash, Approach, Explosion, Capsule,
    Bumper, Mine, Leave, Dash, Launch,
    // TECHNO TOWER's driller: drilling a wall (held), and blowing up.
    Drill, DrillBlast,
    // Issue #194's third list: held while a machine carries the two
    // (kHeldObjects), a switch pressed, one of the two bouncing on the
    // tether below the other.
    Lift, Ships, Press, Saucer, Switch, Bounce,
    // ISOLATED ISLAND's small bridge that gives way.
    Crumble,
};
inline constexpr int kEventCount = int(Event::Crumble) + 1;
// "enemy", "hurt", "rings", "tether", "spring", "monitor", "warp", "throw",
// "spindash", "approach", "explosion", "capsule", "bumper", "mine", "leave",
// "dash", "launch", "drill", "drillblast", "lift", "ships", "press",
// "saucer", "switch", "bounce", "crumble"
const char* event_name(Event e);

// Whose character it happened to: the player's (player 1's) or the partner's
// (player 2's when two play). Enemies and the tether are both of theirs.
enum class Who : uint8_t { Player = 0, Partner = 1, Both = 2 };

struct Hit {
    Event event = Event::Enemy;
    Who who = Who::Both;
    // Enemy: how many (bosses count as kBossEnemies). Rings: how many were
    // lost. Tether: the band, 1 (pulled hard) to 3 (past the limit). The
    // rest: 1.
    int amount = 1;
    // Felt only by the person who plays that character: in a one-player
    // game the partner copies the player's buttons 16 frames late, and its
    // spin dash or throw would be the player's felt a second time.
    bool own_only = false;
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

// One of the game's sound requests (Machine::SoundCall): the id, the 68K
// address the call returns to, and the caller's a0 and a6 (work RAM offsets).
struct SoundCall {
    uint8_t id = 0;
    uint32_t from = 0;
    uint16_t a0 = 0, a6 = 0;
};

// Who a sound's event belongs to: everyone's, or the character object the
// caller holds in a0 or a6 (Both when it is neither character).
enum class SiteWho : uint8_t { Both, A0, A6 };
struct Site {
    uint32_t from;  // return address of the call to $8F6E76
    uint8_t id;
    Event event;
    SiteWho who;
};
// Every request that is felt, by where it comes from. The special stage asks
// for all of its sounds from one place ($885B9C, the SH-2's requests passed
// on), so there the id tells them apart.
inline constexpr Site kSites[] = {
    // Springs: the sound, then the character in a0 launched ($88FB26).
    {0x89AF4C, 0x2F, Event::Spring, SiteWho::A0},
    {0x8A3A0E, 0x2F, Event::Spring, SiteWho::A0},
    {0x8A4CD2, 0x2F, Event::Spring, SiteWho::A0},
    // A monitor broken: its contents ($894B68-$894C84, one per kind); a0 is
    // the character that broke it.
    {0x894B72, 0x2E, Event::Monitor, SiteWho::A0}, {0x894B94, 0x2E, Event::Monitor, SiteWho::A0},
    {0x894BB4, 0x2E, Event::Monitor, SiteWho::A0}, {0x894BD4, 0x2E, Event::Monitor, SiteWho::A0},
    {0x894BF4, 0x2E, Event::Monitor, SiteWho::A0}, {0x894C14, 0x2E, Event::Monitor, SiteWho::A0},
    {0x894C32, 0x2E, Event::Monitor, SiteWho::A0}, {0x894C52, 0x2E, Event::Monitor, SiteWho::A0},
    {0x894C5E, 0x2E, Event::Monitor, SiteWho::A0}, {0x894C6A, 0x2E, Event::Monitor, SiteWho::A0},
    {0x894C8A, 0x2E, Event::Monitor, SiteWho::A0},
    // Into a giant ring: the character in a0 jumps into it ($8907F4; it is
    // then out of play, state 0x14), and after the tally the warp to the
    // special stage ($890DD2). The bonus stage's ring ($892968, then
    // $8BCC9A) warps at once.
    {0x8907FC, 0x33, Event::Warp, SiteWho::A0},
    {0x890DD8, 0x6D, Event::Warp, SiteWho::Both},
    {0x89296E, 0x46, Event::Warp, SiteWho::Both},
    // The partner thrown ($88BD94: the held one is given the thrower's
    // speed); a6 is the thrower.
    {0x88BD9C, 0x43, Event::Throw, SiteWho::A6},
    // A spin dash revved (the first rev, then each more); a6 the character.
    {0x88A122, 0x6C, Event::Spindash, SiteWho::A6},
    {0x88A918, 0x6C, Event::Spindash, SiteWho::A6},
    // A boss's explosions: the explosion object's sound ($8BCBD6, BOTANIC
    // BASE 5's boss, one every 8-16 frames for five seconds) and the final
    // battle's ($894492, one every 32 frames).
    {0x8BCBDA, 0x40, Event::Explosion, SiteWho::Both},
    {0x894498, 0x41, Event::Explosion, SiteWho::Both},
    // The Combi Catcher's capsule exploding before it lets its character out
    // ($8A96DC, every 16 frames): the lobby's, and the INTRODUCTION's (Espio).
    {0x8A96E2, 0x38, Event::Capsule, SiteWho::Both},
    // Bumpers: the special stage's, the lobby's selector (the star the
    // characters hit to spin the attraction screens, $8A7C1E) and the bonus
    // stage's blocks that throw the character back.
    {0x885BA2, 0x3A, Event::Bumper, SiteWho::Both},
    {0x8A7C24, 0x3A, Event::Bumper, SiteWho::Both},
    {0x8BDB44, 0x58, Event::Bumper, SiteWho::Both}, {0x8BDB8C, 0x58, Event::Bumper, SiteWho::Both},
    {0x8BDC14, 0x58, Event::Bumper, SiteWho::Both}, {0x8BDC3C, 0x58, Event::Bumper, SiteWho::Both},
    {0x8BDC60, 0x58, Event::Bumper, SiteWho::Both},
    // Mines: the special stage's bombs (they explode, 0x2E) and spiked balls
    // (0x2C), and the bonus stage's spikes (10 rings, $8BDA58).
    {0x885BA2, 0x2E, Event::Mine, SiteWho::Both},
    {0x885BA2, 0x2C, Event::Mine, SiteWho::Both},
    {0x8BDA60, 0x2C, Event::Mine, SiteWho::Both},
    // Leaving: the special stage's COURSE OUT, the bonus stage's EXIT.
    {0x885BA2, 0x47, Event::Leave, SiteWho::Both},
    {0x8BE0FA, 0x6D, Event::Leave, SiteWho::Both},
    // The lobby's dash panel: it starts to carry the two ($8A8EB6) and,
    // at the end of its run, throws them into the sky ($8A8F0E).
    {0x8A8EBE, 0x4D, Event::Dash, SiteWho::Both},
    {0x8A8F16, 0x3C, Event::Launch, SiteWho::Both},
    // AMAZING ARENA's weighted spring (object 0x38, $89DAE0): sunk all the
    // way under the two, it throws both up ($89DCBC).
    {0x89DCF2, 0x52, Event::Launch, SiteWho::Both},
    // The bonus stage's items ($8BD918 by their kind): its springs, and the
    // monitors: ten rings ($8BDAA8), 500 points (kBonusScoreItem), and the
    // two that set FFFDD6 and FFFDD7 ($8BDB68, $8BDB98). Not its UP and DOWN
    // signs (0x2E from $8BDAFE, $8BDB1A) nor its blue blocks (0x31, $8BDB58).
    {0x8BD9B0, 0x2F, Event::Spring, SiteWho::Both},
    {0x8BDAB0, 0x2D, Event::Monitor, SiteWho::Both}, {0x8BDADE, 0x2E, Event::Monitor, SiteWho::Both},
    {0x8BDB70, 0x5E, Event::Monitor, SiteWho::Both}, {0x8BDBA0, 0x5E, Event::Monitor, SiteWho::Both},
    // Switches, all sound 0x4A: the floor switches that stay down (objects
    // 0x6C, 0x70), the wall buttons that sound every frame they are pushed
    // (0x148-0x154; AMAZING ARENA's light switches 0x23C-0x248), the
    // toggle (0x188), and MARINA MADNESS's switch that lowers the ships
    // (0x234). Felt once a press: see kSwitchGap. Not 0x4A from object 0x10
    // ($89357A, every 8 frames, no switch) nor from the lobby ($8A8C1A,
    // $8A8C30, a choice made).
    {0x8982BC, 0x4A, Event::Switch, SiteWho::Both}, {0x8983EC, 0x4A, Event::Switch, SiteWho::Both},
    {0x89BD4C, 0x4A, Event::Switch, SiteWho::Both}, {0x89BE20, 0x4A, Event::Switch, SiteWho::Both},
    {0x89BEF4, 0x4A, Event::Switch, SiteWho::Both}, {0x89BFC8, 0x4A, Event::Switch, SiteWho::Both},
    {0x89C604, 0x4A, Event::Switch, SiteWho::Both}, {0x89C668, 0x4A, Event::Switch, SiteWho::Both},
    {0x89FB60, 0x4A, Event::Switch, SiteWho::Both}, {0x89FC34, 0x4A, Event::Switch, SiteWho::Both},
    {0x89FD08, 0x4A, Event::Switch, SiteWho::Both}, {0x89FDDC, 0x4A, Event::Switch, SiteWho::Both},
    {0x8A5870, 0x4A, Event::Switch, SiteWho::Both},
    // The small bridge that gives way (object 0x9C, $89AD3C: ISOLATED
    // ISLAND, TRAINING) under a character that lands on it curled up: it
    // breaks into pieces with sound 0x31. Not 0x31 from elsewhere (the bonus
    // stage's blue blocks, $8BDB58).
    {0x89AE06, 0x31, Event::Crumble, SiteWho::Both},
};
// The bonus stage's score item adds 500 ($8BDAE6) right after this sound: a
// rise of the score that is not an enemy.
inline constexpr uint32_t kBonusScoreItem = 0x8BDADE;
inline constexpr uint32_t kBonusScore = 500;

// Work RAM (offsets in FF0000-FFFFFF) and the rest the detector reads.
inline constexpr uint32_t kMode = 0xDFDE, kZone = 0xDFF2, kLevel = 0xDFF4;
inline constexpr uint32_t kRings = 0xE008, kScore = 0xE00A;
inline constexpr uint32_t kPlayerObj = 0xE034, kPartnerObj = 0xE036;
inline constexpr uint32_t kPartnerPad = 0xE05C;   // 0x10 while a second player has the partner
inline constexpr uint32_t kGoal = 0xFDC5;         // 0xFF from the goal to the next scene
inline constexpr uint32_t kCombiFlags = 0xFCEA;   // bit 0 both in play, bit 2 tether on, bit 7 demo
inline constexpr uint32_t kTetherForce = 0xFCE2;  // 1..0x100, 0xFFFF past the limit
inline constexpr uint32_t kZ80Paused = 0x1C10;    // Z80 RAM: the game is paused
inline constexpr uint8_t kStateHurt = 0x12, kStateAway = 0x14;
inline constexpr uint32_t kAwayReturn = 0x32;  // object word: how fast it comes back; 0 or 0xFFFF never
inline constexpr uint16_t kModeLevel = 0x18, kModeIntro = 0x58;
// The special and bonus stages from the stage select (in play they keep the
// level's 0x18).
inline constexpr uint16_t kModeSpecial = 0x20, kModeBonus = 0x50;
// The force from which each tether band starts (band 3 is past the limit).
// 0xC1 is 48 px over the ring's rest length, 0xF1 60 px.
inline constexpr uint16_t kTetherBands[] = {0xC1, 0xF1};
// Frames after a tether pulse before one of the same band again.
inline constexpr int kTetherCooldown = 20;
// A boss counts as this many enemies (its 10000 points).
inline constexpr int kBossEnemies = 8;
// Frames after a pulse of an event before the same event, for the same
// character, is felt again: a spring both characters land on together, a
// boss's chain of explosions felt as a beat rather than one long buzz.
int cooldown(Event e);
// The dash panel: while it carries the two a Dash is felt every
// kDashRefresh frames, each pulse long enough to reach the next, so the
// rumble holds; it stops with the launch, a scene change, a pause, or after
// kDashLongest frames whatever happens.
inline constexpr int kDashRefresh = 4;
inline constexpr int kDashLongest = 300;
// TECHNO TOWER's driller (object 0x128, $8994CC), found in the list of the
// level's objects that starts at FFE02C (next at +0, id at +6, both words;
// $891D2A runs them). Its state, word +$2A: 0 waiting, 4 and 8 the two
// climbing on, 0xC driving, 0x10 drilling the wall (from its sound 0x4F,
// returning to $899724, until the wall's last block is gone, some 510
// frames), 0x14 breaking down (sound 0x6A every frame; an explosion beside
// it every 30 frames, 0x3B from the explosion object, $8BCBDA) for 180
// frames, then 0x18 a wreck. While it drills a Drill is felt every
// kDrillRefresh frames, each long enough to reach the next; it stops when
// the state changes, a new scene, a pause, or after kDrillLongest frames
// whatever happens.
inline constexpr uint32_t kObjectList = 0xE02C;
inline constexpr uint16_t kDrillObject = 0x0128;
inline constexpr uint32_t kDrillState = 0x2A;
inline constexpr uint16_t kDrillDrilling = 0x10, kDrillBreaking = 0x14;
inline constexpr uint32_t kExplosionSite = 0x8BCBDA;
inline constexpr uint8_t kDrillExplosion = 0x3B;
inline constexpr int kDrillRefresh = 4;
inline constexpr int kDrillLongest = 900;
// Machines that carry the two, held as the driller is while their state
// (the word at `state_at`) is one of two, found in the same list. With
// `riders`, only while the byte at kRidersAt counts that many on it.
//  - TECHNO TOWER's lift (0x84, $898B42): 0xC going one way, 0x24 the other
//    (sound 0x66 every frame), until it stops (0x6A).
//  - MARINA MADNESS's ships lowered (0x234, $8A5720, state at +$2C): 0x14
//    and 0x18 from its sound 0x64 until 0x68, some 130 frames.
//  - AMAZING ARENA's weighted spring (0x38, $89DAE0): 4, pressed (sound
//    0x51 every frame), sinking while both stand on it (rising when one
//    steps off), until it throws them (Launch, kSites).
//  - AMAZING ARENA's saucer (0x1C, $89DD98): 8 carrying the two along its
//    track, 0x18 carrying them back (sound 0x53 every 60 frames); not the
//    120 frames it waits at each end.
struct HeldObject {
    uint16_t object;
    uint8_t state_at;
    uint16_t state_a, state_b;
    uint8_t riders;
    Event event;
};
inline constexpr HeldObject kHeldObjects[] = {
    {0x0084, 0x2A, 0x0C, 0x24, 0, Event::Lift},
    {0x0234, 0x2C, 0x14, 0x18, 0, Event::Ships},
    {0x0038, 0x2A, 0x04, 0x04, 2, Event::Press},
    {0x001C, 0x2A, 0x08, 0x18, 0, Event::Saucer},
};
inline constexpr int kHeldCount = int(sizeof kHeldObjects / sizeof kHeldObjects[0]);
inline constexpr uint32_t kRidersAt = 0x2D;
inline constexpr int kHeldRefresh = 4;
inline constexpr int kHeldLongest = 600;
// A switch pushed sounds every frame it is held: one Switch, and another only
// after kSwitchGap frames without its sound.
inline constexpr int kSwitchGap = 8;
// Bouncing on the tether: one of the two in the air (state 8) more than
// kBounceBelow px below the other, who stands, clings or climbs (states 2,
// 0x20, 0x26, 0x28, 0x32), as the tether's force (kTetherForce) rises to
// kBounceForce; once a bounce (some 37 frames apart), kBounceGap frames
// between at the least.
inline constexpr uint8_t kStateAir = 0x08;
inline constexpr uint32_t kObjY = 0x0C;
inline constexpr int kBounceBelow = 0x20;
inline constexpr uint16_t kBounceForce = 0x18;
inline constexpr int kBounceGap = 16;

class Detector {
public:
    // Forget the last frame: the next one only sets what is compared with.
    // For a save state loaded, a rewind, anything that jumps in time.
    void reset();
    // The events between the last frame seen and this one. `wram` is 68K work
    // RAM (64 KB), `zram` Z80 RAM (8 KB), `calls` the sound requests the game
    // made since (Machine::sound_calls, which the caller then clears).
    std::vector<Hit> update(const uint8_t* wram, const uint8_t* zram, const std::vector<SoundCall>& calls = {});
    std::vector<Hit> update(const Machine& m);
    // Whether a second player has the partner (FFE05C = 0x10), as of the last
    // frame seen.
    bool two_players() const { return two_players_; }

private:
    struct Character {
        uint16_t object = 0;
        uint8_t state = 0;
        int16_t y = 0;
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
    // Frames left before each event, for each character (Who), may be felt
    // again (cooldown).
    uint8_t wait_[kEventCount][3] = {};
    int dash_ = 0;  // frames the dash panel has carried the two; 0 not carrying
    int drill_ = 0;  // frames the driller has drilled; 0 not drilling
    int drill_was_ = -1;  // its state on the last frame seen; -1 none
    bool drill_blasted_ = false;  // its first explosion felt (while it breaks down)
    int held_[kHeldCount] = {};  // frames each of kHeldObjects has carried the two; 0 not
    uint16_t force_ = 0;  // the tether's force on the last frame seen
};

} // namespace rumble
} // namespace chaotix
