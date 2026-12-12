// See menu_chord.h.
#include "input/menu_chord.h"

#include <algorithm>

namespace chaotix::menu_chord {

bool Chord::press(Button b, uint64_t now) {
    if (b == Button::Select) {
        if (select_down_) return false;
        select_down_ = true;
        // START first, then SELECT inside the window: the pair, and that
        // START never reaches the game.
        if (start_down_ && start_waiting_ && now - start_at_ <= kWindowMs) {
            start_waiting_ = false;
            start_taken_ = select_taken_ = true;
            return true;
        }
        // Otherwise SELECT is MODE, START (if down) already the game's.
        return false;
    }
    if (start_down_) return false;
    start_down_ = true;
    if (select_down_) {
        // SELECT held, then START: the pair at once. SELECT was the game's
        // MODE until now, which this game ignores; from here it is not.
        start_taken_ = select_taken_ = true;
        return true;
    }
    start_waiting_ = true;
    start_at_ = now;
    return false;
}

void Chord::release(Button b, uint64_t now) {
    if (b == Button::Select) {
        select_down_ = false;
        select_taken_ = false;
        return;
    }
    // Let go before the game saw it and without SELECT: a tap the game is
    // still owed, as long as it was held (at least two frames, at most the
    // window, so a START held under the open menu is not replayed later).
    if (start_waiting_ && !start_taken_) {
        const uint64_t held = now - start_at_;
        tap_until_ = now + std::clamp(held, kMinTapMs, kWindowMs);
    }
    start_down_ = start_waiting_ = start_taken_ = false;
}

bool Chord::game_sees(Button b, bool held, uint64_t now) {
    if (b == Button::Select) {
        // Up on the pad: whatever was taken has been let go (a release that
        // never came as an event, say, while the window lost focus).
        if (!held) { select_down_ = select_taken_ = false; return false; }
        return !select_taken_;
    }
    if (!held) {
        start_down_ = start_waiting_ = start_taken_ = false;
        return tap_until_ > now;
    }
    if (start_taken_) return false;
    // Down without a press seen (pressed before the setting was chosen, or
    // while the window was elsewhere): the game's, as it always was.
    if (!start_down_) return true;
    if (start_waiting_) {
        if (now - start_at_ <= kWindowMs) return tap_until_ > now;
        start_waiting_ = false;  // no SELECT came: START is the game's from here
    }
    return true;
}

bool chord_button(const std::string& name, Button* out) {
    if (name == "back") { *out = Button::Select; return true; }
    if (name == "start") { *out = Button::Start; return true; }
    return false;
}

bool game_sees(const std::string& menu_button, Chord& chord, const std::string& name, bool held, uint64_t now) {
    if (menu_button == kSelect) return name == "back" ? false : held;
    if (menu_button != kSelectStart) return held;
    Button b;
    if (!chord_button(name, &b)) return held;
    return chord.game_sees(b, held, now);
}

} // namespace chaotix::menu_chord
