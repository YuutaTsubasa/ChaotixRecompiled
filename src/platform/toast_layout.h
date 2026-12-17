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
//
// POP-UP CORNER (issue #207, again): by default they go to the top right
// corner instead, where they are clear of the menus' yellow button hints
// along the bottom, stacked downward: the oldest at the top, each newer one
// under it, so a pop-up already up never moves when another arrives. The
// program's own top-right things (the speedrun timer, the touch screen's
// award counter, SHOW FPS, the touch buttons) come first: a pop-up that
// would cover one goes under it. BOTTOM LEFT is the placement above.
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

// The top right corner (place_top_right), in window pixels.
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};
inline bool overlaps(const Rect& a, const Rect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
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

// The top right corner: each pop-up (w x h, oldest first) right-aligned
// `margin` in from the window's right edge, the first `margin` down from the
// top and each next `gap` under the one before. One that would come within
// `gap` of anything in `avoid` goes down under it, as many times as it
// takes (they may be stacked); none goes past the window's left edge. One
// with no room left under the others (a small window, many at once) goes
// over the one before it rather than over anything else, the newest on top;
// the first, in the same case, as low as the window allows.
inline std::vector<Rect> place_top_right(const std::vector<Rect>& sizes, float screen_w, float screen_h,
                                         float margin, float gap, const std::vector<Rect>& avoid) {
    std::vector<Rect> out;
    out.reserve(sizes.size());
    float y = margin;
    for (const Rect& s : sizes) {
        Rect r{std::max(0.0f, screen_w - margin - s.w), y, s.w, s.h};
        for (size_t guard = 0; guard <= avoid.size(); ++guard) {
            bool moved = false;
            for (const Rect& a : avoid) {
                if (a.w <= 0 || a.h <= 0) continue;
                const Rect near{a.x - gap, a.y - gap, a.w + gap * 2, a.h + gap * 2};
                if (overlaps(r, near)) {
                    r.y = a.y + a.h + gap;
                    moved = true;
                }
            }
            if (!moved) break;
        }
        if (r.y + r.h > screen_h) {
            if (!out.empty()) r.y = out.back().y;
            r.y = std::max(0.0f, std::min(r.y, screen_h - r.h));
        }
        out.push_back(r);
        y = r.y + r.h + gap;
    }
    return out;
}

} // namespace chaotix::toast_layout
