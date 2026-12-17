#include "frontend/rumble.h"

#include "runtime/system.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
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
    case Event::Tether: return "tether";
    case Event::Spring: return "spring";
    case Event::Monitor: return "monitor";
    case Event::Warp: return "warp";
    case Event::Throw: return "throw";
    case Event::Spindash: return "spindash";
    case Event::Approach: return "approach";
    case Event::Explosion: return "explosion";
    case Event::Capsule: return "capsule";
    case Event::Bumper: return "bumper";
    case Event::Mine: return "mine";
    case Event::Leave: return "leave";
    case Event::Dash: return "dash";
    case Event::Launch: return "launch";
    case Event::Drill: return "drill";
    case Event::DrillBlast: return "drillblast";
    case Event::Lift: return "lift";
    case Event::Ships: return "ships";
    case Event::Press: return "press";
    case Event::Saucer: return "saucer";
    case Event::Switch: return "switch";
    case Event::Bounce: return "bounce";
    case Event::Crumble: return "crumble";
    }
    return "?";
}

int cooldown(Event e) {
    switch (e) {
    case Event::Spring: case Event::Bumper: case Event::Mine: case Event::Capsule: case Event::Crumble: return 8;
    case Event::Monitor: case Event::Spindash: return 4;
    case Event::Explosion: return 12;
    case Event::Switch: return kSwitchGap;
    case Event::Bounce: return kBounceGap;
    case Event::Warp: case Event::Leave: case Event::Approach: case Event::Launch: case Event::DrillBlast: return 30;
    default: return 0;  // the first four have rules of their own; Dash, Drill and kHeldObjects' are held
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
    // Issue #194's second list. Short knocks for what happens often (a
    // spring, a monitor, a bumper, a spin dash rev), longer for what moves
    // the whole picture (a warp, a character thrown towards the screen).
    case Event::Spring: p = {0x2000, 0x5800, 80}; break;
    case Event::Monitor: p = {0x2C00, 0x4000, 70}; break;
    case Event::Warp: p = {0x5800, 0x3800, 420}; break;
    case Event::Throw: p = {0x3400, 0x2000, 110}; break;
    case Event::Spindash: p = {0x1000, 0x2400, 60}; break;
    case Event::Approach: p = {0x5000, 0x2400, 400}; break;
    case Event::Explosion: p = {0x6800, 0x7800, 130}; break;
    case Event::Capsule: p = {0x4400, 0x5800, 110}; break;
    case Event::Bumper: p = {0x2800, 0x6000, 90}; break;
    case Event::Mine: p = {0x7000, 0x4800, 200}; break;
    case Event::Leave: p = {0x4000, 0x2000, 350}; break;
    // Held: each pulse outlasts the kDashRefresh frames (two a pass at
    // most) to the next, so the rumble does not break up.
    case Event::Dash: p = {0x1800, 0x0C00, 150}; break;
    case Event::Launch: p = {0x6000, 0x5000, 300}; break;
    // The driller: a steady grind while it drills, held as the dash panel
    // is (each pulse outlasts the kDrillRefresh frames to the next, and
    // ends soon after the drilling does); its blowing up a heavy knock, as
    // a boss beaten.
    case Event::Drill: p = {0x2400, 0x3400, 150}; break;
    case Event::DrillBlast: p = {0x9000, 0xA000, 400}; break;
    // Issue #194's third list. The machines that carry the two: a light
    // hum held as the driller's is (each pulse outlasts kHeldRefresh
    // frames), the ships and the weighted spring a little heavier, the
    // saucer lightest. A switch: a slight click. A bounce on the tether:
    // a soft tug, like the tether's own.
    case Event::Lift: p = {0x1400, 0x0C00, 150}; break;
    case Event::Ships: p = {0x1C00, 0x1000, 150}; break;
    case Event::Press: p = {0x1800, 0x2000, 150}; break;
    case Event::Saucer: p = {0x1000, 0x0C00, 150}; break;
    case Event::Switch: p = {0x1800, 0x2800, 60}; break;
    case Event::Bounce: p = {0x1C00, 0x0800, 60}; break;
    // A bridge giving way: a short crack, between a monitor and a bumper.
    case Event::Crumble: p = {0x2800, 0x3800, 90}; break;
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
        // The computer's partner copying the player: not the player's own.
        if (h.own_only && h.who == Who::Partner && !two_players && netplay_local < 0) continue;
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
    std::memset(wait_, 0, sizeof wait_);
    dash_ = 0;
    drill_ = 0;
    drill_was_ = -1;
    drill_blasted_ = false;
    std::memset(held_, 0, sizeof held_);
    force_ = 0;
}

std::vector<Hit> Detector::update(const Machine& m) {
    std::vector<SoundCall> calls;
    calls.reserve(m.sound_calls.size());
    for (const Machine::SoundCall& c : m.sound_calls) calls.push_back({c.id, c.from, c.a0, c.a6});
    return update(m.wram, m.zram, calls);
}

namespace {

// What the level's objects (the list at kObjectList) are doing: TECHNO
// TOWER's driller's state (kDrillState; -1 when there is none), and which of
// kHeldObjects carries the two.
struct Objects {
    int drill = -1;
    bool held[kHeldCount] = {};
};

Objects scan_objects(const uint8_t* wram) {
    Objects o;
    uint16_t obj = rd16(wram, kObjectList);
    // Objects are in the upper half of work RAM; the list is never this
    // long, so a broken one cannot hold the detector up.
    for (int n = 0; n < 256 && obj >= 0x8000; ++n) {
        const uint16_t id = rd16(wram, obj + 6u);
        if (id == kDrillObject && o.drill < 0) o.drill = rd16(wram, obj + kDrillState);
        for (int i = 0; i < kHeldCount; ++i) {
            const HeldObject& h = kHeldObjects[i];
            if (id != h.object) continue;
            const uint16_t state = rd16(wram, obj + h.state_at);
            if ((state == h.state_a || state == h.state_b) && (!h.riders || wram[(obj + kRidersAt) & 0xFFFF] == h.riders))
                o.held[i] = true;
        }
        obj = rd16(wram, obj);
    }
    return o;
}

} // namespace

std::vector<Hit> Detector::update(const uint8_t* wram, const uint8_t* zram, const std::vector<SoundCall>& calls) {
    std::vector<Hit> out;
    const uint16_t mode = rd16(wram, kMode), zone = rd16(wram, kZone), level = rd16(wram, kLevel);
    const uint8_t flags = wram[kCombiFlags];
    two_players_ = wram[kPartnerPad] == 0x10;
    // Being played: a level or the INTRODUCTION, not the demo, not paused.
    // The special and bonus stages from the stage select too, for their
    // sounds (the RAM below is a level's).
    const bool level_mode = mode == kModeLevel || mode == kModeIntro;
    const bool stage_mode = mode == kModeSpecial || mode == kModeBonus;
    const bool playing = (level_mode || stage_mode) && !(flags & 0x80) && zram[kZ80Paused] == 0;
    if (!playing) {
        reset();
        return out;
    }
    for (auto& w : wait_)
        for (uint8_t& n : w)
            if (n) --n;
    // An event felt, unless the same was felt for that character a moment
    // ago (cooldown).
    auto feel = [&](Event e, Who who, bool own_only = false) {
        uint8_t& w = wait_[int(e)][int(who)];
        if (w) {
            // A switch held down sounds on: still the same press.
            if (e == Event::Switch) w = uint8_t(cooldown(e));
            return;
        }
        w = uint8_t(cooldown(e));
        out.push_back({e, who, 1, own_only});
    };
    const int16_t rings = int16_t(rd16(wram, kRings));
    const uint32_t score = rd32(wram, kScore);
    const bool goal = wram[kGoal] == 0xFF;
    Character now[2];
    for (int i = 0; i < 2; ++i) {
        now[i].object = rd16(wram, i ? kPartnerObj : kPlayerObj);
        // An object is in the upper half of work RAM; anything else is not
        // (yet) a character.
        now[i].state = now[i].object >= 0x8000 ? wram[(now[i].object + 7) & 0xFFFF] : 0;
        now[i].y = now[i].object >= 0x8000 ? int16_t(rd16(wram, now[i].object + kObjY)) : 0;
    }
    const uint16_t force = rd16(wram, kTetherForce);
    // The tether only pulls with both in play and its physics on.
    const int band = (flags & 0x05) == 0x05 ? tether_band(force) : 0;

    const bool same_scene = have_ && mode == mode_ && zone == zone_ && level == level_;
    // The sounds asked for since the last frame seen, by where they came
    // from (kSites). Not on the first frame of a scene or after a pause:
    // nothing is asked for then that is felt, and the first frame only looks.
    uint32_t bonus_score = 0;
    bool dash_started = false, launched = false;
    if (!same_scene) {
        // A new scene: whatever carried the two is gone.
        dash_ = drill_ = 0;
        drill_blasted_ = false;
        std::memset(held_, 0, sizeof held_);
    }
    const Objects objects = level_mode ? scan_objects(wram) : Objects{};
    // TECHNO TOWER's driller: drilling a wall, or breaking down after it.
    const int drill = objects.drill;
    // Its last explosion comes on the frame it turns into a wreck (0x18).
    const bool breaking = drill == kDrillBreaking || (same_scene && drill_was_ == kDrillBreaking);
    if (!breaking) drill_blasted_ = false;
    bool drill_exploded = false;
    for (const SoundCall& c : calls) {
        if (c.from == kBonusScoreItem) bonus_score += kBonusScore;
        if (!have_) continue;
        if (breaking && c.from == kExplosionSite && c.id == kDrillExplosion) {
            drill_exploded = true;
            continue;
        }
        for (const Site& site : kSites) {
            if (site.from != c.from || site.id != c.id) continue;
            Who who = Who::Both;
            if (site.who != SiteWho::Both) {
                const uint16_t obj = site.who == SiteWho::A0 ? c.a0 : c.a6;
                if (obj == now[0].object) who = Who::Player;
                else if (obj == now[1].object) who = Who::Partner;
            }
            if (site.event == Event::Dash) dash_started = true;
            else if (site.event == Event::Launch) launched = true;
            else feel(site.event, who, site.event == Event::Throw || site.event == Event::Spindash);
            break;
        }
    }
    // The dash panel: held from its start to its launch.
    if (launched) {
        dash_ = 0;
        feel(Event::Launch, Who::Both);
    } else if (dash_started && !dash_) {
        dash_ = 1;
        out.push_back({Event::Dash, Who::Both, 1});
    } else if (dash_) {
        if (++dash_ > kDashLongest) dash_ = 0;
        else if (dash_ % kDashRefresh == 1) out.push_back({Event::Dash, Who::Both, 1});
    }
    // The driller blowing up (both ride it): its first explosion a heavy
    // knock, the rest a beat; two at once are one.
    if (drill_exploded) {
        if (drill_blasted_) {
            feel(Event::Explosion, Who::Both);
        } else {
            drill_blasted_ = true;
            feel(Event::DrillBlast, Who::Both);
        }
    }
    // The driller: held while it drills. Not on the first frame of a scene;
    // and after kDrillLongest frames no more until it has stopped drilling.
    if (drill == kDrillDrilling && same_scene) {
        if (drill_ <= kDrillLongest && ++drill_ % kDrillRefresh == 1) out.push_back({Event::Drill, Who::Both, 1});
    } else {
        drill_ = 0;
    }
    drill_was_ = drill;
    // The machines that carry the two (kHeldObjects), held as the driller is.
    for (int i = 0; i < kHeldCount; ++i) {
        if (objects.held[i] && same_scene) {
            if (held_[i] <= kHeldLongest && ++held_[i] % kHeldRefresh == 1)
                out.push_back({kHeldObjects[i].event, Who::Both, 1});
        } else {
            held_[i] = 0;
        }
    }
    // What follows reads a level's RAM.
    if (!level_mode) {
        have_ = true;
        mode_ = mode;
        zone_ = zone;
        level_ = level;
        return out;
    }
    if (same_scene) {
        // Enemies: the score's rise, before the goal and its tally; the bonus
        // stage's 500 points are not one.
        if (!goal && score > score_ + bonus_score) {
            const uint32_t gained = score - score_ - bonus_score;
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
            // Sent away towards the screen, to come back: approach.
            if (now[i].state == kStateAway && now[i].object == chars_[i].object && chars_[i].state != kStateAway) {
                const uint16_t back = rd16(wram, now[i].object + kAwayReturn);
                if (back != 0 && back != 0xFFFF) feel(Event::Approach, Who(i));
            }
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
        // One of the two bouncing on the tether below the other, who holds
        // on: each time the tether catches it (kBounceForce).
        if ((flags & 0x05) == 0x05 && force != 0xFFFF && force_ < kBounceForce && force >= kBounceForce) {
            auto holds = [](uint8_t s) { return s == 0x02 || s == 0x20 || s == 0x26 || s == 0x28 || s == 0x32; };
            for (int i = 0; i < 2; ++i) {
                const Character& low = now[i];
                const Character& high = now[1 - i];
                if (low.state == kStateAir && holds(high.state) && low.y > high.y + kBounceBelow) {
                    feel(Event::Bounce, Who::Both);
                    break;
                }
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
    force_ = force == 0xFFFF ? 0x100 : force;
    chars_[0] = now[0];
    chars_[1] = now[1];
    return out;
}

} // namespace chaotix::rumble
