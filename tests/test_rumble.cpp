// Controller rumble (issue #194, frontend/rumble.h): the detector against
// work RAM laid out as a level in play, and what each setting asks the pads
// for. No ROM needed; the ROM tests in CMakeLists.txt (rumble_*) play it.
#include "frontend/rumble.h"

#include "runtime/system.h"
#include "test_framework.h"

#include <algorithm>
#include <memory>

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

} // namespace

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
    for (const Event e : {Event::Enemy, Event::Hurt, Event::Rings, Event::Tether}) {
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
