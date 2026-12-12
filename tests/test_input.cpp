// Opposite directions held together (input/input.h, issue #93): the game must
// only ever see what a Mega Drive pad can send. No window needed.
#include "input/input.h"

#include "test_framework.h"

using namespace chaotix;

TEST(opposite_directions, one_direction_passes_through) {
    OppositeDirections o;
    CHECK_EQ(o.clean(PAD_RIGHT | PAD_C), uint16_t(PAD_RIGHT | PAD_C));
    CHECK_EQ(o.clean(PAD_UP | PAD_LEFT), uint16_t(PAD_UP | PAD_LEFT));
    CHECK_EQ(o.clean(0), uint16_t(0));
}

TEST(opposite_directions, the_newer_direction_wins) {
    // Holding right, then pressing left without letting go: a turn.
    OppositeDirections o;
    CHECK_EQ(o.clean(PAD_RIGHT | PAD_C), uint16_t(PAD_RIGHT | PAD_C));
    CHECK_EQ(o.clean(PAD_RIGHT | PAD_LEFT | PAD_C), uint16_t(PAD_LEFT | PAD_C));
    CHECK_EQ(o.clean(PAD_RIGHT | PAD_LEFT | PAD_C), uint16_t(PAD_LEFT | PAD_C));
    // Letting left go hands the axis back to right, still held.
    CHECK_EQ(o.clean(PAD_RIGHT | PAD_C), uint16_t(PAD_RIGHT | PAD_C));
    // And the other way round.
    CHECK_EQ(o.clean(PAD_RIGHT | PAD_LEFT), uint16_t(PAD_LEFT));
    CHECK_EQ(o.clean(PAD_LEFT), uint16_t(PAD_LEFT));
    CHECK_EQ(o.clean(PAD_LEFT | PAD_RIGHT), uint16_t(PAD_RIGHT));
}

TEST(opposite_directions, both_on_the_same_frame_cancel) {
    OppositeDirections o;
    CHECK_EQ(o.clean(PAD_LEFT | PAD_RIGHT | PAD_A), uint16_t(PAD_A));
    CHECK_EQ(o.clean(PAD_LEFT | PAD_RIGHT | PAD_A), uint16_t(PAD_A));
    CHECK_EQ(o.clean(PAD_LEFT | PAD_A), uint16_t(PAD_LEFT | PAD_A));
}

TEST(opposite_directions, the_axes_are_separate) {
    OppositeDirections o;
    CHECK_EQ(o.clean(PAD_UP | PAD_RIGHT), uint16_t(PAD_UP | PAD_RIGHT));
    CHECK_EQ(o.clean(PAD_UP | PAD_DOWN | PAD_RIGHT | PAD_LEFT), uint16_t(PAD_DOWN | PAD_LEFT));
    CHECK_EQ(o.clean(PAD_UP | PAD_RIGHT | PAD_LEFT), uint16_t(PAD_UP | PAD_LEFT));
}

// The menu on SELECT + START (input/menu_chord.h, issue #166): the pair opens
// the menu whichever comes first within the window, the START that makes it
// never reaches the game, and START and SELECT alone keep their meaning.
#include "input/menu_chord.h"

namespace {
using menu_chord::Button;
using menu_chord::Chord;
using menu_chord::kWindowMs;
constexpr auto kSel = Button::Select;
constexpr auto kSt = Button::Start;
}

TEST(menu_chord, select_then_start_opens_the_menu_and_start_never_reaches_the_game) {
    Chord c;
    CHECK(!c.press(kSel, 1000));
    CHECK(c.game_sees(kSel, true, 1000));     // MODE until the pair is made
    CHECK(c.press(kSt, 5000));                // any time later: the pair
    CHECK(!c.game_sees(kSt, true, 5000));
    CHECK(!c.game_sees(kSel, true, 5000));
    // Held on and on, still not the game's: nothing pauses behind the menu.
    CHECK(!c.game_sees(kSt, true, 9000));
    // SELECT let go first: START stays the menu's until it is let go too.
    c.release(kSel, 9100);
    CHECK(!c.game_sees(kSel, false, 9100));
    CHECK(!c.game_sees(kSt, true, 9200));
    c.release(kSt, 9300);
    CHECK(!c.game_sees(kSt, false, 9300));    // and no late tap either
    CHECK(!c.game_sees(kSt, false, 9400));
}

TEST(menu_chord, start_then_select_inside_the_window_opens_the_menu) {
    Chord c;
    CHECK(!c.press(kSt, 1000));
    CHECK(!c.game_sees(kSt, true, 1000));     // held back, waiting
    CHECK(!c.game_sees(kSt, true, 1050));
    CHECK(c.press(kSel, 1000 + kWindowMs));   // the edge of the window counts
    CHECK(!c.game_sees(kSt, true, 1200));
    CHECK(!c.game_sees(kSel, true, 1200));    // that SELECT is not MODE either
    c.release(kSt, 1300);
    c.release(kSel, 1310);
    CHECK(!c.game_sees(kSt, false, 1320));
    CHECK(!c.game_sees(kSel, false, 1320));
}

TEST(menu_chord, start_then_select_too_late_is_a_pause_and_mode) {
    Chord c;
    CHECK(!c.press(kSt, 1000));
    CHECK(!c.game_sees(kSt, true, 1000 + kWindowMs));
    CHECK(c.game_sees(kSt, true, 1001 + kWindowMs));   // no SELECT came: START
    CHECK(!c.press(kSel, 1300));                        // and this is just MODE
    CHECK(c.game_sees(kSel, true, 1300));
    CHECK(c.game_sees(kSt, true, 1300));
    // Even without a read in between, the window is the window.
    Chord d;
    CHECK(!d.press(kSt, 1000));
    CHECK(!d.press(kSel, 1001 + kWindowMs));
    CHECK(d.game_sees(kSt, true, 1200));
}

TEST(menu_chord, a_tap_of_start_alone_still_reaches_the_game) {
    Chord c;
    CHECK(!c.press(kSt, 1000));
    CHECK(!c.game_sees(kSt, true, 1016));
    c.release(kSt, 1040);                     // let go inside the window
    // The game is owed it: shown from now for as long as it was held (40 ms),
    // but at least two frames.
    CHECK(c.game_sees(kSt, false, 1041));
    CHECK(c.game_sees(kSt, false, 1079));
    CHECK(!c.game_sees(kSt, false, 1080));
    // A very short tap is still two frames long.
    Chord d;
    CHECK(!d.press(kSt, 1000));
    d.release(kSt, 1002);
    CHECK(d.game_sees(kSt, false, 1003));
    CHECK(d.game_sees(kSt, false, 1035));
    CHECK(!d.game_sees(kSt, false, 1036));
    // A START held long under, say, the open menu, then let go: the tap is
    // not longer than the window.
    Chord e;
    CHECK(!e.press(kSt, 1000));
    e.release(kSt, 5000);
    CHECK(e.game_sees(kSt, false, 5000 + kWindowMs - 1));
    CHECK(!e.game_sees(kSt, false, 5000 + kWindowMs));
}

TEST(menu_chord, select_alone_is_mode) {
    Chord c;
    CHECK(!c.press(kSel, 1000));
    CHECK(c.game_sees(kSel, true, 1000));
    CHECK(c.game_sees(kSel, true, 3000));
    c.release(kSel, 3000);
    CHECK(!c.game_sees(kSel, false, 3000));
}

TEST(menu_chord, repeated_presses_toggle_each_time) {
    // SELECT held, START tapped three times: open, close, open. None of the
    // three START presses reaches the game.
    Chord c;
    CHECK(!c.press(kSel, 0));
    for (uint64_t t = 1000; t < 4000; t += 1000) {
        CHECK(c.press(kSt, t));
        CHECK(!c.game_sees(kSt, true, t + 10));
        c.release(kSt, t + 100);
        CHECK(!c.game_sees(kSt, false, t + 101));
    }
    // SELECT let go and pressed again while START is held: START came first
    // and long ago, so this SELECT is MODE, not the pair.
    c.release(kSel, 5000);
    CHECK(!c.press(kSt, 6000));
    CHECK(c.game_sees(kSt, true, 6200));
    CHECK(!c.press(kSel, 6300));
    // A press already down is not pressed again (a repeated event).
    Chord d;
    CHECK(!d.press(kSel, 0));
    CHECK(d.press(kSt, 10));
    CHECK(!d.press(kSt, 20));
    CHECK(!d.press(kSel, 30));
}

TEST(menu_chord, a_button_down_without_an_event_is_the_games) {
    // Pressed before the setting was chosen, or while the window was
    // elsewhere: the chord knows nothing of it, and the game gets it.
    Chord c;
    CHECK(c.game_sees(kSt, true, 1000));
    CHECK(c.game_sees(kSel, true, 1000));
    // A release that never came as an event is caught by the read.
    Chord d;
    CHECK(!d.press(kSel, 0));
    CHECK(d.press(kSt, 10));
    CHECK(!d.game_sees(kSt, false, 20));      // up on the pad: let go
    CHECK(!d.game_sees(kSel, false, 20));
    CHECK(d.game_sees(kSt, true, 30));        // and the next hold is the game's
    CHECK(d.game_sees(kSel, true, 30));
}

TEST(menu_chord, the_setting_decides_what_the_game_sees) {
    Chord c;
    // SELECT as the menu button: never MODE; START as ever.
    CHECK(!menu_chord::game_sees("back", c, "back", true, 0));
    CHECK(menu_chord::game_sees("back", c, "start", true, 0));
    CHECK(menu_chord::game_sees("back", c, "a", true, 0));
    // Any other single button: everything passes untouched.
    CHECK(menu_chord::game_sees("leftstick", c, "back", true, 0));
    CHECK(menu_chord::game_sees("leftstick", c, "start", true, 0));
    CHECK(!menu_chord::game_sees("leftstick", c, "start", false, 0));
    // SELECT + START: the chord decides SELECT and START, nothing else.
    CHECK(menu_chord::game_sees("back+start", c, "a", true, 0));
    CHECK(!c.press(kSt, 100));
    CHECK(!menu_chord::game_sees("back+start", c, "start", true, 110));
    CHECK(menu_chord::game_sees("back+start", c, "start", true, 101 + kWindowMs));
    // Two pads have a chord each: one player's SELECT does not pair with the
    // other's START.
    Chord p1, p2;
    CHECK(!p1.press(kSel, 0));
    CHECK(!p2.press(kSt, 10));
    CHECK(p1.game_sees(kSel, true, 20));
}
