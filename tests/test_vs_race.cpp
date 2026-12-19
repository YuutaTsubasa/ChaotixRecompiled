// VS RACE (issue #203) without the ROM: the referee (frontend/vs_race.h) --
// start, finish, winner, tie, leaving, a level ended without the goal -- the
// split screen's layout, and the link that carries a player's start and pads
// to the other side (net/vs_link.h), over the in-process network with
// latency, jitter and loss. The ROM tests in CMakeLists.txt (vs_race_*) race
// the real game, locally, over the in-process network and over UDP.
#include "frontend/vs_race.h"
#include "net/loopback.h"
#include "net/vs_link.h"
#include "runtime/system.h"
#include "test_framework.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace chaotix;
using vs_race::Race;

namespace {

std::string end_name(Race::End e) {
    switch (e) {
    case Race::End::Racing: return "racing";
    case Race::End::Goal: return "goal";
    case Race::End::Tie: return "tie";
    case Race::End::OtherLeft: return "other left";
    case Race::End::OtherOut: return "other out";
    case Race::End::NoWinner: return "no winner";
    case Race::End::Surrender: return "surrender";
    case Race::End::NoRings: return "no rings";
    }
    return "?";
}

} // namespace

TEST(vs_race, a_race_starts_undecided) {
    Race r;
    r.begin();
    CHECK(!r.decided());
    CHECK(!r.over());
    CHECK_EQ(r.winner(), -1);
    CHECK_STR(r.headline(), std::string("RACING"));
    r.ran(0, 500);
    r.ran(1, 480);
    CHECK(!r.decided());
    CHECK_STR(r.time_text(0), std::string("--'--\"--"));
}

TEST(vs_race, the_first_to_the_goal_wins_once_the_other_is_past_that_frame) {
    Race r;
    r.begin();
    r.ran(1, 1990);
    r.goal(0, 2000);  // player 1 at the goal on frame 2000...
    r.ran(0, 2000);
    // ...but player 2's frame 2000 is not known yet: it might be a tie.
    CHECK(!r.decided());
    r.ran(1, 1999);
    CHECK(!r.decided());
    r.ran(1, 2000);   // player 2 ran frame 2000 without the goal
    CHECK(r.decided());
    CHECK_STR(end_name(r.end()), std::string("goal"));
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(r.headline(), std::string("PLAYER 1 WINS"));
    CHECK_STR(r.time_text(0), std::string("GOAL"));   // until the clock settles
    CHECK(!r.over());
    r.time(0, 2086);
    CHECK_STR(r.time_text(0), std::string("0'34\"66"));  // as the game shows it
    // Player 2 gets there later: still player 1's race, and now it is over.
    r.goal(1, 2100);
    r.time(1, 2186);
    CHECK_EQ(r.winner(), 0);
    CHECK(r.over());
}

TEST(vs_race, the_second_player_can_win) {
    Race r;
    r.begin();
    r.goal(1, 1500);
    r.ran(1, 1500);
    r.goal(0, 1501);
    CHECK(r.decided());
    CHECK_EQ(r.winner(), 1);
    const char* names[2] = {"KNUCKLES", "MIGHTY"};
    CHECK_STR(r.headline(names), std::string("MIGHTY WINS"));
}

TEST(vs_race, the_same_frame_is_a_dead_heat) {
    Race r;
    r.begin();
    r.goal(0, 2522);
    r.goal(1, 2522);
    CHECK(r.decided());
    CHECK_STR(end_name(r.end()), std::string("tie"));
    CHECK_EQ(r.winner(), -1);
    CHECK_STR(r.headline(), std::string("A DEAD HEAT"));
    // The level clocks may still differ by a frame or so: the race is the
    // frames since each took its stage, not the clock.
    r.time(0, 2086);
    r.time(1, 2085);
    CHECK_STR(end_name(r.end()), std::string("tie"));
    CHECK(r.over());
}

TEST(vs_race, a_decided_race_stays_decided) {
    Race r;
    r.begin();
    r.goal(0, 100);
    r.ran(1, 100);
    CHECK_EQ(r.winner(), 0);
    r.left(0);       // leaving after winning takes nothing away
    r.goal(1, 50);   // nor does a late report
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(end_name(r.end()), std::string("goal"));
}

TEST(vs_race, a_player_who_leaves_loses) {
    Race r;
    r.begin();
    r.ran(0, 700);
    r.ran(1, 690);
    r.left(1);   // disconnected, or LEAVE THE RACE
    CHECK(r.decided());
    CHECK_STR(end_name(r.end()), std::string("other left"));
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(r.headline(), std::string("PLAYER 1 WINS - PLAYER 2 LEFT"));
    CHECK_STR(r.time_text(1), std::string("LEFT"));
    CHECK(!r.over());  // player 1 may still be on the way
    r.goal(0, 1800);
    r.time(0, 1700);
    CHECK(r.over());
}

TEST(vs_race, at_the_goal_before_the_other_left) {
    Race r;
    r.begin();
    r.goal(1, 900);
    r.ran(0, 800);
    CHECK(!r.decided());
    r.left(0);  // gone before frame 900: they could not have beaten it
    CHECK_STR(end_name(r.end()), std::string("goal"));
    CHECK_EQ(r.winner(), 1);
}

TEST(vs_race, a_level_ended_without_the_goal_loses) {
    Race r;
    r.begin();
    r.out(0, 800);   // the ten-minute limit, say
    CHECK_STR(end_name(r.end()), std::string("other out"));
    CHECK_EQ(r.winner(), 1);
    CHECK_STR(r.headline(), std::string("PLAYER 2 WINS - PLAYER 1 DID NOT FINISH"));
    CHECK_STR(r.time_text(0), std::string("DID NOT FINISH"));
}

TEST(vs_race, both_gone_is_no_winner) {
    Race r;
    r.begin();
    r.out(0, 800);
    // Player 1 is out first: player 2 wins at once (they are still on).
    CHECK_EQ(r.winner(), 1);
    Race s;
    s.begin();
    s.left(0);
    s.left(1);
    // Both at once (reported in one go, as when the link to the only other
    // side is cut after this side left): no winner rather than the second.
    CHECK(s.decided());
    CHECK(s.end() == Race::End::OtherLeft || s.end() == Race::End::NoWinner);
    Race t;
    t.begin();
    t.ran(0, 10);
    t.ran(1, 10);
    t.out(0, 800);
    t.out(1, 900);
    CHECK_EQ(t.winner(), 1);  // the first out lost
}

TEST(vs_race, a_winner_still_on_the_way_is_waited_for_so_their_time_shows) {
    // Issue #203: the other left (or ran out of level, as a bonus ring once
    // made them), so the race was decided with the winner still on the way;
    // it was put away ten seconds later, the winner's time blank.
    Race r;
    r.begin();
    r.ran(0, 900);
    r.left(1);
    CHECK(r.decided());
    CHECK_EQ(r.winner(), 0);
    CHECK(!r.done(0));
    CHECK(r.done(1));
    CHECK(!r.winner_done());   // not yet: on to the goal
    CHECK_STR(r.time_text(0), std::string("--'--\"--"));
    r.goal(0, 2522);
    CHECK(!r.winner_done());   // at the goal, its time settling
    CHECK_STR(r.time_text(0), std::string("GOAL"));
    r.time(0, 2086);
    CHECK(r.winner_done());
    CHECK(r.over());
    CHECK_STR(r.time_text(0), std::string("0'34\"66"));

    // Won at the goal: the winner is done once timed, the loser's game is
    // not waited for (it has ten seconds to show its time).
    Race g;
    g.begin();
    g.goal(1, 2000);
    g.ran(0, 2000);
    CHECK(g.decided());
    CHECK(!g.winner_done());
    g.time(1, 1900);
    CHECK(g.winner_done());
    CHECK(!g.over());
    // No winner: nothing to wait for.
    Race n;
    n.begin();
    n.left(0);
    n.left(1);
    if (n.winner() < 0) CHECK(n.winner_done());
}

namespace {
void wr16(Machine& m, uint32_t off, unsigned v) {
    m.wram[off] = uint8_t(v >> 8);
    m.wram[off + 1] = uint8_t(v);
}
void wr32(Machine& m, uint32_t off, uint32_t v) {
    wr16(m, off, v >> 16);
    wr16(m, off + 2, v & 0xFFFF);
}
} // namespace

TEST(vs_race, a_bonus_ring_is_part_of_the_race) {
    // Issue #203: a bonus ring took the player out of the race, a loss. The
    // bonus stage keeps the level's game mode and zone (but for a moment of
    // WORLD ENTRANCE 3 as it loads); the level engine's routine says where
    // the player is (time_attack::kSceneRoutine).
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request st;
    st.place = 0;
    st.level = 1;
    vs_race::Follower f;
    f.begin(st);
    m.stage_pending = false;
    wr16(m, 0xDFF2, 0);
    wr16(m, 0xDFF4, 1);
    wr32(m, time_attack::kSceneRoutine, 0x884D58);
    uint32_t counter = 500;
    auto frame = [&](unsigned since) {
        ++counter;
        wr32(m, stage_select::kFrameCounter, counter);
        wr16(m, stage_select::kSinceStart, since);
        f.after_frame(m);
    };
    f.after_frame(m);   // the frame the stage was taken on
    CHECK(f.started());
    for (unsigned i = 1; i <= 10; ++i) frame(i);
    CHECK(f.in_play());
    CHECK_EQ(f.frames(), 10u);
    // Into the bonus stage.
    wr32(m, time_attack::kSceneRoutine, time_attack::kBonusRoutine);
    for (unsigned i = 1; i <= 600; ++i) {
        const bool loading = i >= 30 && i < 60;
        wr16(m, 0xDFF2, loading ? stage_select::kLobbyPlace : 0);
        wr16(m, 0xDFF4, loading ? 3 : 1);
        frame(i % 7);
        CHECK(f.away());
        CHECK(!f.in_play());   // not drawn for the other: not the level's picture
        CHECK(!f.out());
    }
    CHECK_EQ(f.frames(), 610u);   // the race went on, frame by frame
    // Back in the level: drawn again, still racing.
    wr32(m, time_attack::kSceneRoutine, 0x884D58);
    frame(1);
    CHECK(!f.away());
    CHECK(f.in_play());
    CHECK(!f.out());
    CHECK_EQ(f.frames(), 611u);
}

TEST(vs_race, begin_starts_again) {
    Race r;
    r.begin();
    r.goal(0, 5);
    r.goal(1, 6);
    CHECK(r.decided());
    r.begin();
    CHECK(!r.decided());
    CHECK(!r.player(0).goal);
}

TEST(vs_race, giving_up_gives_the_other_player_the_win) {
    Race r;
    r.begin();
    r.ran(0, 900);
    r.ran(1, 900);
    r.lost(1, Race::Loss::Surrender, 880);
    CHECK(r.decided());
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(end_name(r.end()), std::string("surrender"));
    CHECK_STR(r.headline(), std::string("PLAYER 1 WINS - PLAYER 2 SURRENDERED"));
    CHECK_STR(r.time_text(1), std::string("SURRENDERED"));
    // It ends for both, whatever the end rule, after a moment to read it.
    vs_race::Rules rules;
    rules.end = vs_race::EndRule::BothFinish;
    CHECK(!r.finished(rules, 500));
    CHECK(r.finished(rules, 4000));
    // The one who gave up plays on to the goal: it no longer counts.
    r.goal(1, 1000);
    r.time(1, 900);
    CHECK_EQ(r.winner(), 0);
    CHECK_STR(r.time_text(1), std::string("SURRENDERED"));
    // After their own goal there is nothing to give up.
    Race g;
    g.begin();
    g.goal(0, 500);
    g.ran(1, 600);
    g.lost(0, Race::Loss::Surrender, 600);
    CHECK_EQ(g.winner(), 0);
    CHECK_STR(end_name(g.end()), std::string("goal"));
}

TEST(vs_race, both_losing_at_once_comes_out_the_same_on_both_sides) {
    // Online each side hears of its own loss first: the earlier frame lost,
    // whatever order it is heard in.
    for (int order = 0; order < 2; ++order) {
        Race r;
        r.begin();
        for (int i = 0; i < 2; ++i) {
            if ((i == 0) == (order == 0)) r.lost(0, Race::Loss::NoRings, 902);
            else r.lost(1, Race::Loss::Surrender, 900);
        }
        CHECK_EQ(r.winner(), 0);
        CHECK_STR(end_name(r.end()), std::string("surrender"));
    }
    Race same;
    same.begin();
    same.lost(0, Race::Loss::NoRings, 700);
    same.lost(1, Race::Loss::NoRings, 700);
    CHECK_STR(end_name(same.end()), std::string("no winner"));
}

TEST(vs_race, both_out_of_level_comes_out_the_same_on_both_sides) {
    // Both sides heard of their own first, and each saw the other win.
    for (int order = 0; order < 2; ++order) {
        Race r, same, mixed, won;
        for (Race* x : {&r, &same, &mixed, &won}) x->begin();
        for (int i = 0; i < 2; ++i) {
            const int p = i ^ order;
            r.out(p, p ? 2900 : 2921);
            same.out(p, 2921);
            if (p) mixed.lost(1, Race::Loss::Surrender, 900);
            else mixed.out(0, 1000);
        }
        CHECK_EQ(r.winner(), 0);
        CHECK_STR(end_name(r.end()), std::string("other out"));
        CHECK_STR(end_name(same.end()), std::string("no winner"));
        CHECK_EQ(mixed.winner(), 0);
        CHECK_STR(end_name(mixed.end()), std::string("surrender"));
        // At the goal before the other gave up: won at the goal.
        if (order) won.goal(0, 700);
        won.lost(1, Race::Loss::Surrender, 705);
        if (!order) won.goal(0, 700);
        CHECK_EQ(won.winner(), 0);
        CHECK_STR(end_name(won.end()), std::string("goal"));
    }
}

TEST(vs_race, the_end_rules) {
    vs_race::Rules after, first, both;
    first.end = vs_race::EndRule::FirstFinishes;
    both.end = vs_race::EndRule::BothFinish;
    Race r;
    r.begin();
    CHECK(!r.finished(first, 60000));   // not decided
    r.goal(0, 2000);
    r.time(0, 1900);
    r.ran(1, 2100);
    CHECK(r.decided());
    CHECK(!r.finished(after, 9000));
    CHECK(r.finished(after, 10500));
    CHECK(r.finished(first, 0));
    CHECK(!r.finished(both, 600000));
    r.goal(1, 5000);
    r.time(1, 4900);
    CHECK(r.finished(both, 0));
    CHECK(r.finished(after, 0));
}

TEST(vs_race, rule_names_round_trip) {
    for (int i = 0; i < vs_race::kEndRules; ++i) {
        const auto e = vs_race::EndRule(i);
        CHECK(vs_race::parse_end_rule(vs_race::end_rule_key(e), vs_race::EndRule::AfterFirst) == e);
    }
    CHECK(vs_race::parse_end_rule("nonsense", vs_race::EndRule::BothFinish) == vs_race::EndRule::BothFinish);
    vs_race::Rules r;
    CHECK_STR(vs_race::rules_text(r), std::string("THE USUAL ONES"));
    r.pause = false;
    r.bosses = false;
    CHECK_STR(vs_race::rules_text(r), std::string("NO PAUSING, NO BOSSES"));
}

TEST(vs_race, a_pause_holds_both_and_each_lets_go_of_their_own) {
    vs_race::Rules r;
    vs_race::Pause p;
    p.begin();
    CHECK(!p.frozen());
    p.hold(1, true, r);
    CHECK(p.frozen());
    CHECK_EQ(p.by(), 1);
    p.hold(0, true, r);
    CHECK_EQ(p.by(), 1);
    p.hold(1, false, r);
    CHECK(p.frozen());
    CHECK_EQ(p.by(), 0);
    p.hold(0, false, r);
    CHECK(!p.frozen());
    CHECK_EQ(p.by(), -1);
    r.pause = false;   // not allowed: nobody can
    p.hold(0, true, r);
    CHECK(!p.frozen());
}

TEST(vs_race, names_are_cleaned) {
    CHECK_STR(vs_race::clean_name("Knux"), std::string("KNUX"));
    CHECK_STR(vs_race::clean_name("  a   b  "), std::string("A B"));
    CHECK_STR(vs_race::clean_name("RGX-203!"), std::string("RGX-203!"));
    CHECK_STR(vs_race::clean_name(std::string("\0\n%s<b>\xff\xc3\xa9", 10)), std::string("SB"));
    CHECK_EQ(vs_race::clean_name(std::string(5000, 'x')).size(), vs_race::kMaxName);
    const std::string cut = vs_race::clean_name("ABCDEFGHIJK LM");
    CHECK(cut.size() <= vs_race::kMaxName && cut.back() != ' ');
    CHECK(vs_race::clean_name("").empty());
}

TEST(vs_race, only_the_players_own_hit_without_rings_counts_and_only_in_the_race) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request st;
    st.place = 0;
    st.level = 1;
    vs_race::Follower f;
    f.begin(st);
    m.stage_pending = false;
    m.hits_without_rings = 5;   // from before this race
    wr16(m, 0xDFF2, 0);
    wr16(m, 0xDFF4, 1);
    wr32(m, time_attack::kSceneRoutine, 0x884D58);
    uint32_t counter = 500;
    auto frame = [&](unsigned since) {
        wr32(m, stage_select::kFrameCounter, ++counter);
        wr16(m, stage_select::kSinceStart, since);
        f.after_frame(m);
    };
    f.after_frame(m);
    for (unsigned i = 1; i <= 10; ++i) frame(i);
    CHECK(!f.ringless());
    ++m.hits_without_rings;
    frame(11);
    CHECK(f.ringless());
    CHECK_EQ(f.ringless_frame(), 11u);
    ++m.hits_without_rings;
    frame(12);
    CHECK_EQ(f.ringless_frame(), 11u);   // the first one
    f.cancel();
    CHECK(!f.started());   // the title is not a race standing still
}

TEST(vs_race, only_stages_with_a_clock_are_raced) {
    stage_select::Request st;
    st.place = 0;  // BOTANIC BASE
    st.level = 1;
    CHECK(vs_race::raceable(st));
    st.place = 6;  // INTRODUCTION keeps no clock
    st.level = 0;
    CHECK(!vs_race::raceable(st));
    st.place = 0;
    st.level = 9;  // not a level
    CHECK(!vs_race::raceable(st));
}

TEST(vs_race, a_request_is_the_stage_with_the_team_and_no_save) {
    stage_select::Request st;
    st.place = 3;
    st.level = 2;
    st.attime = 4;
    const stage_select::Request r = vs_race::request(st, vs_race::Team{0, 3});
    CHECK_EQ(r.place, 3);
    CHECK_EQ(r.level, 2);
    CHECK_EQ(r.attime, 4);
    CHECK_EQ(r.player, 0);
    CHECK_EQ(r.combi, 3);
    CHECK(!r.two_players);
    CHECK_STR(vs_race::team_name(vs_race::Team{stage_select::kKnuckles, stage_select::kEspio}),
              std::string("KNUCKLES & ESPIO"));
}

// ---- the split screen --------------------------------------------------------

TEST(vs_race, a_wide_window_is_split_one_over_the_other) {
    vs_race::Rect r[2];
    // 16:9 with widescreen's wider pictures: one over the other is the
    // larger, and the wide view ahead is what a race is run by.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1920, 1080, 2.0f, 4, r) == vs_race::Layout::Stacked);
    CHECK_EQ(int(r[0].w), 1920);
    CHECK_EQ(int(r[0].h), 538);
    CHECK_EQ(int(r[1].y), 542);
    CHECK_EQ(int(r[1].h), 538);
    // Each half of a 16:9 window stacked is 32:9-ish: widescreen's margins
    // follow that (capped by the game's own limit).
    CHECK(vs_race::half_aspect(vs_race::Layout::Auto, 1920, 1080, 2.0f, 4) > 3.5f);
    // 4:3 pictures (widescreen off) are clearly larger side by side there.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1920, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::SideBySide);
    // Nearly the same either way: one over the other.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1600, 1080, 2.0f, 4, r) == vs_race::Layout::Stacked);
}

TEST(vs_race, a_tall_window_is_split_side_by_side_only_when_clearly_larger) {
    vs_race::Rect r[2];
    // A portrait phone: side by side would be two slivers; stacked is the
    // larger by far.
    CHECK(vs_race::split(vs_race::Layout::Auto, 1080, 1920, 4.0f / 3.0f, 4, r) == vs_race::Layout::Stacked);
    // A very wide window (32:9): side by side is much larger.
    CHECK(vs_race::split(vs_race::Layout::Auto, 3840, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::SideBySide);
    CHECK_EQ(int(r[0].w), 1918);
    CHECK_EQ(int(r[1].x), 1922);
    // Chosen, it is used whatever the window.
    CHECK(vs_race::split(vs_race::Layout::SideBySide, 1920, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::SideBySide);
    CHECK(vs_race::split(vs_race::Layout::Stacked, 3840, 1080, 4.0f / 3.0f, 4, r) == vs_race::Layout::Stacked);
}

TEST(vs_race, layout_names_round_trip) {
    for (int i = 0; i < 3; ++i) {
        const vs_race::Layout l = vs_race::Layout(i);
        CHECK(vs_race::parse_layout(vs_race::layout_key(l), vs_race::Layout::Auto) == l);
    }
    CHECK(vs_race::parse_layout("nonsense", vs_race::Layout::SideBySide) == vs_race::Layout::SideBySide);
    CHECK_STR(std::string(vs_race::layout_name(vs_race::Layout::Stacked)), std::string("TOP / BOTTOM"));
}

TEST(vs_race, the_split_screen_picture_joins_both) {
    std::vector<uint32_t> a(size_t(kScreenWidth) * kScreenHeight, 0x111111u);
    std::vector<uint32_t> b(size_t(kScreenWidth) * kScreenHeight, 0x222222u);
    const uint32_t* pics[2] = {a.data(), b.data()};
    const int w[2] = {320, 320}, h[2] = {224, 224};
    std::vector<uint32_t> out;
    int ow = 0, oh = 0;
    vs_race::join(vs_race::Layout::Stacked, pics, w, h, 4, out, ow, oh);
    CHECK_EQ(ow, 320);
    CHECK_EQ(oh, 224 * 2 + 4);
    CHECK_EQ(out[0] & 0xFFFFFFu, 0x111111u);
    CHECK_EQ(out[size_t(oh - 1) * size_t(ow)] & 0xFFFFFFu, 0x222222u);
    vs_race::join(vs_race::Layout::SideBySide, pics, w, h, 4, out, ow, oh);
    CHECK_EQ(ow, 320 * 2 + 4);
    CHECK_EQ(oh, 224);
    CHECK_EQ(out[size_t(ow - 1)] & 0xFFFFFFu, 0x222222u);
}

// ---- the link -----------------------------------------------------------------

namespace {

net::Identity identity(const std::string& rom = "rom") {
    net::Identity id;
    id.protocol = net::kVsProtocolVersion;
    id.game_version = "1.0";
    id.rom_sha1 = rom;
    id.data_sha1 = rom;
    return id;
}

std::vector<uint8_t> fake_state(size_t n, uint32_t seed) {
    std::vector<uint8_t> s(n);
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        s[i] = uint8_t(seed >> 24);
    }
    return s;
}

ghost::Settings settings(int wide) {
    ghost::Settings s;
    s.wide_enabled = wide > 0;
    s.wide_extra = wide;
    return s;
}

struct Pair {
    net::LoopbackNetwork net;
    net::VsLink host, guest;
    uint32_t now = 1;
    Pair(const net::LoopbackNetwork::Conditions& c, uint32_t seed, const std::string& guest_rom = "rom") : net(c, seed) {
        stage_select::Request st;
        st.place = 2;
        st.level = 1;
        st.attime = 2;
        host.host(net.make(0), identity(), st, net::VsTeam{2, 7}, net::VsLink::Options{}, now);
        guest.join(net.make(1), net::LoopbackNetwork::endpoint(0), identity(guest_rom), net::VsTeam{0, 3},
                   net::VsLink::Options{}, now);
    }
    void step(uint32_t ms = 16) {
        now += ms;
        net.set_now(double(now));
        host.update(now);
        guest.update(now);
    }
};

} // namespace

TEST(vs_link, messages_round_trip) {
    net::VsMessage m;
    m.type = net::VsMsg::Run;
    m.session = 0x12345678u;
    m.progress.started = true;
    m.progress.frames = 4000;
    m.progress.goal = true;
    m.progress.goal_frame = 3999;
    m.progress.timed = true;
    m.progress.time = 2086;
    m.state_size = 143663;
    m.state_crc = 0xDEADBEEFu;
    m.ack = 77;
    m.first = 1000;
    for (int i = 0; i < 240; ++i) m.pads.push_back(uint16_t(i * 37));
    m.changes.push_back({1000, settings(53)});
    m.changes.push_back({1100, settings(0)});
    m.send_ms = 5;
    m.echo_ms = 6;
    const std::vector<uint8_t> bytes = net::encode(m);
    net::VsMessage d;
    CHECK(net::decode(bytes.data(), bytes.size(), d));
    CHECK(d.type == net::VsMsg::Run);
    CHECK_EQ(d.session, 0x12345678u);
    CHECK(d.progress.started && d.progress.goal && d.progress.timed && !d.progress.out);
    CHECK_EQ(d.progress.frames, 4000u);
    CHECK_EQ(d.progress.goal_frame, 3999u);
    CHECK_EQ(d.progress.time, 2086);
    CHECK_EQ(d.state_size, 143663u);
    CHECK_EQ(d.state_crc, 0xDEADBEEFu);
    CHECK_EQ(d.ack, 77u);
    CHECK_EQ(d.first, 1000u);
    CHECK(d.pads == m.pads);
    CHECK_EQ(d.changes.size(), size_t(2));
    CHECK_EQ(d.changes[0].frame, 1000u);
    CHECK(d.changes[0].settings == settings(53));
    CHECK(d.changes[1].settings == settings(0));
    // A broken one is refused, not half read.
    for (size_t n = 0; n < bytes.size(); n += 7) CHECK(!net::decode(bytes.data(), n, d));
    std::vector<uint8_t> bad = bytes;
    bad[0] ^= 0xFF;  // not "CXVS"
    CHECK(!net::decode(bad.data(), bad.size(), d));

    net::VsMessage w;
    w.type = net::VsMsg::Welcome;
    w.identity = identity("abc");
    w.team = net::VsTeam{0, 3};
    w.stage.place = 4;
    w.stage.level = 2;
    w.stage.attime = 6;
    const std::vector<uint8_t> wb = net::encode(w);
    CHECK(net::decode(wb.data(), wb.size(), d));
    CHECK(d.type == net::VsMsg::Welcome);
    CHECK_STR(d.identity.rom_sha1, std::string("abc"));
    CHECK_EQ(d.team.combi, 3);
    CHECK_EQ(d.stage.place, 4);
    CHECK_EQ(d.stage.attime, 6);
}

TEST(vs_link, a_race_carries_the_start_and_every_pad_in_order) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 60;
    c.jitter_ms = 25;
    c.loss = 0.1;
    Pair p(c, 7);
    for (int i = 0; i < 200 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.host.phase() == net::VsLink::Phase::Racing);
    CHECK(p.guest.phase() == net::VsLink::Phase::Racing);
    // The host's stage, each side's team.
    CHECK_EQ(p.guest.stage().place, 2);
    CHECK_EQ(p.guest.stage().attime, 2);
    CHECK_EQ(p.guest.their_team().player, 2);
    CHECK_EQ(p.host.their_team().player, 0);
    CHECK_EQ(p.host.their_team().combi, 3);

    // Each side's start (about a real one's size), then 600 frames of pads,
    // a settings change in the middle.
    const std::vector<uint8_t> host_start = fake_state(143663, 1), guest_start = fake_state(117480, 2);
    p.host.set_start(host_start);
    p.guest.set_start(guest_start);
    std::vector<uint32_t> got_pads;
    std::vector<ghost::SettingsChange> got_changes;
    for (uint32_t f = 0; f < 600; ++f) {
        p.host.push(uint16_t(f * 7 + 1), settings(f < 300 ? 53 : 80));
        net::VsProgress pr;
        pr.started = true;
        pr.frames = f + 1;
        p.host.set_progress(pr);
        p.step();
        std::vector<uint32_t> pads;
        std::vector<ghost::SettingsChange> ch;
        p.guest.take(pads, ch);
        got_pads.insert(got_pads.end(), pads.begin(), pads.end());
        got_changes.insert(got_changes.end(), ch.begin(), ch.end());
    }
    for (int i = 0; i < 300; ++i) {  // the rest, after the last frame
        p.step();
        std::vector<uint32_t> pads;
        std::vector<ghost::SettingsChange> ch;
        p.guest.take(pads, ch);
        got_pads.insert(got_pads.end(), pads.begin(), pads.end());
        got_changes.insert(got_changes.end(), ch.begin(), ch.end());
    }
    CHECK(p.guest.their_start_ready());
    CHECK(p.guest.their_start() == host_start);
    CHECK(p.host.their_start_ready());
    CHECK(p.host.their_start() == guest_start);
    CHECK_EQ(got_pads.size(), size_t(600));
    bool in_order = true;
    for (size_t f = 0; f < got_pads.size(); ++f) in_order &= got_pads[f] == uint32_t(uint16_t(f * 7 + 1));
    CHECK(in_order);
    ghost::Settings first;
    CHECK(p.guest.their_first_settings(first));
    CHECK(first == settings(53));
    // The change, at the frame it was made.
    bool changed_at_300 = false;
    for (const ghost::SettingsChange& ch : got_changes) changed_at_300 |= ch.frame == 300 && ch.settings == settings(80);
    CHECK(changed_at_300);
    CHECK_EQ(p.guest.their_progress().frames, 600u);
    CHECK(p.net.lost() > 0);  // it got there through the losses
    CHECK(p.host.ping_ms() >= 100 && p.host.ping_ms() < 250);
}

TEST(vs_link, rules_names_and_losses_round_trip_and_bad_ones_are_refused) {
    net::VsMessage w;
    w.type = net::VsMsg::Start;
    w.stage.place = 4;
    w.stage.level = 5;
    w.stage.attime = 6;
    w.team = net::VsTeam{0, 3};
    w.name = "KNUX";
    w.race = 2;
    w.rules.pause = false;
    w.rules.end = vs_race::EndRule::BothFinish;
    w.rules.bosses = false;
    w.rules.ringless_loses = true;
    std::vector<uint8_t> b = net::encode(w);
    net::VsMessage d;
    CHECK(net::decode(b.data(), b.size(), d));
    CHECK(d.rules == w.rules);
    CHECK_STR(d.name, std::string("KNUX"));
    CHECK_EQ(d.race, 2);
    // No byte changed makes a message with something out of range.
    for (size_t i = 0; i < b.size(); ++i)
        for (int v : {0x7F, 0xFF}) {
            std::vector<uint8_t> x = b;
            x[i] = uint8_t(v);
            net::VsMessage e;
            if (!net::decode(x.data(), x.size(), e) || e.type != net::VsMsg::Start) continue;
            // (The stage and the team are checked where they are used.)
            CHECK(int(e.rules.end) >= 0 && int(e.rules.end) < vs_race::kEndRules);
            CHECK_STR(e.name, vs_race::clean_name(e.name));
        }
    for (size_t n = 0; n < b.size(); ++n) CHECK(!net::decode(b.data(), n, d));
    // A name as another program might send it.
    w.name = "<script>%n%n a name that does not end";
    b = net::encode(w);
    if (net::decode(b.data(), b.size(), d)) CHECK_STR(d.name, vs_race::clean_name(d.name));

    net::VsMessage r;
    r.type = net::VsMsg::Run;
    r.race = 3;
    r.progress.started = true;
    r.progress.frames = 500;
    r.progress.pausing = true;
    r.progress.loss = Race::Loss::NoRings;
    r.progress.loss_frame = 480;
    r.progress.out = true;
    r.progress.out_frame = 470;
    b = net::encode(r);
    CHECK(net::decode(b.data(), b.size(), d));
    CHECK(d.progress.pausing);
    CHECK(d.progress.loss == Race::Loss::NoRings);
    CHECK_EQ(d.progress.loss_frame, 480u);
    CHECK(d.progress.out && d.progress.out_frame == 470u);
    CHECK_EQ(d.race, 3);
    r.progress.frames = net::kVsMaxFrames + 1;
    b = net::encode(r);
    CHECK(!net::decode(b.data(), b.size(), d));
}

TEST(vs_link, another_race_on_the_same_connection) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 60;
    c.jitter_ms = 25;
    c.loss = 0.1;
    Pair p(c, 11);
    using Phase = net::VsLink::Phase;
    for (int i = 0; i < 200 && p.guest.phase() != Phase::Racing; ++i) p.step();
    CHECK_EQ(p.guest.race(), 1);
    net::VsProgress old;
    old.started = true;
    old.frames = 700;
    old.loss = Race::Loss::Surrender;
    old.loss_frame = 690;
    p.guest.set_start(fake_state(5000, 1));
    for (int i = 0; i < 100; ++i) {
        p.guest.push(uint16_t(i), settings(53));
        p.guest.set_progress(old);
        p.step();
    }
    CHECK_EQ(p.host.their_progress().loss_frame, 690u);
    p.host.race_over();
    for (int i = 0; i < 30; ++i) p.step();
    CHECK(p.host.phase() == Phase::Between);
    CHECK(!p.host.they_are_between());
    p.guest.race_over();
    for (int i = 0; i < 60; ++i) p.step();
    CHECK(p.host.they_are_between());
    CHECK(p.guest.phase() == Phase::Between);

    // Nothing starts on one side's word.
    const net::VsTeam host_team{1, 7}, guest_team{3, 2};
    p.guest.ready(true, guest_team);
    for (int i = 0; i < 60; ++i) p.step();
    CHECK(p.host.they_are_ready());
    CHECK(p.host.phase() == Phase::Between);
    // The host changes the race: the guest has to say so again.
    stage_select::Request st;
    st.place = 1;
    st.level = 3;
    st.attime = 4;
    vs_race::Rules rules;
    rules.bosses = false;
    p.host.offer(st, rules);
    for (int i = 0; i < 60; ++i) p.step();
    CHECK(!p.guest.is_ready());
    CHECK(!p.host.they_are_ready());
    CHECK_EQ(p.guest.stage().place, 1);
    CHECK(p.guest.rules() == rules);
    stage_select::Request bad = st;
    bad.place = 99;
    p.host.offer(bad, rules);
    CHECK_EQ(p.host.stage().place, 1);
    p.host.ready(true, host_team);
    for (int i = 0; i < 60; ++i) p.step();
    CHECK(p.host.phase() == Phase::Between);
    p.guest.ready(true, guest_team);
    for (int i = 0; i < 200 && (p.host.phase() != Phase::Racing || p.guest.phase() != Phase::Racing); ++i) p.step();
    CHECK(p.host.phase() == Phase::Racing);
    CHECK(p.guest.phase() == Phase::Racing);
    CHECK_EQ(p.host.race(), 2);
    CHECK_EQ(p.guest.race(), 2);
    CHECK(p.host.their_team() == guest_team);
    CHECK(p.guest.their_team() == host_team);
    CHECK_EQ(p.guest.stage().level, 3);
    // Nothing of the first race: not its start, its pads, nor its surrender.
    for (int i = 0; i < 60; ++i) p.step();
    CHECK(!p.host.their_start_ready());
    CHECK(p.host.their_progress().loss == Race::Loss::None);
    CHECK_EQ(p.host.their_frames_received(), 0u);

    // Between races, leaving and going silent are noticed as ever.
    p.host.race_over();
    p.guest.race_over();
    for (int i = 0; i < 60; ++i) p.step();
    p.guest.leave(p.now);
    for (int i = 0; i < 30; ++i) p.step();
    CHECK(p.host.phase() == Phase::Ended);
    CHECK(p.host.end() == net::VsLink::End::OtherLeft);
}

TEST(vs_link, silence_between_races_ends_the_connection) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 20;
    Pair p(c, 5);
    for (int i = 0; i < 100 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    p.host.race_over();
    p.guest.race_over();
    for (int i = 0; i < 1000; ++i) p.step();   // 16 s of waiting is not silence
    CHECK(p.host.phase() == net::VsLink::Phase::Between);
    CHECK(p.guest.phase() == net::VsLink::Phase::Between);
    for (int i = 0; i < 400; ++i) {
        p.now += 16;
        p.net.set_now(double(p.now));
        p.host.update(p.now);
    }
    CHECK(p.host.phase() == net::VsLink::Phase::Ended);
    CHECK(p.host.end() == net::VsLink::End::Lost);
}

TEST(vs_link, two_versions_say_which_they_are) {
    net::Identity older = identity();
    older.protocol = 1;
    older.game_version = "0.18.3";
    const std::string why = net::vs_mismatch(identity(), older);
    CHECK(why.find("different versions") != std::string::npos);
    CHECK(why.find("0.18.3") != std::string::npos);
    CHECK(net::vs_mismatch(identity(), identity()).empty());
    // Over the network: a HELLO as version 1 sends it (the protocol is the
    // first thing after the header) is answered with those words, in a REJECT
    // version 1 can read, and the host waits on.
    net::LoopbackNetwork::Conditions c;
    net::LoopbackNetwork net(c, 1);
    net::VsLink host;
    stage_select::Request st;
    st.level = 1;
    host.host(net.make(0), identity(), st, net::VsTeam{}, net::VsLink::Options{}, 1);
    net::VsMessage hello;
    hello.type = net::VsMsg::Hello;
    hello.identity = older;
    std::vector<uint8_t> b = net::encode(hello);
    const size_t at = 4 + 1 + 4;   // magic, type, session
    CHECK_EQ(int(b[at]) + int(b[at + 1]), int(net::kVsProtocolVersion));
    (b[at] ? b[at] : b[at + 1]) = 1;
    std::unique_ptr<net::Transport> guest = net.make(1);
    guest->send(net::LoopbackNetwork::endpoint(0), b.data(), b.size());
    std::string answer;
    for (uint32_t now = 1; now < 1000; now += 16) {
        net.set_now(double(now));
        host.update(now);
        net::Endpoint from;
        std::vector<uint8_t> got;
        net::VsMessage d;
        if (guest->receive(from, got) && net::decode(got.data(), got.size(), d) && d.type == net::VsMsg::Reject)
            answer = d.reason;
    }
    CHECK_STR(answer, why);
    CHECK(host.phase() == net::VsLink::Phase::Waiting);
}

TEST(vs_link, a_start_larger_than_any_save_state_is_not_taken) {
    // A peer cannot make this side set aside more than kVsMaxStateSize.
    net::LoopbackNetwork::Conditions c;
    Pair p(c, 3);
    for (int i = 0; i < 200 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.guest.phase() == net::VsLink::Phase::Racing);
    p.host.set_start(fake_state(net::kVsMaxStateSize + 1, 1));
    for (int i = 0; i < 200; ++i) p.step();
    CHECK(!p.guest.their_start_ready());
    CHECK(p.guest.their_start().empty() || p.guest.their_start().size() <= net::kVsMaxStateSize);
}

TEST(vs_link, a_player_who_leaves_is_heard_at_once) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 20;
    Pair p(c, 3);
    for (int i = 0; i < 100 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.guest.phase() == net::VsLink::Phase::Racing);
    p.guest.leave(p.now);
    CHECK(p.guest.end() == net::VsLink::End::Left);
    for (int i = 0; i < 10; ++i) p.step();
    CHECK(p.host.phase() == net::VsLink::Phase::Ended);
    CHECK(p.host.end() == net::VsLink::End::OtherLeft);
}

TEST(vs_link, silence_ends_the_race) {
    net::LoopbackNetwork::Conditions c;
    c.latency_ms = 20;
    Pair p(c, 5);
    for (int i = 0; i < 100 && p.guest.phase() != net::VsLink::Phase::Racing; ++i) p.step();
    CHECK(p.host.phase() == net::VsLink::Phase::Racing);
    // The guest is gone without a word (its cable pulled): only the host
    // runs from here.
    for (int i = 0; i < 400; ++i) {
        p.now += 16;
        p.net.set_now(double(p.now));
        p.host.update(p.now);
    }
    CHECK(p.host.phase() == net::VsLink::Phase::Ended);
    CHECK(p.host.end() == net::VsLink::End::Lost);
}

TEST(vs_link, another_rom_is_turned_away) {
    net::LoopbackNetwork::Conditions c;
    Pair p(c, 9, "another rom");
    for (int i = 0; i < 100 && p.guest.phase() == net::VsLink::Phase::Connecting; ++i) p.step();
    CHECK(p.guest.phase() == net::VsLink::Phase::Ended);
    CHECK(p.guest.end() == net::VsLink::End::Rejected);
    CHECK(!p.guest.end_reason().empty());
    CHECK(p.host.phase() == net::VsLink::Phase::Waiting);  // still there for the right player
}

TEST(vs_link, a_host_that_never_answers) {
    net::LoopbackNetwork::Conditions c;
    net::LoopbackNetwork net(c, 1);
    net::VsLink guest;
    guest.join(net.make(1), net::LoopbackNetwork::endpoint(0), identity(), net::VsTeam{}, net::VsLink::Options{}, 1);
    for (uint32_t now = 1; now < 20000; now += 16) {
        net.set_now(double(now));
        guest.update(now);
    }
    CHECK(guest.phase() == net::VsLink::Phase::Ended);
    CHECK(guest.end() == net::VsLink::End::Lost);
}
