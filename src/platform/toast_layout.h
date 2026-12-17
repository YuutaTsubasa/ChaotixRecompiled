// Where the notifications go (issue #207). The program's own notices (awards,
// TIME ATTACK, saves, VS RACE) are the large slanted banners stacked up from
// the lower left corner, laid out in the menu's units as they always were.
// RetroAchievements' pop-ups were the same banners, and two of them (logged
// in, the set loaded) covered half the screen; at SMALL, the default, they
// are about half as wide and a little over half as tall, two lines instead
// of three, in the same corner just above the program's own, in units that
// do not grow with MENU SIZE. With touch controls on they start above the
// d-pad, which is in that corner. No window needed, so the tests can check
// it.
#pragma once

#include <algorithm>
#include <vector>

namespace chaotix::toast_layout {

// SMALL, in units of Ui::base_px (1 at a 720-line window, MENU SIZE aside).
inline constexpr float kSmallMargin = 12;  // from the window's edges
inline constexpr float kSmallGap = 6;      // between two pop-ups
inline constexpr float kSmallPadY = 5;     // above the first line and below the second
inline constexpr float kSmallLineGap = 1;  // between them
inline constexpr float kSmallPadX = 6;     // past the slant, either end
inline constexpr float kSmallMinW = 160;
inline constexpr float kSmallMaxW = 300;
// The program's own banners, in units of Ui::px, as before.
inline constexpr float kNormalBottom = 14;
inline constexpr float kNormalGap = 10;
inline constexpr float kNormalMaxW = 500;
inline constexpr float kNormalEdge = 14;

// How far the banner's top edge is pushed right (and its bottom edge's end
// left): the slant, for either size.
inline float lean(float h) { return h * 0.28f; }

// A program notice: caption, title, description, as before.
inline float normal_height(float unit, float caption_h, float title_h) {
    return caption_h + title_h + caption_h + unit * 24;
}
inline float normal_width(float unit, float screen_w) {
    return std::min(screen_w - unit * kNormalEdge * 2, unit * kNormalMaxW);
}

// A SMALL pop-up: the title on one line (with its points or "RA" on the
// right), the description on the other.
inline float small_height(float base, float title_h, float text_h) {
    return title_h + text_h + base * (kSmallPadY * 2 + kSmallLineGap);
}
// As wide as its longer line needs (content_w), between the least and the
// most, and never wider than the window leaves.
inline float small_width(float base, float content_w, float h, float screen_w) {
    const float want = content_w + (lean(h) + base * kSmallPadX) * 2;
    const float most = std::min(base * kSmallMaxW, screen_w - base * kSmallMargin * 2);
    return std::max(0.0f, std::min(std::max(want, base * kSmallMinW), most));
}

struct Item {
    bool small = false;
    float h = 0;
};

// The top of each banner shown, in the order given (oldest first, so the
// newest of each kind is lowest). The program's own banners from the
// bottom, as before; the small pop-ups above them, or from the bottom when
// there are none, and never lower than small_floor (the d-pad's top with
// touch controls on; the window's height otherwise).
inline std::vector<float> place(const std::vector<Item>& items, float screen_h, float unit, float base,
                                float small_floor) {
    std::vector<float> y(items.size(), 0.0f);
    float at = screen_h - unit * kNormalBottom;
    bool any_normal = false;
    for (size_t i = items.size(); i-- > 0;) {
        if (items[i].small) continue;
        at -= items[i].h + unit * kNormalGap;
        y[i] = at;
        any_normal = true;
    }
    float bottom = std::min(any_normal ? at - base * kSmallGap : screen_h - base * kSmallMargin,
                            small_floor - base * kSmallMargin);
    for (size_t i = items.size(); i-- > 0;) {
        if (!items[i].small) continue;
        bottom -= items[i].h;
        y[i] = bottom;
        bottom -= base * kSmallGap;
    }
    return y;
}

} // namespace chaotix::toast_layout
