// The menu button on a pad can be SELECT, or SELECT and START together
// (issue #166): a handheld such as the ROG Ally keeps its Guide button for its
// own overlay, and its stick clicks are awkward to reach.
//
// SELECT is the emulated pad's MODE button, which this game never reads, so
// as the menu button it is simply kept from the game. SELECT + START is
// harder: START alone has to go on pausing the game, but the START that
// completes the pair must not, or the game would pause behind the menu. So
// on that setting a START pressed without SELECT is held back from the game
// for a moment (kWindowMs): if SELECT follows inside it, the pair opens the
// menu and the game never saw that START; if not, START reaches the game a
// moment late, for as long as it was held. A START pressed while SELECT is
// already down opens the menu at once.
//
// Everything is decided here, before the pad is turned into the Mega Drive
// pad word the game reads, so netplay and input recordings carry the word as
// the game saw it, and a replay plays back the same. Pure logic, no SDL: the
// caller says what was pressed and when, in milliseconds.
#pragma once

#include <cstdint>
#include <string>

namespace chaotix::menu_chord {

// Config::menu_button's values for the two (any other value is the SDL name
// of one button). "back" is what SDL calls SELECT / VIEW / SHARE / minus.
inline constexpr char kSelect[] = "back";
inline constexpr char kSelectStart[] = "back+start";

// How long a START pressed on its own waits for SELECT to join it. Short
// enough that a pause a tenth of a second late goes unnoticed, long enough
// for two thumbs that meant to press together.
constexpr uint64_t kWindowMs = 100;
// The least a held-back tap of START is shown to the game for: two frames,
// so the game's once-a-frame read cannot miss it.
constexpr uint64_t kMinTapMs = 34;

enum class Button { Select, Start };

// One pad's SELECT and START. Each pad has its own, so one player's SELECT
// and the other's START never make a pair.
class Chord {
public:
    // A press, from the pad's button events. True when it completes the pair
    // (the caller opens or closes the menu if that is the setting).
    bool press(Button b, uint64_t now_ms);
    void release(Button b, uint64_t now_ms);
    // Whether the game sees the button, given whether it is down on the pad
    // now. Read every pass, before the frame runs.
    bool game_sees(Button b, bool held, uint64_t now_ms);

private:
    bool select_down_ = false;
    bool start_down_ = false;
    bool start_waiting_ = false;    // START down on its own, waiting for SELECT
    uint64_t start_at_ = 0;
    bool start_taken_ = false;      // this START made the pair: never the game's
    bool select_taken_ = false;     // and this SELECT
    uint64_t tap_until_ = 0;        // a held-back tap, shown to the game till then
};

// What the game sees of one SDL button on a pad, given the menu button
// setting: SELECT on its own never reaches it as MODE; with SELECT + START
// the chord decides; anything else passes as it is.
bool game_sees(const std::string& menu_button, Chord& chord, const std::string& sdl_name, bool held,
               uint64_t now_ms);

// The chord's button an SDL button name stands for, if any.
bool chord_button(const std::string& sdl_name, Button* out);

} // namespace chaotix::menu_chord
