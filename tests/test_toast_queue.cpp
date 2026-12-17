// Notifications taking turns (platform/toast_queue.h): many awards earned at
// once must not stack up over the game. No window needed.
#include "frontend/fps_counter.h"
#include "input/touch_controls.h"
#include "platform/toast_layout.h"
#include "platform/toast_queue.h"

#include <algorithm>
#include <string>
#include <vector>

#include "test_framework.h"

using namespace chaotix;
using toast_queue::Toast;

namespace {

Toast award(const std::string& title, uint64_t now, int points = 10) {
    Toast t(title, "desc", now + 5000);
    t.points = points;
    t.icon = "ring";
    return t;
}

int shown_awards(const std::vector<Toast>& v) {
    int n = 0;
    for (const auto& t : v)
        if (t.award() && t.shown_ms) ++n;
    return n;
}

} // namespace

TEST(toast_queue, one_award_shows_for_its_full_time) {
    std::vector<Toast> v{award("A", 1000)};
    toast_queue::tick(v, 1000);
    CHECK_EQ(shown_awards(v), 1);
    CHECK_EQ(v[0].until_ms, uint64_t(6000));
    toast_queue::tick(v, 5999);
    CHECK_EQ(v.size(), size_t(1));
    toast_queue::tick(v, 6000);
    CHECK(v.empty());
}

TEST(toast_queue, many_awards_at_once_show_two_and_fold_the_rest) {
    std::vector<Toast> v;
    for (int i = 0; i < 9; ++i) v.push_back(award("A" + std::to_string(i), 1000, 5 + i));
    toast_queue::tick(v, 1000);
    // Two up, and the other seven are one banner waiting.
    CHECK_EQ(shown_awards(v), 2);
    CHECK_EQ(v.size(), size_t(3));
    CHECK_EQ(v[2].merged, 7);
    CHECK_STR(v[2].title, "7 MORE AWARDS");
    int pts = 0;
    for (int i = 2; i < 9; ++i) pts += 5 + i;
    CHECK_EQ(v[2].points, pts);
    CHECK(!v[2].shown_ms);
    // With something waiting, the two up make way after 2.5 s, not 5.
    CHECK_EQ(v[0].until_ms, uint64_t(1000 + toast_queue::kQueuedMs));
    toast_queue::tick(v, 1000 + toast_queue::kQueuedMs);
    CHECK_EQ(v.size(), size_t(1));
    CHECK(v[0].shown_ms != 0);
    CHECK_EQ(v[0].merged, 7);
}

TEST(toast_queue, never_more_than_two_awards_on_screen) {
    std::vector<Toast> v;
    uint64_t now = 1000;
    for (int step = 0; step < 200; ++step, now += 50) {
        if (step % 7 == 0) v.push_back(award("A" + std::to_string(step), now));
        toast_queue::tick(v, now);
        CHECK(shown_awards(v) <= toast_queue::kMaxAwards);
        // At most one banner waits: a single award or the folded one.
        int waiting = 0;
        for (const auto& t : v)
            if (!t.shown_ms) ++waiting;
        CHECK(waiting <= 1);
    }
}

TEST(toast_queue, a_late_award_folds_into_the_waiting_banner) {
    std::vector<Toast> v;
    for (int i = 0; i < 5; ++i) v.push_back(award("A" + std::to_string(i), 1000));
    toast_queue::tick(v, 1000);
    CHECK_EQ(v.back().merged, 3);
    v.push_back(award("late", 1100));
    v.push_back(award("later", 1100));
    toast_queue::tick(v, 1100);
    CHECK_EQ(v.size(), size_t(3));
    CHECK_EQ(v.back().merged, 5);
    CHECK_STR(v.back().title, "5 MORE AWARDS");
}

TEST(toast_queue, other_notifications_never_wait) {
    std::vector<Toast> v;
    for (int i = 0; i < 4; ++i) v.push_back(award("A" + std::to_string(i), 1000));
    v.emplace_back("STATE 1 SAVED", "", 1000 + 2500, "SAVE STATE");
    toast_queue::tick(v, 1000);
    bool state_up = false;
    for (const auto& t : v)
        if (t.caption == "SAVE STATE") state_up = t.shown_ms != 0 && t.until_ms == 3500;
    CHECK(state_up);
}

TEST(toast_queue, retroachievements_notices_never_wait_either) {
    // RA's notices carry their points apart from award points, so an unlock
    // never joins the awards' queue or folds into "N MORE AWARDS".
    std::vector<Toast> v;
    for (int i = 0; i < 4; ++i) v.push_back(award("A" + std::to_string(i), 1000));
    for (int i = 0; i < 3; ++i) {
        Toast t("RA " + std::to_string(i), "desc", 1000 + 5000, "RETROACHIEVEMENTS: 5 POINTS");
        t.retro = true;
        t.retro_points = 5;
        v.push_back(t);
    }
    toast_queue::tick(v, 1000);
    int ra_up = 0;
    for (const auto& t : v)
        if (t.retro && t.shown_ms && t.until_ms == 6000) ++ra_up;
    CHECK_EQ(ra_up, 3);
}

// Issue #207: RA's pop-ups at SMALL, the default, in the lower left corner.
namespace tl = toast_layout;

TEST(toast_layout, small_is_about_half_of_normal) {
    // A 720-line window, MENU SIZE NORMAL: both units 1. The faces' lines
    // there: 16 pixels for the captions and the game's letters alike.
    const float line = 16;
    const float normal_h = tl::normal_height(1, line, line);
    const float small_h = tl::small_height(1, line, line);
    CHECK_EQ(int(normal_h), 72);
    CHECK(small_h <= normal_h * 0.62f);
    CHECK(small_h >= line * 2);  // both lines fit
    const float normal_w = tl::normal_width(1, 1280);
    CHECK_EQ(int(normal_w), 500);
    // The widest a small one gets, and what "LOGGED IN AS PLAYER" (19
    // letters of the game's 8-pixel font) and "95 casual points" need.
    CHECK(tl::small_width(1, 10000, small_h, 1280) <= normal_w * 0.6f);
    const float typical = tl::small_width(1, 19 * 8 + 8 + 14, small_h, 1280);
    CHECK(typical <= normal_w * 0.5f);
    CHECK(typical >= 19 * 8 + 8 + 14);  // and it holds its text
    CHECK(typical >= tl::kSmallMinW);
}

TEST(toast_layout, small_ignores_menu_size_and_scales_with_the_window) {
    // 2560x1440 with the menu open at EXTRA LARGE (issue #207's picture):
    // the menu's unit is 4, the window's 2. Normal banners grow with the
    // menu; small ones only with the window.
    const float normal_h = tl::normal_height(4, 52, 64);
    const float small_h = tl::small_height(2, 32, 32);
    CHECK(small_h < normal_h * 0.5f);
    CHECK(tl::small_width(2, 10000, small_h, 2560) <= 2 * tl::kSmallMaxW);
    CHECK(tl::normal_width(4, 2560) >= 2000);
    // 4K: three times the 720-line sizes.
    CHECK_EQ(int(tl::small_height(3, 48, 48)), int(tl::small_height(1, 16, 16) * 3));
}

TEST(toast_layout, small_never_wider_than_the_window_leaves) {
    const float h = tl::small_height(0.62f, 10, 10);
    const float w = tl::small_width(0.62f, 10000, h, 200);
    CHECK(w <= 200 - 2 * 0.62f * tl::kSmallMargin + 0.01f);
    CHECK(w > 0);
}

TEST(toast_layout, two_small_pop_ups_stack_in_the_corner) {
    const float h = tl::small_height(1, 16, 16);
    const auto y = tl::place({{true, h}, {true, h}}, 720, 1, 1, 720);
    CHECK_EQ(y.size(), size_t(2));
    // The newer one lowest, a margin over the bottom; the older right above.
    CHECK_EQ(int(y[1] + h), int(720 - tl::kSmallMargin));
    CHECK_EQ(int(y[0] + h), int(y[1] - tl::kSmallGap));
    // Both in the lower quarter of the window.
    CHECK(y[0] > 720 * 0.75f);
}

TEST(toast_layout, normal_banners_stay_where_they_were) {
    // Before issue #207: the first at h - 14 - (72 + 10) * n, each next
    // 82 lower.
    const float h = 72;
    const auto y = tl::place({{false, h}, {false, h}}, 720, 1, 1, 720);
    CHECK_EQ(int(y[0]), int(720 - 14 - 82 * 2));
    CHECK_EQ(int(y[1]), int(720 - 14 - 82));
}

TEST(toast_layout, small_pop_ups_go_above_the_programs_own) {
    const float hn = 72, hs = tl::small_height(1, 16, 16);
    // An award, then two RA pop-ups, then a save notice: the award and the
    // notice at the bottom as before, the pop-ups above them.
    const auto y = tl::place({{false, hn}, {true, hs}, {true, hs}, {false, hn}}, 720, 1, 1, 720);
    CHECK_EQ(int(y[0]), int(720 - 14 - 82 * 2));
    CHECK_EQ(int(y[3]), int(720 - 14 - 82));
    CHECK_EQ(int(y[2] + hs), int(y[0] - tl::kSmallGap));
    CHECK(y[1] + hs <= y[2]);
}

TEST(toast_layout, small_pop_ups_clear_the_touch_d_pad) {
    // A phone: the d-pad's top at 400 of 720.
    const float hs = tl::small_height(1.5f, 24, 24);
    const auto y = tl::place({{true, hs}, {true, hs}}, 720, 1.5f, 1.5f, 400);
    CHECK(y[1] + hs <= 400 - 1.5f * tl::kSmallMargin + 0.01f);
    CHECK(y[0] + hs <= y[1]);
    CHECK(y[0] > 0);
}

// Issue #207, again: by default the top right corner, under what the program
// has there.
namespace {

std::vector<tl::Rect> touch_boxes(int w, int h) {
    // As draw_toasts and SHOW FPS see them: each button's square, padded.
    TouchControls t;
    t.layout(w, h, false, false, true, true);
    std::vector<tl::Rect> out;
    for (const TouchButton& b : t.buttons())
        out.push_back({b.cx - b.r * 1.15f, b.cy - b.r * 1.15f, b.r * 2.3f, b.r * 2.3f});
    return out;
}

bool clear_of(const tl::Rect& r, const std::vector<tl::Rect>& avoid) {
    for (const tl::Rect& a : avoid)
        if (tl::overlaps(r, a)) return false;
    return true;
}

bool inside(const tl::Rect& r, float w, float h) {
    return r.x >= 0 && r.y >= 0 && r.x + r.w <= w + 0.01f && r.y + r.h <= h + 0.01f;
}

} // namespace

TEST(toast_layout, top_right_stacks_downward_from_the_corner) {
    // 1280x720, nothing else up: the first a margin in from the top and the
    // right, the newer one under it, each right-aligned (they are as wide as
    // their text).
    const float h = tl::small_height(1, 16, 16), m = tl::kSmallMargin, gap = tl::kSmallGap;
    const auto r = tl::place_top_right({{0, 0, 210, h}, {0, 0, 180, h}}, 1280, 720, m, gap, {});
    CHECK_EQ(r.size(), size_t(2));
    CHECK_EQ(int(r[0].y), int(m));
    CHECK_EQ(int(r[0].x + r[0].w), int(1280 - m));
    CHECK_EQ(int(r[1].x + r[1].w), int(1280 - m));
    CHECK_EQ(int(r[1].y), int(r[0].y + h + gap));
    // Both in the top sixth, nowhere near the bottom's button hints.
    CHECK(r[1].y + h < 720 / 6);
    // And SCORE / TIME / RINGS are top left: on the right half.
    CHECK(r[0].x > 640 && r[1].x > 640);
}

TEST(toast_layout, top_right_goes_under_the_speedrun_timer_and_fps) {
    // The timer in its default corner (RTA and IGT, about 150x50 at 720p),
    // SHOW FPS under it as fps_counter::place puts it, then the pop-ups.
    const float h = tl::small_height(1, 16, 16);
    const tl::Rect timer{1280 - 10 - 150, 10, 150, 50};
    const fps_counter::Box fps = fps_counter::place(1280, 720, 2, 1, {{timer.x, timer.y, timer.w, timer.h}});
    const std::vector<tl::Rect> avoid{timer, {fps.x, fps.y, fps.w, fps.h}};
    const auto r = tl::place_top_right({{0, 0, 210, h}, {0, 0, 210, h}}, 1280, 720, tl::kSmallMargin,
                                       tl::kSmallGap, avoid);
    for (const tl::Rect& p : r) {
        CHECK(clear_of(p, avoid));
        CHECK(inside(p, 1280, 720));
    }
    CHECK(r[0].y >= fps.y + fps.h);
    CHECK(r[1].y >= r[0].y + h);
    // A timer the player moved to the lower right leaves the corner free.
    const tl::Rect low{1280 - 10 - 150, 720 - 60, 150, 50};
    const auto free = tl::place_top_right({{0, 0, 210, h}}, 1280, 720, tl::kSmallMargin, tl::kSmallGap, {low});
    CHECK_EQ(int(free[0].y), int(tl::kSmallMargin));
    // A tall splits list there (a dozen rows): under all of it.
    const tl::Rect splits{1280 - 10 - 260, 10, 260, 240};
    const auto under = tl::place_top_right({{0, 0, 210, h}}, 1280, 720, tl::kSmallMargin, tl::kSmallGap, {splits});
    CHECK(under[0].y >= 250);
}

TEST(toast_layout, top_right_on_a_phone_clears_the_award_counter_and_touch_buttons) {
    // 1520x720 and a portrait phone, touch controls on: the award counter's
    // tab top right, START top centre, FF / REW / MENU top left, the face
    // buttons bottom right. Two pop-ups at 1.5 units (a phone's text is a
    // little larger), and NORMAL ones too.
    for (const auto& [w, h] : std::vector<std::pair<float, float>>{{1520, 720}, {800, 360}, {412, 860}, {720, 1520}}) {
        std::vector<tl::Rect> avoid = touch_boxes(int(w), int(h));
        // Ui's units there: from the height, or 0.42 of the width if more.
        const float unit = std::clamp(std::max(h, w * 0.42f) / 720.0f, 0.62f, 3.0f);
        const tl::Rect award{w - 12 * unit - 110 * unit, 12 * unit, 110 * unit, 30 * unit};
        avoid.push_back(award);
        const float hs = tl::small_height(unit, 16 * unit, 16 * unit);
        const float ws = tl::small_width(unit, 10000, hs, w);
        const auto small = tl::place_top_right({{0, 0, ws, hs}, {0, 0, ws, hs}}, w, h, unit * tl::kSmallMargin,
                                               unit * tl::kSmallGap, avoid);
        const float hn = tl::normal_height(unit, 16 * unit, 16 * unit), wn = tl::normal_width(unit, w);
        const auto normal = tl::place_top_right({{0, 0, wn, hn}, {0, 0, wn, hn}}, w, h, unit * tl::kNormalEdge,
                                                unit * tl::kNormalGap, avoid);
        for (const auto* set : {&small, &normal})
            for (const tl::Rect& p : *set) {
                CHECK(clear_of(p, avoid));
                CHECK(inside(p, w, h));
                CHECK(p.y >= award.y + award.h);
            }
        CHECK(small[1].y >= small[0].y + hs);
    }
}

TEST(toast_layout, top_right_stays_in_the_window) {
    // More than fit: the last ones go over the one before rather than off
    // the window, and a window narrower than a pop-up keeps its left edge.
    const auto r = tl::place_top_right({{0, 0, 100, 60}, {0, 0, 100, 60}, {0, 0, 100, 60}}, 300, 150, 12, 6, {});
    for (const tl::Rect& p : r) CHECK(inside(p, 300, 150));
    CHECK_EQ(int(r[0].y), 12);
    CHECK_EQ(int(r[1].y), 12 + 60 + 6);
    CHECK_EQ(int(r[2].y), int(r[1].y));
    // Nor over a touch button low on the right that the stack ran into:
    // over the pop-up before it instead.
    const tl::Rect button{200, 100, 90, 40};
    const auto b = tl::place_top_right({{0, 0, 100, 40}, {0, 0, 100, 40}, {0, 0, 100, 40}}, 300, 150, 12, 6, {button});
    for (const tl::Rect& p : b) {
        CHECK(inside(p, 300, 150));
        CHECK(clear_of(p, {button}));
    }
    const auto narrow = tl::place_top_right({{0, 0, 400, 40}}, 300, 150, 12, 6, {});
    CHECK(narrow[0].x >= 0);
}
