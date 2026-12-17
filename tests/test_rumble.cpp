// Controller rumble (issue #194, frontend/rumble.h): the detector against
// work RAM laid out as a level in play, and what each setting asks the pads
// for. No ROM needed; the ROM tests in CMakeLists.txt (rumble_*) play it.
#include "frontend/rumble.h"

#include "runtime/system.h"
#include "test_framework.h"

#include <algorithm>
#include <memory>
#include <string>

using namespace chaotix;
using rumble::Event;
using rumble::Who;

namespace {

constexpr uint32_t kPlayer = 0xAD48, kPartner = 0xAE08;

void wr16(Machine& m, uint32_t off, uint16_t v) {
    m.wram[off] = uint8_t(v >> 8);
    m.wram[off + 1] = uint8_t(v);
}
void wr32(Machine& m, uint32_t off, uint32_t v) {
    wr16(m, off, uint16_t(v >> 16));
    wr16(m, off + 2, uint16_t(v));
}

// BOTANIC BASE 1 in play, one player: both characters on the ground, both
// in play with the tether on, 10 rings, no score.
std::unique_ptr<Machine> level() {
    auto m = std::make_unique<Machine>();
    wr16(*m, rumble::kMode, rumble::kModeLevel);
    wr16(*m, rumble::kZone, 0);
    wr16(*m, rumble::kLevel, 1);
    wr16(*m, rumble::kPlayerObj, kPlayer);
    wr16(*m, rumble::kPartnerObj, kPartner);
    m->wram[rumble::kPartnerPad] = 0xFE;
    m->wram[rumble::kCombiFlags] = 0x05;
    m->wram[kPlayer + 7] = 0x02;
    m->wram[kPartner + 7] = 0x02;
    wr16(*m, rumble::kRings, 10);
    return m;
}

int count(const std::vector<rumble::Hit>& hits, Event e) {
    int n = 0;
    for (const rumble::Hit& h : hits) n += h.event == e;
    return n;
}

// Frames with nothing new in them: the events seen over all of them.
std::vector<rumble::Hit> run(rumble::Detector& d, const Machine& m, int frames) {
    std::vector<rumble::Hit> all;
    for (int i = 0; i < frames; ++i)
        for (const rumble::Hit& h : d.update(m)) all.push_back(h);
    return all;
}

// The sound request a kSites entry is told by, from the character `obj`.
rumble::SoundCall call(uint32_t from, uint8_t id, uint16_t obj = 0) { return {id, from, obj, obj}; }

std::vector<rumble::Hit> step(rumble::Detector& d, const Machine& m, std::vector<rumble::SoundCall> calls = {}) {
    return d.update(m.wram, m.zram, calls);
}

} // namespace

TEST(rumble, sounds_are_told_by_where_they_come_from) {
    auto m = level();
    rumble::Detector d;
    step(d, *m);
    // A spring under the partner, a monitor the player broke.
    auto hits = step(d, *m, {call(0x89AF4C, 0x2F, kPartner), call(0x894B94, 0x2E, kPlayer)});
    CHECK_EQ(hits.size(), size_t(2));
    CHECK(hits[0].event == Event::Spring);
    CHECK(hits[0].who == Who::Partner);
    CHECK(hits[1].event == Event::Monitor);
    CHECK(hits[1].who == Who::Player);
    // The same sound from anywhere else is nothing: 0x2F is also a jump's
    // sound, 0x2E the bonus stage's speed signs.
    CHECK(step(d, *m, {call(0x88B884, 0x2F, kPlayer), call(0x8BDAFE, 0x2E, kPlayer)}).empty());
    // Nor another id from the same place.
    CHECK(step(d, *m, {call(0x89AF4C, 0x30, kPlayer)}).empty());
    // A thrower in a6, everyone's warp.
    hits = step(d, *m, {{0x43, 0x88BD9C, 0, uint16_t(kPlayer)}, call(0x890DD8, 0x6D)});
    CHECK_EQ(hits.size(), size_t(2));
    CHECK(hits[0].event == Event::Throw);
    CHECK(hits[0].who == Who::Player);
    CHECK(hits[0].own_only);
    CHECK(hits[1].event == Event::Warp);
    CHECK(hits[1].who == Who::Both);
    // A character's event from an object neither character is: everyone's.
    hits = step(d, *m, {call(0x8A3A0E, 0x2F, 0xB488)});
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].who == Who::Both);
}

TEST(rumble, the_first_frame_ignores_the_sounds_before_it) {
    auto m = level();
    rumble::Detector d;
    CHECK(step(d, *m, {call(0x89AF4C, 0x2F, kPlayer)}).empty());
    CHECK_EQ(step(d, *m, {call(0x89AF4C, 0x2F, kPlayer)}).size(), size_t(1));
}

TEST(rumble, the_computers_partner_copying_is_not_felt) {
    // One player: the computer's partner revs a spin dash 16 frames after
    // the player; only the player's own is felt. Two players: each their own.
    const rumble::Hit mine{Event::Spindash, Who::Player, 1, true}, its{Event::Spindash, Who::Partner, 1, true};
    const auto L = rumble::Level::Light;
    auto r = rumble::route({its}, L, false);
    CHECK(r[0].none());
    CHECK(r[1].none());
    r = rumble::route({mine}, L, false);
    CHECK(!r[0].none());
    r = rumble::route({its}, L, true);
    CHECK(r[0].none());
    CHECK(!r[1].none());
    // A spring under the computer's partner is still felt (not own_only).
    r = rumble::route({{Event::Spring, Who::Partner, 1}}, L, false);
    CHECK(!r[0].none());
}

TEST(rumble, explosions_are_a_beat_not_a_buzz) {
    // A boss's explosions, one every 8 frames: felt every 16 at most
    // (cooldown 12), the same as one every 16.
    auto m = level();
    rumble::Detector d;
    step(d, *m);
    int felt = 0, last = -100, closest = 1000;
    for (int f = 0; f < 160; ++f) {
        std::vector<rumble::SoundCall> calls;
        if (f % 8 == 0) calls.push_back(call(0x8BCBDA, 0x40));
        if (count(step(d, *m, calls), Event::Explosion)) {
            ++felt;
            closest = std::min(closest, f - last);
            last = f;
        }
    }
    CHECK_EQ(felt, 10);
    CHECK(closest >= rumble::cooldown(Event::Explosion));
    // Two springs at once (both characters): one each, not one per call.
    const auto hits = step(d, *m, {call(0x89AF4C, 0x2F, kPlayer), call(0x89AF4C, 0x2F, kPlayer),
                                  call(0x89AF4C, 0x2F, kPartner)});
    CHECK_EQ(count(hits, Event::Spring), 2);
}

TEST(rumble, the_dash_panel_holds_until_the_launch) {
    auto m = level();
    wr16(*m, rumble::kZone, 7);  // the lobby
    wr16(*m, rumble::kLevel, 0);
    rumble::Detector d;
    step(d, *m);
    auto hits = step(d, *m, {call(0x8A8EBE, 0x4D)});
    CHECK_EQ(count(hits, Event::Dash), 1);
    // Held: a pulse every kDashRefresh frames, each lasting past the next.
    int pulses = 0;
    for (int f = 0; f < 100; ++f) pulses += count(step(d, *m), Event::Dash);
    CHECK_EQ(pulses, 100 / rumble::kDashRefresh);
    CHECK(int(rumble::pulse({Event::Dash, Who::Both, 1}, rumble::Level::Light).ms) >
          2 * rumble::kDashRefresh * 1000 / 60);
    // The launch: one pulse, and the hold ends.
    hits = step(d, *m, {call(0x8A8F16, 0x3C)});
    CHECK_EQ(count(hits, Event::Launch), 1);
    CHECK_EQ(count(hits, Event::Dash), 0);
    CHECK(run(d, *m, 50).empty());
}

TEST(rumble, the_dash_panel_stops_on_a_pause_a_new_scene_or_in_time) {
    for (const int how : {0, 1, 2, 3}) {
        auto m = level();
        rumble::Detector d;
        step(d, *m);
        step(d, *m, {call(0x8A8EBE, 0x4D)});
        if (how == 0) m->zram[rumble::kZ80Paused] = 2;
        if (how == 1) wr16(*m, rumble::kLevel, 2);
        if (how == 2) d.reset();
        int pulses = 0;
        for (int f = 0; f < rumble::kDashLongest + 50; ++f) pulses += count(step(d, *m), Event::Dash);
        if (how == 0) m->zram[rumble::kZ80Paused] = 0;
        if (how == 3)
            CHECK_EQ(pulses, rumble::kDashLongest / rumble::kDashRefresh - 1);  // after the first; then no more
        else
            CHECK_EQ(pulses, 0);
        CHECK_EQ(count(run(d, *m, 50), Event::Dash), 0);
    }
}

namespace {

// TECHNO TOWER 5 with its driller among the level's objects: the list at
// FFE02C holds another object first, then the driller, in `state`.
constexpr uint32_t kDriller = 0xAE88, kOther = 0xB3C8;

std::unique_ptr<Machine> techno_tower(uint16_t state) {
    auto m = level();
    wr16(*m, rumble::kZone, 3);
    wr16(*m, rumble::kLevel, 5);
    wr16(*m, rumble::kObjectList, uint16_t(kOther));
    wr16(*m, kOther + 6, 0x01D0);  // a block of the wall
    wr16(*m, kOther, uint16_t(kDriller));
    wr16(*m, kDriller + 6, rumble::kDrillObject);
    wr16(*m, kDriller + rumble::kDrillState, state);
    wr16(*m, kDriller, 0);
    return m;
}

void drill_state(Machine& m, uint16_t state) { wr16(m, kDriller + rumble::kDrillState, state); }

rumble::SoundCall drill_explosion() { return call(rumble::kExplosionSite, rumble::kDrillExplosion, 0xCBD0); }

} // namespace

TEST(rumble, the_driller_holds_while_it_drills) {
    auto m = techno_tower(0x0C);  // driving towards the wall: nothing
    rumble::Detector d;
    CHECK(run(d, *m, 30).empty());
    drill_state(*m, rumble::kDrillDrilling);
    auto hits = step(d, *m);
    CHECK_EQ(count(hits, Event::Drill), 1);
    CHECK(hits[0].who == Who::Both);
    // Held: a pulse every kDrillRefresh frames, each lasting past the next
    // (a pass may run two frames), and not much longer.
    int pulses = 0;
    for (int f = 0; f < 100; ++f) pulses += count(step(d, *m), Event::Drill);
    CHECK_EQ(pulses, 100 / rumble::kDrillRefresh);
    const rumble::Pulse p = rumble::pulse({Event::Drill, Who::Both, 1}, rumble::Level::Light);
    CHECK(int(p.ms) > 2 * rumble::kDrillRefresh * 1000 / 60);
    CHECK(int(p.ms) <= 10 * 1000 / 60);
    // Low to moderate: below a hit.
    const rumble::Pulse hurt = rumble::pulse({Event::Hurt, Who::Player, 1}, rumble::Level::Light);
    CHECK(p.low < hurt.low);
    // The wall gone, it breaks down: no more at once.
    drill_state(*m, rumble::kDrillBreaking);
    CHECK_EQ(count(run(d, *m, 50), Event::Drill), 0);
    drill_state(*m, 0x18);  // a wreck
    CHECK(run(d, *m, 50).empty());
}

TEST(rumble, the_driller_stops_on_a_pause_a_new_scene_its_end_or_in_time) {
    for (const int how : {0, 1, 2, 3, 4, 5}) {
        auto m = techno_tower(0x0C);
        rumble::Detector d;
        run(d, *m, 2);
        drill_state(*m, rumble::kDrillDrilling);
        CHECK_EQ(count(step(d, *m), Event::Drill), 1);
        if (how == 0) m->zram[rumble::kZ80Paused] = 2;
        if (how == 1) wr16(*m, rumble::kLevel, 4);
        if (how == 2) d.reset();
        if (how == 3) wr16(*m, kOther, 0);           // gone from the list
        if (how == 4) wr16(*m, kDriller + 6, 0x01D0);  // its slot now another object
        int pulses = 0;
        for (int f = 0; f < rumble::kDrillLongest + 50; ++f) pulses += count(step(d, *m), Event::Drill);
        if (how == 0) {
            // Paused: none; unpaused, it goes on (the first frame only looks).
            CHECK_EQ(pulses, 0);
            m->zram[rumble::kZ80Paused] = 0;
            CHECK_EQ(count(run(d, *m, 2), Event::Drill), 1);
        } else if (how == 1 || how == 2) {
            // A new scene or a reset: the first frame only looks, then on
            // (the state still says drilling), until its time is up.
            CHECK_EQ(pulses, rumble::kDrillLongest / rumble::kDrillRefresh + 1);
        } else if (how == 5) {
            CHECK_EQ(pulses, rumble::kDrillLongest / rumble::kDrillRefresh);  // after the first; then no more
        } else {
            CHECK_EQ(pulses, 0);
        }
        if (how == 5) {
            CHECK_EQ(count(run(d, *m, 200), Event::Drill), 0);  // never for ever
            // Stopped and started again: held again.
            drill_state(*m, 0x0C);
            step(d, *m);
            drill_state(*m, rumble::kDrillDrilling);
            CHECK_EQ(count(step(d, *m), Event::Drill), 1);
        }
    }
}

TEST(rumble, the_driller_blows_up_once_then_a_beat) {
    auto m = techno_tower(rumble::kDrillDrilling);
    rumble::Detector d;
    run(d, *m, 2);
    drill_state(*m, rumble::kDrillBreaking);
    step(d, *m);
    // Its explosions, one every 30 frames: the first a heavy knock, the rest
    // a boss's explosion's beat; each once, however many at once.
    auto hits = step(d, *m, {drill_explosion(), drill_explosion()});
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].event == Event::DrillBlast);
    CHECK(hits[0].who == Who::Both);
    const rumble::Pulse blast = rumble::pulse(hits[0], rumble::Level::Light);
    const rumble::Pulse beat = rumble::pulse({Event::Explosion, Who::Both, 1}, rumble::Level::Light);
    CHECK(blast.low > beat.low);
    CHECK(blast.ms > beat.ms);
    for (int i = 0; i < 4; ++i) {
        CHECK(run(d, *m, 29).empty());
        hits = step(d, *m, {drill_explosion(), drill_explosion()});
        CHECK_EQ(hits.size(), size_t(1));
        CHECK(hits[0].event == Event::Explosion);
    }
    // The last comes as it turns into a wreck; after that the same sound
    // (another explosion nearby) is not the driller's.
    CHECK(run(d, *m, 29).empty());
    drill_state(*m, 0x18);
    CHECK_EQ(count(step(d, *m, {drill_explosion()}), Event::Explosion), 1);
    for (int i = 0; i < 3; ++i) {
        run(d, *m, 30);
        CHECK(step(d, *m, {drill_explosion()}).empty());
    }
}

TEST(rumble, explosions_are_not_a_driller_without_one) {
    // TECHNO TOWER 4's missile turret: the same sound from the same place,
    // with no driller, or one that is not breaking down.
    for (const int how : {0, 1, 2}) {
        auto m = how == 0 ? level() : techno_tower(how == 1 ? uint16_t(0) : rumble::kDrillDrilling);
        rumble::Detector d;
        run(d, *m, 2);
        int felt = 0;
        for (int f = 0; f < 120; ++f) {
            const auto hits = step(d, *m, f % 10 == 0 ? std::vector<rumble::SoundCall>{drill_explosion()}
                                                      : std::vector<rumble::SoundCall>{});
            felt += count(hits, Event::DrillBlast) + count(hits, Event::Explosion);
        }
        CHECK_EQ(felt, 0);
    }
    // A broken list (one that loops) does not hold the detector up.
    auto m = level();
    wr16(*m, rumble::kObjectList, uint16_t(kOther));
    wr16(*m, kOther, uint16_t(kOther));
    rumble::Detector d;
    CHECK(run(d, *m, 3).empty());
}

TEST(rumble, the_driller_is_felt_by_both_who_ride_it) {
    // Both ride it: player 1 alone, both players with two, and each machine
    // in netplay.
    const std::vector<rumble::Hit> hits{{Event::Drill, Who::Both, 1}};
    const auto L = rumble::Level::Light;
    auto r = rumble::route(hits, L, false);
    CHECK(!r[0].none());
    CHECK(r[1].none());
    r = rumble::route(hits, L, true);
    CHECK(!r[0].none());
    CHECK(!r[1].none());
    for (const int side : {0, 1}) CHECK(!rumble::route(hits, L, false, side)[0].none());
    CHECK(rumble::route({{Event::DrillBlast, Who::Both, 1}}, rumble::Level::Off, true)[0].none());
}

TEST(rumble, sent_towards_the_screen_is_felt_away_for_good_is_not) {
    for (const uint16_t back : {uint16_t(0x0400), uint16_t(0xFFFF), uint16_t(0)}) {
        auto m = level();
        rumble::Detector d;
        run(d, *m, 2);
        m->wram[kPartner + 7] = rumble::kStateAway;
        wr16(*m, kPartner + rumble::kAwayReturn, back);
        const auto hits = d.update(*m);
        // 0x400: thrown out by the player's hit, coming back; -1 the Combi
        // Catcher's or SOLO's; 0 a jump into a giant ring (felt as a warp).
        CHECK_EQ(count(hits, Event::Approach), back == 0x0400 ? 1 : 0);
        if (back == 0x0400) CHECK(hits[0].who == Who::Partner);
        CHECK(run(d, *m, 30).empty());  // away a while: once
    }
}

TEST(rumble, the_special_and_bonus_stages_are_felt_from_any_mode) {
    for (const uint16_t mode : {rumble::kModeLevel, rumble::kModeSpecial, rumble::kModeBonus}) {
        auto m = level();
        wr16(*m, rumble::kMode, mode);
        rumble::Detector d;
        step(d, *m);
        const auto hits = step(d, *m, {call(0x885BA2, 0x3A), call(0x885BA2, 0x2C), call(0x8BDA60, 0x2C),
                                       call(0x885BA2, 0x47)});
        CHECK_EQ(count(hits, Event::Bumper), 1);
        CHECK_EQ(count(hits, Event::Mine), 1);  // two mines at once, one pulse
        CHECK_EQ(count(hits, Event::Leave), 1);
        // The special stage's other sounds (rings, a jump) are not felt.
        CHECK(step(d, *m, {call(0x885BA2, 0x2D), call(0x885BA2, 0x44)}).empty());
    }
    // Not in the demo, the menus, or paused.
    for (const int how : {0, 1, 2, 3}) {
        auto m = level();
        if (how == 0) wr16(*m, rumble::kMode, 0x38);
        if (how == 1) m->wram[rumble::kCombiFlags] |= 0x80;
        if (how == 2) wr16(*m, rumble::kMode, 0x08);
        if (how == 3) m->zram[rumble::kZ80Paused] = 2;
        rumble::Detector d;
        for (int f = 0; f < 5; ++f)
            CHECK(step(d, *m, {call(0x89AF4C, 0x2F, kPlayer), call(0x885BA2, 0x3A), call(0x8BCBDA, 0x40),
                               call(0x8A8EBE, 0x4D), call(0x8A96E2, 0x38)}).empty());
    }
}

TEST(rumble, the_bonus_stages_points_are_not_an_enemy) {
    auto m = level();
    rumble::Detector d;
    step(d, *m);
    wr32(*m, rumble::kScore, rumble::kBonusScore);
    // Its monitor, felt as one.
    auto points = step(d, *m, {call(rumble::kBonusScoreItem, 0x2E)});
    CHECK_EQ(points.size(), size_t(1));
    CHECK(points[0].event == Event::Monitor);
    // An enemy in the same frame still is.
    wr32(*m, rumble::kScore, 2 * rumble::kBonusScore + 100);
    const auto hits = step(d, *m, {call(rumble::kBonusScoreItem, 0x2E)});
    CHECK_EQ(count(hits, Event::Enemy), 1);
}

TEST(rumble, every_event_has_a_name) {
    for (int i = 0; i < rumble::kEventCount; ++i) CHECK(std::string(rumble::event_name(Event(i))) != "?");
}

TEST(rumble, the_first_frame_only_looks) {
    // A level already under way (score, a character hurt, the ring taut) is
    // not felt when the detector first sees it: only what changes after.
    auto m = level();
    wr32(*m, rumble::kScore, 5000);
    m->wram[kPlayer + 7] = rumble::kStateHurt;
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    rumble::Detector d;
    CHECK(run(d, *m, 10).empty());
}

TEST(rumble, an_enemy_is_felt_once) {
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    wr32(*m, rumble::kScore, 100);
    auto hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].event == Event::Enemy);
    CHECK(hits[0].who == Who::Both);
    CHECK_EQ(hits[0].amount, 1);
    CHECK(run(d, *m, 30).empty());  // the score stays: nothing more
    // Two at once, then a boss's 10000.
    wr32(*m, rumble::kScore, 300);
    hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK_EQ(hits[0].amount, 2);
    wr32(*m, rumble::kScore, 10300);
    hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK_EQ(hits[0].amount, rumble::kBossEnemies);
}

TEST(rumble, the_results_tally_is_not_an_enemy) {
    // Past the goal the score counts up the bonuses, many frames running.
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    m->wram[rumble::kGoal] = 0xFF;
    uint32_t score = 0;
    for (int i = 0; i < 60; ++i) {
        score += 100;
        wr32(*m, rumble::kScore, score);
        CHECK(d.update(*m).empty());
    }
}

TEST(rumble, a_hit_is_felt_once_and_by_whom) {
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    // The player is hit with no rings to lose.
    wr16(*m, rumble::kRings, 0);
    run(d, *m, 1);
    m->wram[kPlayer + 7] = rumble::kStateHurt;
    auto hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].event == Event::Hurt);
    CHECK(hits[0].who == Who::Player);
    CHECK(run(d, *m, 40).empty());  // hurt for a while: still one
    m->wram[kPlayer + 7] = 0x02;
    CHECK(run(d, *m, 5).empty());
    // Then the partner.
    m->wram[kPartner + 7] = rumble::kStateHurt;
    hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].who == Who::Partner);
}

TEST(rumble, rings_lost_to_a_hit_come_with_it) {
    auto m = level();
    wr16(*m, rumble::kRings, 20);
    rumble::Detector d;
    run(d, *m, 2);
    m->wram[kPlayer + 7] = rumble::kStateHurt;
    wr16(*m, rumble::kRings, 0);
    const auto hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(2));
    CHECK_EQ(count(hits, Event::Hurt), 1);
    CHECK_EQ(count(hits, Event::Rings), 1);
    for (const rumble::Hit& h : hits)
        if (h.event == Event::Rings) CHECK_EQ(h.amount, 20);
    CHECK(run(d, *m, 30).empty());
}

TEST(rumble, rings_spent_are_not_lost) {
    // CALL's ten rings (the count may go below zero), CHAOS FORMS' ring a
    // second: no one is hurt, so nothing is felt.
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    wr16(*m, rumble::kRings, 0);
    CHECK(d.update(*m).empty());
    wr16(*m, rumble::kRings, uint16_t(-10));
    CHECK(d.update(*m).empty());
}

TEST(rumble, a_new_partner_is_not_hurt) {
    // The Combi Catcher puts a new partner in play: another object, which
    // may be in any state; it is a new character, not a hit.
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    wr16(*m, rumble::kPartnerObj, 0xAEC8);
    m->wram[0xAEC8 + 7] = rumble::kStateHurt;
    CHECK(d.update(*m).empty());
}

TEST(rumble, the_tether_is_felt_going_up_not_held) {
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    // Pulled a little (walking with the partner behind): nothing.
    wr16(*m, rumble::kTetherForce, 0x0081);
    CHECK(d.update(*m).empty());
    // Hard: band 1, then 2, then past the limit, felt as each comes.
    wr16(*m, rumble::kTetherForce, rumble::kTetherBands[0]);
    auto hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].event == Event::Tether);
    CHECK_EQ(hits[0].amount, 1);
    wr16(*m, rumble::kTetherForce, 0x0100);
    hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK_EQ(hits[0].amount, 2);
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    hits = d.update(*m);
    CHECK_EQ(hits.size(), size_t(1));
    CHECK_EQ(hits[0].amount, 3);
    // Held there: nothing more.
    CHECK(run(d, *m, 100).empty());
    // Eased off and pulled again long after: felt again.
    wr16(*m, rumble::kTetherForce, 0x0040);
    CHECK(d.update(*m).empty());
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    CHECK_EQ(count(d.update(*m), Event::Tether), 1);
    // Eased off and pulled again at once: not until kTetherCooldown frames
    // after that pulse.
    wr16(*m, rumble::kTetherForce, 0x0040);
    CHECK(d.update(*m).empty());
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    CHECK(d.update(*m).empty());  // within kTetherCooldown of the last
    wr16(*m, rumble::kTetherForce, 0x0040);
    CHECK(run(d, *m, rumble::kTetherCooldown).empty());
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    CHECK_EQ(count(d.update(*m), Event::Tether), 1);
}

TEST(rumble, no_tether_without_both_in_play) {
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    m->wram[rumble::kCombiFlags] = 0x04;  // the partner away
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    CHECK(d.update(*m).empty());
}

TEST(rumble, nothing_while_paused_and_nothing_of_it_after) {
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    m->zram[rumble::kZ80Paused] = 2;
    wr32(*m, rumble::kScore, 100);
    m->wram[kPlayer + 7] = rumble::kStateHurt;
    wr16(*m, rumble::kTetherForce, 0xFFFF);
    CHECK(run(d, *m, 30).empty());
    // Unpaused: what changed meanwhile is where it starts from.
    m->zram[rumble::kZ80Paused] = 0;
    CHECK(run(d, *m, 30).empty());
}

TEST(rumble, nothing_in_the_demo_or_off_the_level) {
    for (const int how : {0, 1, 2, 3, 4}) {
        auto m = level();
        if (how == 0) wr16(*m, rumble::kMode, 0x38);                  // the attract demo
        if (how == 1) m->wram[rumble::kCombiFlags] |= 0x80;           // its scripted buttons
        if (how == 2) wr16(*m, rumble::kMode, 0x08);                  // the title and menus
        if (how == 3) wr16(*m, rumble::kMode, 0x48);                  // a selection screen
        if (how == 4) wr16(*m, rumble::kMode, 0x20);                  // a special stage
        rumble::Detector d;
        run(d, *m, 2);
        wr32(*m, rumble::kScore, 100);
        wr16(*m, rumble::kRings, 0);
        m->wram[kPlayer + 7] = rumble::kStateHurt;
        wr16(*m, rumble::kTetherForce, 0xFFFF);
        CHECK(run(d, *m, 5).empty());
    }
}

TEST(rumble, a_new_scene_starts_again) {
    // The next level: the score carried over, rings back to 0, characters
    // made again. None of it is felt.
    auto m = level();
    wr16(*m, rumble::kRings, 30);
    rumble::Detector d;
    run(d, *m, 2);
    wr16(*m, rumble::kLevel, 2);
    wr16(*m, rumble::kRings, 0);
    wr32(*m, rumble::kScore, 12345);
    CHECK(d.update(*m).empty());
    CHECK(run(d, *m, 5).empty());
}

TEST(rumble, reset_forgets_the_last_frame) {
    // A save state loaded: a jump in time, not a hit.
    auto m = level();
    rumble::Detector d;
    run(d, *m, 2);
    d.reset();
    wr32(*m, rumble::kScore, 100);
    m->wram[kPlayer + 7] = rumble::kStateHurt;
    CHECK(d.update(*m).empty());
}

TEST(rumble, off_asks_nothing_strong_asks_more) {
    for (int i = 0; i < rumble::kEventCount; ++i) {
        const Event e = Event(i);
        const rumble::Hit h{e, Who::Player, e == Event::Rings ? 20 : 1};
        CHECK(rumble::pulse(h, rumble::Level::Off).none());
        const rumble::Pulse light = rumble::pulse(h, rumble::Level::Light);
        const rumble::Pulse strong = rumble::pulse(h, rumble::Level::Strong);
        CHECK(!light.none());
        CHECK(strong.low >= light.low);
        CHECK(strong.high >= light.high);
        CHECK(std::max(strong.low, strong.high) > std::max(light.low, light.high));
        CHECK(strong.ms > light.ms);
        // Short: none of them keeps going.
        CHECK(strong.ms <= 600);
    }
    // The tether is lighter than a hit.
    const rumble::Pulse pull = rumble::pulse({Event::Tether, Who::Both, 3}, rumble::Level::Light);
    const rumble::Pulse hurt = rumble::pulse({Event::Hurt, Who::Player, 1}, rumble::Level::Light);
    CHECK(pull.low < hurt.low);
    CHECK(pull.ms < hurt.ms);
    // OFF: whatever happened, nothing is routed anywhere.
    const std::vector<rumble::Hit> all{{Event::Hurt, Who::Player, 1}, {Event::Enemy, Who::Both, 1}};
    for (const rumble::Pulse& p : rumble::route(all, rumble::Level::Off, true)) CHECK(p.none());
}

TEST(rumble, each_player_feels_their_own) {
    const rumble::Hit player{Event::Hurt, Who::Player, 1}, partner{Event::Hurt, Who::Partner, 1},
        both{Event::Enemy, Who::Both, 1};
    const auto L = rumble::Level::Light;
    // One player: everything on player 1's pads.
    auto r = rumble::route({partner}, L, false);
    CHECK(!r[0].none());
    CHECK(r[1].none());
    // Two: the partner's hit is player 2's, the player's player 1's, an
    // enemy both of theirs.
    r = rumble::route({partner}, L, true);
    CHECK(r[0].none());
    CHECK(!r[1].none());
    r = rumble::route({player}, L, true);
    CHECK(!r[0].none());
    CHECK(r[1].none());
    r = rumble::route({both}, L, true);
    CHECK(!r[0].none());
    CHECK(!r[1].none());
    // Netplay: only this side's character, on its own (player 1) pads.
    r = rumble::route({partner}, L, true, 0);
    CHECK(r[0].none());
    CHECK(r[1].none());
    r = rumble::route({partner}, L, true, 1);
    CHECK(!r[0].none());
    CHECK(r[1].none());
    r = rumble::route({both}, L, true, 1);
    CHECK(!r[0].none());
    // A hit that also loses rings: one pulse, the stronger of each.
    const rumble::Hit rings{Event::Rings, Who::Player, 30};
    r = rumble::route({player, rings}, L, false);
    const rumble::Pulse a = rumble::pulse(player, L), b = rumble::pulse(rings, L);
    CHECK_EQ(r[0].low, std::max(a.low, b.low));
    CHECK_EQ(r[0].high, std::max(a.high, b.high));
    CHECK_EQ(r[0].ms, std::max(a.ms, b.ms));
}

TEST(rumble, the_device_vibrator_only_when_no_pad_of_player_1_took_it) {
    // Issue #194: the AYN Thor's built-in controls are a pad with no motors of
    // its own (SDL refuses to rumble it), so on Android player 1's pulse goes
    // to the device's vibrator, as with a phone's touch screen and no pad.
    CHECK(rumble::use_device_vibrator(0, 0, true));
    // A pad with motors (the Thor with an Xbox pad as well): the pad's alone.
    CHECK(!rumble::use_device_vibrator(0, 1, true));
    CHECK(!rumble::use_device_vibrator(0, 2, true));
    // Player 2's pads are theirs; the device is player 1's.
    CHECK(!rumble::use_device_vibrator(1, 0, true));
    // A computer: only pads, as before, motors or not.
    CHECK(!rumble::use_device_vibrator(0, 0, false));
    CHECK(!rumble::use_device_vibrator(0, 1, false));
    CHECK(!rumble::use_device_vibrator(1, 0, false));
}

TEST(rumble, the_menu_sample_is_a_hit_and_nothing_when_off) {
    CHECK(rumble::sample(rumble::Level::Off).none());
    const rumble::Pulse light = rumble::sample(rumble::Level::Light), strong = rumble::sample(rumble::Level::Strong);
    CHECK(!light.none());
    CHECK(strong.low > light.low);
    CHECK(strong.ms > light.ms);
    const rumble::Pulse hurt = rumble::pulse({Event::Hurt, Who::Player, 1}, rumble::Level::Light);
    CHECK_EQ(light.low, hurt.low);
    CHECK_EQ(light.high, hurt.high);
    CHECK_EQ(light.ms, hurt.ms);
}

TEST(rumble, setting_names) {
    CHECK(rumble::parse_level("Light") == rumble::Level::Light);
    CHECK(rumble::parse_level("STRONG") == rumble::Level::Strong);
    CHECK(rumble::parse_level(" off ") == rumble::Level::Off);
    CHECK(rumble::parse_level("2") == rumble::Level::Strong);
    CHECK(rumble::parse_level("loud") == rumble::Level::Off);
    CHECK(rumble::parse_level(nullptr) == rumble::Level::Off);
    for (int i = 0; i < rumble::kLevelCount; ++i)
        CHECK(rumble::parse_level(rumble::level_name(rumble::Level(i))) == rumble::Level(i));
}

namespace {

// A level whose list of objects (FFE02C) holds one object, `id`, its state
// word at `at`.
constexpr uint32_t kMachine = 0xB208;

std::unique_ptr<Machine> machine(uint16_t id, uint32_t at, uint16_t state) {
    auto m = level();
    wr16(*m, rumble::kObjectList, uint16_t(kMachine));
    wr16(*m, kMachine, 0);
    wr16(*m, kMachine + 6, id);
    wr16(*m, kMachine + at, state);
    return m;
}

} // namespace

TEST(rumble, machines_that_carry_the_two_hold_while_they_move) {
    struct Case {
        uint16_t id;
        uint32_t at;
        uint16_t moving, still;
        Event event;
    };
    const Case cases[] = {
        {0x0084, 0x2A, 0x0C, 0x08, Event::Lift}, {0x0084, 0x2A, 0x24, 0x00, Event::Lift},
        {0x0234, 0x2C, 0x18, 0x1C, Event::Ships}, {0x0234, 0x2C, 0x14, 0x08, Event::Ships},
        {0x001C, 0x2A, 0x08, 0x04, Event::Saucer}, {0x001C, 0x2A, 0x18, 0x14, Event::Saucer},
    };
    for (const Case& c : cases) {
        auto m = machine(c.id, c.at, c.still);
        rumble::Detector d;
        CHECK(run(d, *m, 50).empty());
        wr16(*m, kMachine + c.at, c.moving);
        auto hits = d.update(*m);
        CHECK_EQ(hits.size(), size_t(1));
        CHECK(hits[0].event == c.event);
        CHECK(hits[0].who == Who::Both);
        int pulses = 0;
        for (int f = 0; f < 100; ++f) pulses += count(d.update(*m), c.event);
        CHECK_EQ(pulses, 100 / rumble::kHeldRefresh);
        const rumble::Pulse p = rumble::pulse({c.event, Who::Both, 1}, rumble::Level::Light);
        CHECK(int(p.ms) > 2 * rumble::kHeldRefresh * 1000 / 60);
        // Light: no stronger than the driller.
        const rumble::Pulse drill = rumble::pulse({Event::Drill, Who::Both, 1}, rumble::Level::Light);
        CHECK(p.low <= drill.low);
        CHECK(p.high <= drill.high);
        // Stopped: nothing more. Another object's state the same: nothing.
        wr16(*m, kMachine + c.at, c.still);
        CHECK(run(d, *m, 50).empty());
        wr16(*m, kMachine + 6, 0x0128 + 4);
        wr16(*m, kMachine + c.at, c.moving);
        CHECK(run(d, *m, 50).empty());
    }
}

TEST(rumble, a_machine_stops_on_a_new_scene_a_pause_or_in_time) {
    for (const int how : {0, 1, 2}) {
        auto m = machine(0x0084, 0x2A, 0x0C);
        rumble::Detector d;
        step(d, *m);
        CHECK_EQ(count(step(d, *m), Event::Lift), 1);
        if (how == 0) wr16(*m, rumble::kLevel, 2);
        if (how == 1) m->zram[rumble::kZ80Paused] = 2;
        int pulses = 0;
        for (int f = 0; f < rumble::kHeldLongest + 50; ++f) pulses += count(step(d, *m), Event::Lift);
        if (how == 0) CHECK_EQ(pulses, rumble::kHeldLongest / rumble::kHeldRefresh + 1);  // its first frame only looks, then all of it
        if (how == 1) CHECK_EQ(pulses, 0);
        if (how == 2) CHECK_EQ(pulses, rumble::kHeldLongest / rumble::kHeldRefresh);
        if (how == 2) CHECK(run(d, *m, 200).empty());  // never for ever
    }
}

TEST(rumble, the_weighted_spring_holds_while_both_press_it_then_throws) {
    auto m = machine(0x0038, 0x2A, 0x00);
    rumble::Detector d;
    run(d, *m, 2);
    // Pressed (4) with one on it: rising back, nothing.
    wr16(*m, kMachine + 0x2A, 0x04);
    m->wram[kMachine + rumble::kRidersAt] = 1;
    CHECK(run(d, *m, 30).empty());
    // Both on it: it sinks, held.
    m->wram[kMachine + rumble::kRidersAt] = 2;
    CHECK_EQ(count(run(d, *m, 32), Event::Press), 32 / rumble::kHeldRefresh);
    // Thrown up: a launch, and the press is over.
    wr16(*m, kMachine + 0x2A, 0x08);
    const auto hits = step(d, *m, {call(0x89DCF2, 0x52)});
    CHECK_EQ(count(hits, Event::Launch), 1);
    CHECK_EQ(count(hits, Event::Press), 0);
    CHECK(run(d, *m, 30).empty());
    // Its pressed sound (0x51) is not a launch.
    CHECK(step(d, *m, {call(0x89DC02, 0x51)}).empty());
}

TEST(rumble, a_switch_is_felt_once_a_press) {
    auto m = level();
    rumble::Detector d;
    step(d, *m);
    // A wall button held 40 frames sounds every frame: one click.
    int clicks = 0;
    for (int f = 0; f < 40; ++f) clicks += count(step(d, *m, {call(0x89FDDC, 0x4A)}), Event::Switch);
    CHECK_EQ(clicks, 1);
    // Let go, then pressed again: another.
    CHECK(run(d, *m, rumble::kSwitchGap).empty());
    auto hits = step(d, *m, {call(0x89FDDC, 0x4A)});
    CHECK_EQ(count(hits, Event::Switch), 1);
    CHECK(hits[0].who == Who::Both);
    // A switch that stays down, MARINA MADNESS's: one.
    run(d, *m, rumble::kSwitchGap);
    CHECK_EQ(count(step(d, *m, {call(0x8A5870, 0x4A)}), Event::Switch), 1);
    // 0x4A from what is no switch: nothing.
    run(d, *m, rumble::kSwitchGap);
    CHECK(step(d, *m, {call(0x89357A, 0x4A), call(0x8A8C1A, 0x4A), call(0x8A8C30, 0x4A)}).empty());
    // Slight: lighter than a spring.
    const rumble::Pulse click = rumble::pulse({Event::Switch, Who::Both, 1}, rumble::Level::Light);
    const rumble::Pulse spring = rumble::pulse({Event::Spring, Who::Both, 1}, rumble::Level::Light);
    CHECK(click.low <= spring.low);
    CHECK(click.high < spring.high);
    CHECK(click.ms < spring.ms);
}

TEST(rumble, the_bonus_stages_springs_and_monitors) {
    auto m = level();
    rumble::Detector d;
    step(d, *m);
    auto hits = step(d, *m, {call(0x8BD9B0, 0x2F), call(0x8BDAB0, 0x2D)});
    CHECK_EQ(count(hits, Event::Spring), 1);
    CHECK_EQ(count(hits, Event::Monitor), 1);
    run(d, *m, 10);
    CHECK_EQ(count(step(d, *m, {call(0x8BDB70, 0x5E)}), Event::Monitor), 1);
    run(d, *m, 10);
    CHECK_EQ(count(step(d, *m, {call(0x8BDBA0, 0x5E)}), Event::Monitor), 1);
    // Its signs and blue blocks: nothing.
    run(d, *m, 10);
    CHECK(step(d, *m, {call(0x8BDAFE, 0x2E), call(0x8BDB1A, 0x2E), call(0x8BDB58, 0x31)}).empty());
}

TEST(rumble, bouncing_on_the_tether_below_the_other) {
    // The partner in the air 0x40 below the player, who climbs a wall.
    auto hanging = [] {
        auto m = level();
        m->wram[kPlayer + 7] = 0x26;
        wr16(*m, kPlayer + rumble::kObjY, 0x0660);
        m->wram[kPartner + 7] = rumble::kStateAir;
        wr16(*m, kPartner + rumble::kObjY, 0x06A0);
        return m;
    };
    {
        auto m = hanging();
        rumble::Detector d;
        run(d, *m, 2);
        // The tether catches it: one bounce, not again while it pulls.
        wr16(*m, rumble::kTetherForce, 0x0009);
        CHECK(d.update(*m).empty());
        wr16(*m, rumble::kTetherForce, 0x0029);
        auto hits = d.update(*m);
        CHECK_EQ(hits.size(), size_t(1));
        CHECK(hits[0].event == Event::Bounce);
        CHECK(hits[0].who == Who::Both);
        CHECK(run(d, *m, 10).empty());
        // Slack, and caught again some 37 frames later: another.
        wr16(*m, rumble::kTetherForce, 0);
        CHECK(run(d, *m, 25).empty());
        wr16(*m, rumble::kTetherForce, 0x0019);
        CHECK_EQ(count(d.update(*m), Event::Bounce), 1);
        // Too soon after: not.
        wr16(*m, rumble::kTetherForce, 0);
        d.update(*m);
        wr16(*m, rumble::kTetherForce, 0x0019);
        CHECK(d.update(*m).empty());
        // The player below the partner, who stands on a ledge: the same.
        m->wram[kPlayer + 7] = rumble::kStateAir;
        wr16(*m, kPlayer + rumble::kObjY, 0x06A0);
        m->wram[kPartner + 7] = 0x02;
        wr16(*m, kPartner + rumble::kObjY, 0x0660);
        wr16(*m, rumble::kTetherForce, 0);
        run(d, *m, rumble::kBounceGap);
        wr16(*m, rumble::kTetherForce, 0x0019);
        CHECK_EQ(count(d.update(*m), Event::Bounce), 1);
    }
    // Not: side by side, jumping (4), both in the air, or without the tether.
    for (const int how : {0, 1, 2, 3}) {
        auto m = hanging();
        if (how == 0) wr16(*m, kPartner + rumble::kObjY, 0x0670);
        if (how == 1) m->wram[kPartner + 7] = 0x04;
        if (how == 2) m->wram[kPlayer + 7] = rumble::kStateAir;
        if (how == 3) m->wram[rumble::kCombiFlags] = 0x01;
        rumble::Detector d;
        run(d, *m, 2);
        wr16(*m, rumble::kTetherForce, 0x0029);
        CHECK_EQ(count(d.update(*m), Event::Bounce), 0);
    }
}

TEST(rumble, the_small_bridge_giving_way) {
    auto m = level();
    rumble::Detector d;
    step(d, *m);
    const auto hits = step(d, *m, {call(0x89AE06, 0x31)});
    CHECK_EQ(hits.size(), size_t(1));
    CHECK(hits[0].event == Event::Crumble);
    CHECK(hits[0].who == Who::Both);
    // 0x31 from the bonus stage's blue blocks, or the other breaking things: nothing.
    run(d, *m, 10);
    CHECK(step(d, *m, {call(0x8BDB58, 0x31), call(0x8985F4, 0x31), call(0x8984EC, 0x31)}).empty());
    const rumble::Pulse crack = rumble::pulse({Event::Crumble, Who::Both, 1}, rumble::Level::Light);
    const rumble::Pulse boss = rumble::pulse({Event::Enemy, Who::Both, rumble::kBossEnemies}, rumble::Level::Light);
    CHECK(crack.low < boss.low);
    CHECK(crack.ms < 100);
}
