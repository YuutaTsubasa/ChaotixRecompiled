// Following a time attack run, and the records it leaves behind. No ROM is
// needed: the run is watched through 68K work RAM, so a Machine with the right
// words written into it is enough.
#include "frontend/time_attack.h"
#include "frontend/level_select.h"

#include "frontend/config.h"
#include "runtime/stage_select.h"
#include "runtime/system.h"
#include "test_framework.h"

#include <algorithm>
#include <memory>
#include <string>

using namespace chaotix;

namespace {

void wr16(Machine& m, uint32_t off, unsigned v) {
    m.wram[off] = uint8_t(v >> 8);
    m.wram[off + 1] = uint8_t(v);
}
void wr32(Machine& m, uint32_t off, uint32_t v) {
    wr16(m, off, v >> 16);
    wr16(m, off + 2, v & 0xFFFF);
}
// Where the game is, as the run tracking reads it.
void put_scene(Machine& m, unsigned place, unsigned level) {
    wr16(m, 0xDFF2, place);
    wr16(m, 0xDFF4, level);
}
// A level in play: FFE052 at `since`, and the game's own timer, as the HUD
// draws it (minutes, seconds, frames), at `frames`.
void put_clock(Machine& m, unsigned since, unsigned frames) {
    wr16(m, stage_select::kSinceStart, since);
    wr16(m, time_attack::kHudClock, (frames / 3600) << 12 | (frames / 60 % 60) << 6 | frames % 60);
}

// Enough frames of play for the run to know that the clock is running.
void settle_start(Machine& m, time_attack::Run& run) {
    for (unsigned i = 0; i <= unsigned(stage_select::kCalibrationFrames); ++i) {
        put_clock(m, 1 + i, i);
        run.update(m);
    }
}
constexpr int kLag = stage_select::kHudLag;

} // namespace

TEST(time_attack, the_time_is_what_the_level_counts_from) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    r.place = 4;
    r.level = 3;

    time_attack::Run run;
    run.begin(r);
    // Still waiting to be taken at the mode dispatcher.
    m.stage_pending = true;
    CHECK(!run.update(m));
    CHECK(!run.started);

    // Taken, and the level's entry sequence is playing: FFE052 and the timer
    // hold what the scene before left in them, and nothing counts yet.
    m.stage_pending = false;
    put_scene(m, 4, 3);
    put_clock(m, 77, 1234);
    CHECK(!run.update(m));
    CHECK(run.started);
    CHECK(!run.timed());
    CHECK_EQ(run.time, 0);

    // Play: the time is the game's own, the HUD's lag added for format_time.
    settle_start(m, run);
    CHECK(run.timed());
    put_clock(m, 1, 296);   // a press puts FFE052 back, not the timer
    CHECK(!run.update(m));
    CHECK_EQ(run.time, 296 + kLag);
}

TEST(time_attack, a_level_that_uses_the_stopped_frames_word_for_itself_is_still_timed) {
    // FFAEEC was taken for the frames the clock was stopped. In eight levels
    // (BOTANIC BASE 5 and AMAZING ARENA 3 of them) the game keeps something
    // else there, and the time came out as 0'00"00.
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r);
    m.stage_pending = false;
    put_scene(m, r.place, r.level);
    CHECK(!run.update(m));
    settle_start(m, run);
    for (unsigned i = 3; i < 600; ++i) {
        wr32(m, 0xE002, 100000 + i);
        wr16(m, 0xAEEC, i % 7 * 9001);
        put_clock(m, i, i);
        CHECK(!run.update(m));
        CHECK_EQ(run.time, int(i) + kLag);
    }
}

TEST(time_attack, a_run_ends_when_the_game_moves_the_player_on) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r);
    m.stage_pending = false;
    put_scene(m, r.place, r.level);
    CHECK(!run.update(m));
    settle_start(m, run);
    put_clock(m, 600, 600);
    CHECK(!run.update(m));
    CHECK_EQ(run.time, 600 + kLag);

    // The game sends the player to its lobby, which is how a run ends however
    // it ended.
    put_scene(m, stage_select::kLobbyPlace, 0);
    CHECK(run.update(m));
    CHECK(!run.running);
    CHECK_EQ(run.time, 600 + kLag);     // the time it had, not the lobby's
    CHECK(!run.timed_out());
    CHECK(!run.update(m));       // and it only ends once
}

TEST(time_attack, a_run_that_hit_the_levels_own_limit_is_not_a_time) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r);
    m.stage_pending = false;
    put_scene(m, r.place, r.level);
    run.update(m);
    settle_start(m, run);
    put_clock(m, 1, unsigned(stage_select::kTimeLimit));   // $A000, ten minutes
    run.update(m);
    put_scene(m, stage_select::kLobbyPlace, 0);
    CHECK(run.update(m));
    CHECK(run.timed_out());
}

TEST(time_attack, the_tally_after_the_goal_is_not_the_players_time) {
    // Reaching the goal stops the game's clock through twenty-odd seconds of
    // tally. A player's run showed 0'34"66 and
    // was recorded as 0'53"26 until this was noticed.
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r);
    m.stage_pending = false;
    put_scene(m, r.place, r.level);
    CHECK(!run.update(m));
    settle_start(m, run);
    put_clock(m, 500, 500);
    CHECK(!run.update(m));
    CHECK_EQ(run.time, 500 + kLag);

    // The goal. The clock settles within a few frames, then holds.
    m.wram[stage_select::kReachedGoal] = 0xFF;
    put_clock(m, 501, 501);
    for (int i = 1; i <= stage_select::kGoalSettle; ++i) CHECK(!run.update(m));
    CHECK(run.finished);
    CHECK_EQ(run.time, 501 + kLag);

    // Everything after that is the tally, however long the game takes and
    // whatever it does with its timer.
    for (unsigned i = 0; i < 1200; ++i) {
        put_clock(m, 502 + i, i);
        CHECK(!run.update(m));
    }
    CHECK_EQ(run.time, 501 + kLag);

    put_scene(m, stage_select::kLobbyPlace, 0);
    CHECK(run.update(m));
    CHECK_EQ(run.time, 501 + kLag);
}

// The level engine's routine (FFC032): a level being played, or the bonus
// stage from the moment its ring is touched until the player is back.
void put_routine(Machine& m, uint32_t routine) { wr32(m, time_attack::kSceneRoutine, routine); }
constexpr uint32_t kLevelRoutine = 0x884D58;

// A run through a level that the player leaves for the bonus stage (issue
// #203) with the timer at 596: the routine turns to the bonus stage's, the
// stage loads as WORLD ENTRANCE 3 for a moment and then reads the level's
// zone again, and 900 frames pass while the timer counts 400 (the stage runs
// at half rate, and its way in and out stands still). Back in
// the level, FFE052 starts again from zero.
void through_a_bonus_stage(Machine& m, time_attack::Run& run, bool& ended) {
    stage_select::Request r = run.request;
    m.stage_pending = false;
    put_routine(m, kLevelRoutine);
    put_scene(m, r.place, r.level);
    run.update(m);
    settle_start(m, run);
    put_clock(m, 596, 596);
    ended = run.update(m);
    put_routine(m, time_attack::kBonusRoutine);
    for (int i = 1; i <= 900 && !ended; ++i) {
        put_clock(m, unsigned(i % 30), 596 + std::min(400u, unsigned(std::max(0, i - 50)) * 400 / 800));
        put_scene(m, i >= 30 && i < 60 ? stage_select::kLobbyPlace : r.place, i >= 30 && i < 60 ? 3 : r.level);
        ended = run.update(m);
    }
}

TEST(time_attack, a_time_attack_run_still_ends_in_the_bonus_stage) {
    // TIME ATTACK is as it was: the bonus stage's load ends the run.
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r);
    bool ended = false;
    through_a_bonus_stage(m, run, ended);
    CHECK(ended);
    CHECK(!run.running);
    CHECK(!run.finished);
}

TEST(time_attack, a_race_goes_on_through_the_bonus_stage_on_the_levels_own_clock) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r, /*through_bonus=*/true);
    bool ended = false;
    through_a_bonus_stage(m, run, ended);
    CHECK(!ended);
    CHECK(run.running);
    CHECK(run.away);          // still in the bonus stage
    // Back in the level (the timer stood still on the way back).
    put_routine(m, kLevelRoutine);
    put_scene(m, r.place, r.level);
    for (int i = 1; i <= 300; ++i) {
        put_clock(m, unsigned(i), 996 + unsigned(i));   // FFE052 from zero again, the timer not
        CHECK(!run.update(m));
    }
    CHECK(!run.away);
    // The goal: the HUD stops there; the time is what it shows, 0'21"60
    // (1296 frames), not the 1800 frames that passed.
    m.wram[stage_select::kReachedGoal] = 0xFF;
    for (int i = 1; i <= stage_select::kGoalSettle + 10; ++i) CHECK(!run.update(m));
    CHECK(run.finished);
    CHECK_STR(stage_select::format_time(run.time), std::string("0'21\"60"));
    CHECK_EQ(run.time, 1296 + stage_select::kHudLag);
    // The level over: the run ends as ever.
    put_routine(m, kLevelRoutine);
    put_scene(m, stage_select::kLobbyPlace, 0);
    CHECK(run.update(m));
}

TEST(time_attack, the_huds_clock_is_minutes_seconds_and_frames) {
    // 0'34"66 on the results screen of tests/recordings/finished_run.txt is
    // FFE010 = $08A8: 34 seconds and 40 frames.
    CHECK_EQ(time_attack::hud_frames(0x08A8), 34 * 60 + 40);
    CHECK_STR(stage_select::format_time(time_attack::hud_frames(0x08A8) + stage_select::kHudLag),
              std::string("0'34\"66"));
    CHECK_EQ(time_attack::hud_frames(0x2000 | 59 << 6 | 59), 2 * 3600 + 59 * 60 + 59);
}

TEST(time_attack, a_goal_flag_left_set_by_whatever_came_before_is_ignored) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    time_attack::Run run;
    run.begin(r);
    m.stage_pending = false;
    put_scene(m, r.place, r.level);
    m.wram[stage_select::kReachedGoal] = 0xFF;   // already set as the run starts
    CHECK(!run.update(m));
    settle_start(m, run);
    for (unsigned i = 3; i <= 600; ++i) {
        put_clock(m, i, i);
        CHECK(!run.update(m));
    }
    // It only counts as the goal once it is seen to arrive, so this run is
    // still going and still being timed.
    CHECK(!run.finished);
    CHECK_EQ(run.time, 600 + kLag);
}

TEST(time_attack, records_keep_only_the_quickest) {
    Config cfg;
    cfg.set_defaults();
    CHECK_EQ(best_time(cfg, 4, 3), 0);
    CHECK(record_best(cfg, 4, 3, 2000));
    CHECK_EQ(best_time(cfg, 4, 3), 2000);
    CHECK(!record_best(cfg, 4, 3, 2500));      // slower
    CHECK_EQ(best_time(cfg, 4, 3), 2000);
    CHECK(record_best(cfg, 4, 3, 1500));       // quicker
    CHECK_EQ(best_time(cfg, 4, 3), 1500);
    CHECK_EQ(best_time(cfg, 4, 4), 0);         // and each stage keeps its own
    CHECK(!record_best(cfg, 4, 4, 0));         // nothing to record
}

TEST(time_attack, times_are_written_the_way_the_game_writes_them) {
    // The offset is measured against the HUD; these read the same as the clock
    // the player watched.
    // Both of these are readings taken off the game's own HUD in a replay of
    // a session somebody played.
    CHECK_STR(stage_select::format_time(2086), "0'34\"66");
    CHECK_STR(stage_select::format_time(307), "0'05\"01");
    CHECK_STR(stage_select::format_time(0), "0'00\"00");
    CHECK_STR(stage_select::format_time(3606), "1'00\"00");
}

// LEVEL SELECT (issue #51): the session is watched the same way, for where
// the game goes when the level is over.
namespace {
void put_mode(Machine& m, unsigned mode, unsigned zone, unsigned level) {
    wr16(m, 0xDFDE, mode);
    put_scene(m, zone, level);
}
} // namespace

TEST(level_select, a_level_is_over_when_the_game_reaches_its_lobby) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    r.place = 2;
    r.level = 3;
    level_select::Session s;
    s.begin(r);
    m.stage_pending = true;
    put_mode(m, 0x08, 7, 5);  // the title screen, while the request waits
    CHECK(!s.update(m));
    m.stage_pending = false;
    CHECK(!s.update(m));      // taken, the level not reached yet
    CHECK(!s.reached);
    put_mode(m, 0x18, 2, 3);
    CHECK(!s.update(m));
    CHECK(s.reached);
    CHECK_EQ(unsigned(s.scene >> 32), 0x18u);
    put_mode(m, 0x18, 2, 4);  // the level moves on within its zone: still going
    CHECK(!s.update(m));
    put_mode(m, 0x18, 7, 0);  // the lobby
    CHECK(s.update(m));
    CHECK(!s.running);
    CHECK(!s.update(m));      // once
}

TEST(level_select, a_stage_is_over_when_its_mode_is_left) {
    auto mp = std::make_unique<Machine>();
    Machine& m = *mp;
    stage_select::Request r;
    r.place = 10;
    r.level = 2;
    level_select::Session s;
    s.begin(r);
    put_mode(m, 0x08, 7, 5);
    CHECK(!s.update(m));
    put_mode(m, 0x20, 7, 2);
    CHECK(!s.update(m));
    CHECK(s.reached);
    put_mode(m, 0x08, 7, 5);  // a special stage started this way ends at the title
    CHECK(s.update(m));

    // The hub is only over when the game stops playing altogether: walking
    // into an attraction and back is the point of it.
    r.place = 7;
    r.level = 1;
    s.begin(r);
    put_mode(m, 0x18, 7, 0);
    CHECK(!s.update(m));
    CHECK(s.reached);
    put_mode(m, 0x18, 3, 1);
    CHECK(!s.update(m));
    put_mode(m, 0x18, 7, 0);
    CHECK(!s.update(m));
    put_mode(m, 0x08, 7, 0);
    CHECK(s.update(m));
}

TEST(level_select, offers_what_the_game_has_and_no_more) {
    using namespace level_select;
    CHECK(!offered(8));  // NOT USED
    for (int p : kPlaces) CHECK(stage_select::has_level(p, first_level(p)));
    CHECK(has_level(10, 5) && !has_level(10, 6));
    CHECK(has_level(7, 1) && !has_level(7, 2) && !has_level(7, 0));
    CHECK(has_level(9, 0) && !has_level(9, 1));
    CHECK(has_level(0, 5) && !has_level(0, 0));
    CHECK_STR(level_label(10, 0), "1");
    CHECK_STR(level_label(3, 2), "2");
    CHECK_EQ(step_place(10, 1), 0);
    CHECK_EQ(step_place(7, 1), 9);
    CHECK_EQ(step_level(4, 1, -1), 5);
    stage_select::Request r;
    r.place = 8;
    r.level = 0;
    CHECK(!level_select::valid(r));
    r.place = 10;
    r.level = 5;
    CHECK(level_select::valid(r));
}
