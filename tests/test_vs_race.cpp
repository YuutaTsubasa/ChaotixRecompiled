// VS RACE (issue #203) without the ROM: the referee (frontend/vs_race.h) --
// start, finish, winner, tie, leaving, a level ended without the goal, the
// ranking -- and the split screen's layout. The link between devices is in
// test_vs_link.cpp. The ROM tests in CMakeLists.txt (vs_race_*) race the real
// game, locally, over the in-process network and over UDP.
#include "frontend/vs_race.h"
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
    case Race::End::LastIn: return "last in";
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

// ---- more than two ------------------------------------------------------------

namespace {
// "1=1 0=2 ...": the ranking, player=place.
std::string ranks(const Race& r) {
    std::string s;
    for (const Race::Standing& t : r.ranking()) s += (s.empty() ? "" : " ") + std::to_string(t.player) + "=" + std::to_string(t.place);
    return s;
}
} // namespace

TEST(vs_race, four_at_the_goal_are_ranked_by_their_frame) {
    Race r;
    r.begin(4);
    r.goal(2, 900);
    CHECK(!r.decided());         // the others could still have been there before
    for (int p : {0, 1}) r.ran(p, 900);
    CHECK(!r.decided());
    r.ran(3, 900);
    CHECK(r.decided());
    CHECK_EQ(r.winner(), 2);
    CHECK(r.settled(2));
    r.time(2, 800);
    r.goal(3, 1000);
    r.goal(0, 1000);
    r.goal(1, 950);
    for (int p : {0, 1, 3}) r.time(p, 900);
    CHECK(r.over());
    CHECK_STR(ranks(r), std::string("2=1 1=2 0=3 3=3"));   // two level: the same place, no 4th
    CHECK_STR(r.headline(), std::string("PLAYER 3 WINS"));
    CHECK_STR(vs_race::place_name(1) + vs_race::place_name(2) + vs_race::place_name(3) + vs_race::place_name(4) +
                  vs_race::place_name(11) + vs_race::place_name(22) + vs_race::place_name(0),
              std::string("1ST2ND3RD4TH11TH22ND-"));
}

TEST(vs_race, first_place_level_is_a_tie_among_those) {
    Race r;
    r.begin(3);
    r.goal(0, 500);
    r.goal(2, 500);
    r.ran(1, 600);
    CHECK(r.end() == Race::End::Tie);
    CHECK_EQ(r.winner(), -1);
    CHECK_STR(ranks(r), std::string("0=1 2=1 1=3"));
    CHECK(!r.winner_done());
    r.time(0, 400);
    CHECK(!r.winner_done());
    r.time(2, 400);
    CHECK(r.winner_done());
}

TEST(vs_race, the_race_goes_on_while_two_are_in_it) {
    vs_race::Rules rules;
    Race r;
    r.begin(4);
    for (int p = 0; p < 4; ++p) r.ran(p, 100);
    r.lost(0, Race::Loss::Surrender, 100);
    r.left(3);
    CHECK(!r.decided());
    CHECK_EQ(r.still_in(), 2);
    CHECK(!r.finished(rules, 60000));
    r.ran(1, 200);
    r.ran(2, 200);
    r.lost(1, Race::Loss::NoRings, 200);
    CHECK(r.end() == Race::End::LastIn);
    CHECK_EQ(r.winner(), 2);
    CHECK(!r.finished(rules, 500));
    CHECK(r.finished(rules, 4000));
    CHECK_STR(ranks(r), std::string("2=1 1=2 0=3 3=4"));   // later out is better; gone is last
    // Where the last of the others left, the one in it goes on to the goal.
    Race s;
    s.begin(3);
    s.lost(0, Race::Loss::Surrender, 50);
    s.ran(1, 300);
    s.left(1);
    CHECK_EQ(s.winner(), 2);
    CHECK(!s.finished(rules, 60000));
    s.goal(2, 900);
    s.time(2, 800);
    CHECK(s.finished(rules, 4000));
    CHECK(s.end() == Race::End::Goal);
}

TEST(vs_race, one_at_the_goal_waits_for_those_still_before_that_frame) {
    Race r;
    r.begin(3);
    r.goal(0, 700);
    r.left(1);
    CHECK(!r.decided());
    r.ran(2, 650);
    CHECK(!r.decided());
    r.lost(2, Race::Loss::Surrender, 660);
    CHECK(r.decided());
    CHECK(r.end() == Race::End::Goal);
    CHECK_EQ(r.winner(), 0);
}

TEST(vs_race, the_order_things_become_known_in_does_not_matter) {
    // Every order of the same facts gives the same end.
    std::vector<int> order = {0, 1, 2, 3, 4, 5, 6};
    std::string want;
    uint32_t seed = 5;
    for (int round = 0; round < 500; ++round) {
        for (size_t i = order.size() - 1; i > 0; --i) {
            seed = seed * 1664525u + 1013904223u;
            std::swap(order[i], order[(seed >> 16) % (i + 1)]);
        }
        Race r;
        r.begin(4);
        for (int what : order) switch (what) {
            case 0: r.goal(0, 800); break;
            case 1: r.lost(1, Race::Loss::Surrender, 300); break;
            case 2: r.goal(2, 790); break;
            case 3: r.out(3, 400); break;
            case 4: r.time(0, 700); break;
            case 5: r.time(2, 690); break;
            case 6: r.lost(3, Race::Loss::NoRings, 390); break;
            }
        const std::string got = ranks(r) + " " + std::to_string(r.winner()) + " " + end_name(r.end());
        if (want.empty()) want = got;
        CHECK_STR(got, want);
    }
    CHECK_STR(want, std::string("2=1 0=2 3=3 1=4 2 goal"));
}

TEST(vs_race, everyone_out_at_once_has_no_winner) {
    Race r;
    r.begin(3);
    for (int p = 0; p < 3; ++p) r.lost(p, Race::Loss::NoRings, 500);
    CHECK(r.end() == Race::End::NoWinner);
    CHECK_EQ(r.winner(), -1);
    CHECK_STR(ranks(r), std::string("0=0 1=0 2=0"));
    // The last one in it was the last one out.
    Race s;
    s.begin(3);
    s.lost(1, Race::Loss::NoRings, 510);
    s.lost(0, Race::Loss::NoRings, 500);
    s.out(2, 400);
    CHECK(s.end() == Race::End::LastIn);
    CHECK_EQ(s.winner(), 1);
}

TEST(vs_race, the_end_rules_with_more_than_two) {
    vs_race::Rules after, first, all;
    first.end = vs_race::EndRule::FirstFinishes;
    all.end = vs_race::EndRule::BothFinish;
    Race r;
    r.begin(4);
    r.goal(1, 800);
    for (int p : {0, 2, 3}) r.ran(p, 900);
    CHECK(!r.finished(first, 60000));   // the winner's time first
    r.time(1, 700);
    CHECK(r.finished(first, 0));
    CHECK(!r.finished(after, 9000));
    CHECK(r.finished(after, 10500));
    CHECK(!r.finished(all, 600000));
    CHECK_STR(ranks(r), std::string("1=1 0=2 2=2 3=2"));   // on the way: all level
    r.goal(0, 1000);
    r.time(0, 900);
    r.lost(2, Race::Loss::Surrender, 1000);
    CHECK(!r.finished(all, 600000));
    r.left(3);
    CHECK(r.finished(all, 4000));
    CHECK_STR(ranks(r), std::string("1=1 0=2 2=3 3=4"));
}

TEST(vs_race, a_race_taken_over_is_as_it_was) {
    Race r;
    r.begin(3);
    r.goal(1, 800);
    r.ran(0, 820);
    r.lost(2, Race::Loss::NoRings, 300);
    std::vector<Race::Player> facts;
    for (int p = 0; p < 3; ++p) facts.push_back(r.player(p));
    Race t;
    t.take(facts, r.end(), r.winner());
    CHECK_STR(ranks(t), ranks(r));
    CHECK_STR(t.headline(), r.headline());
    for (int p = 0; p < 3; ++p) CHECK_STR(t.time_text(p), r.time_text(p));
}

TEST(vs_race, a_pause_by_several_is_held_until_the_last_lets_go) {
    vs_race::Rules r;
    vs_race::Pause p;
    p.begin();
    p.hold(3, true, r);
    p.hold(1, true, r);
    p.hold(2, true, r);
    CHECK_EQ(p.by(), 3);
    p.hold(3, false, r);
    CHECK_EQ(p.by(), 1);
    p.hold(1, false, r);
    p.hold(99, true, r);   // nobody
    p.hold(-1, true, r);
    CHECK_EQ(p.by(), 2);
    p.hold(2, false, r);
    CHECK(!p.frozen());
}

TEST(vs_race, three_and_four_players_share_the_window_in_a_grid) {
    std::vector<vs_race::Rect> c;
    vs_race::cells(vs_race::Layout::Auto, 1, 1920, 1080, 1.78f, 4, c);
    CHECK_EQ(c.size(), size_t(1));
    CHECK_EQ(int(c[0].w), 1920);
    vs_race::Rect two[2];
    const vs_race::Layout l = vs_race::split(vs_race::Layout::Auto, 1920, 1080, 2.0f, 4, two);
    CHECK(vs_race::cells(vs_race::Layout::Auto, 2, 1920, 1080, 2.0f, 4, c) == l);
    CHECK_EQ(c.size(), size_t(2));
    CHECK_EQ(int(c[1].y), int(two[1].y));
    for (int n : {3, 4}) {   // three leave the fourth cell for the standings
        vs_race::cells(vs_race::Layout::SideBySide, n, 1920, 1080, 2.0f, 4, c);
        CHECK_EQ(c.size(), size_t(4));
        for (const vs_race::Rect& r : c) {
            CHECK_EQ(int(r.w), 958);
            CHECK_EQ(int(r.h), 538);
        }
        CHECK_EQ(int(c[1].x), 962);
        CHECK_EQ(int(c[1].y), 0);
        CHECK_EQ(int(c[2].x), 0);
        CHECK_EQ(int(c[2].y), 542);
    }
    std::vector<std::vector<uint32_t>> px;
    std::vector<const uint32_t*> pics;
    for (uint32_t i = 1; i <= 4; ++i) px.emplace_back(size_t(kScreenWidth) * kScreenHeight, i * 0x111111u);
    for (auto& x : px) pics.push_back(x.data());
    std::vector<uint32_t> out;
    int w = 0, h = 0;
    vs_race::join(pics, {320, 320, 320, 320}, {224, 224, 224, 224}, 4, out, w, h);
    CHECK_EQ(w, 644);
    CHECK_EQ(h, 452);
    CHECK_EQ(out[0] & 0xFFFFFFu, 0x111111u);
    CHECK_EQ(out[size_t(w - 1)] & 0xFFFFFFu, 0x222222u);
    CHECK_EQ(out[size_t(h - 1) * size_t(w)] & 0xFFFFFFu, 0x333333u);
    CHECK_EQ(out.back() & 0xFFFFFFu, 0x444444u);
}
