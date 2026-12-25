#include "input/device_assign.h"
#include "platform/menu.h"
#include "frontend/vs_race.h"
#include "platform/award_art.h"
#include "runtime/physics.h"
#include "runtime/tether.h"
#include "runtime/lobby.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>

#include "frontend/backdrop.h"
#include "frontend/config.h"
#include "input/menu_chord.h"
#include "frontend/ghost.h"
#include "frontend/level_select.h"
#include "frontend/rumble.h"
#include "frontend/speedrun.h"
#include "game/achievements.h"
#include "game/cheats.h"

namespace chaotix {

namespace {

// The hint lines along the foot of the pages ("Up/Down choose ..."), in the
// pixel face like the rest of the menu rather than a smooth one among the
// pixel art (issue #96).
constexpr ui::Font kHintFont = ui::Font::PixelSmall;
// The notes beside a page's entries ("JUMP", "NOT USED BY THIS GAME"): the
// same small letters, so with the game's font on they are its letters too.
constexpr ui::Font kNoteFont = ui::Font::PixelSmall;

// Menus of this era shout, so the labels are upper case and the selected one
// carries a marker rather than a highlight bar.
const char* kAspectNames[] = {"AUTO", "4:3", "16:9", "16:10", "21:9", "CUSTOM"};
// In ScaleMode's order (renderer/viewport.h: Integer, Fit, Stretch).
const char* kScaleNames[] = {"INTEGER", "FIT", "STRETCH"};
const char* kWindowNames[] = {"WINDOW", "BORDERLESS", "FULLSCREEN"};
const char* kTouchNames[] = {"AUTO", "ON", "OFF"};

std::string on_off(bool v) { return v ? "ON" : "OFF"; }

// Steps a value through a list, wrapping at both ends.
template <typename T>
void cycle(T& value, int count, int step) {
    int i = int(value) + step;
    while (i < 0) i += count;
    value = T(i % count);
}

} // namespace

bool Menu::is_row_page(Page p) { return p == Page::Main; }

bool Menu::is_list_page(Page p) {
    return p == Page::Front || p == Page::Options || p == Page::Controls || p == Page::Keys ||
           p == Page::States || p == Page::StateKeys ||
           p == Page::TimeAttack || p == Page::Cheats || p == Page::Video || p == Page::Sound ||
           p == Page::Input || p == Page::Extras || p == Page::Lobby || p == Page::Mods || p == Page::ModInfo ||
           p == Page::Music || p == Page::Speedrun || p == Page::Netplay ||
           p == Page::Tether || p == Page::LevelSelect || p == Page::SaveData ||
           p == Page::Tour || p == Page::TourSlot || p == Page::Codes ||
           p == Page::RetroAchievements || p == Page::VsRace || p == Page::VsRules || p == Page::VsTeams || p == Page::VsPause ||
           p == Page::MoreControls;
}

// Where BACK and Escape go from a page below another one.
Menu::Page Menu::parent_of(Page p) const {
    switch (p) {
    case Page::Video: case Page::Sound: case Page::Input: case Page::Extras: return Page::Options;
    case Page::Cheats: case Page::Lobby: return Page::Extras;
    case Page::Codes: return Page::Cheats;
    case Page::Tether: return Page::Options;
    case Page::SaveData: return Page::Options;
    case Page::TourSlot: case Page::TourRoute: return Page::Tour;
    case Page::Speedrun: return Page::Extras;
    case Page::RetroAchievements: return Page::Extras;
    case Page::Mods: return Page::Extras;
    case Page::ModInfo: return Page::Mods;
    case Page::Keys: return keys_player_ > 1 ? Page::MoreControls : Page::Controls;
    case Page::StateKeys: return Page::Controls;
    case Page::VsRules: case Page::VsTeams: return Page::VsRace;
    case Page::MoreControls: return Page::Controls;
    default: return Page::Closed;
    }
}

void Menu::set_page(Page p) {
    if (p != Page::Mods && p != Page::ModInfo) leave_mods();
    forget_password();
    if (is_row_page(p) || p == Page::Front) return_to_ = p;
    const Page from = page_;
    page_ = p;
    if (transitions_ && p != from) page_opened_ms_ = std::max<uint64_t>(1, SDL_GetTicks());
    selected_ = 0;
    scroll_ = 0;
    anim_ = 0;
    awaiting_.clear();
    editing_ = nullptr;
    confirm_reset_ = false;
    confirm_slot_ = -1;
    confirm_code_ = -1;
    confirm_surrender_ = -1;
    confirm_remove_ = -1;
    if (p != from) {
        code_draft_.clear();
        code_error_.clear();
    }
    info_lines_.clear();
    if (p == Page::Front) build_front();
    else if (p == Page::Main) build_main();
    else if (p == Page::Options) build_options();
    else if (p == Page::Video) build_video();
    else if (p == Page::Sound) build_sound();
    else if (p == Page::Input) build_input();
    else if (p == Page::Extras) build_extras();
    else if (p == Page::Controls) build_controls();
    else if (p == Page::Keys) build_keys();
    else if (p == Page::States) build_states();
    else if (p == Page::StateKeys) build_state_keys();
    else if (p == Page::TimeAttack) build_time_attack();
    else if (p == Page::LevelSelect) build_level_select();
    else if (p == Page::Cheats) build_cheats();
    else if (p == Page::Codes) build_codes();
    else if (p == Page::Lobby) build_lobby();
    else if (p == Page::Tether) build_tether();
    else if (p == Page::SaveData) build_save_data();
    else if (p == Page::Speedrun) build_speedrun();
    else if (p == Page::Netplay) build_netplay();
    else if (p == Page::VsRace) build_vs_race();
    else if (p == Page::VsRules) build_vs_rules();
    else if (p == Page::VsTeams) build_vs_teams();
    else if (p == Page::MoreControls) build_more_controls();
    else if (p == Page::VsPause) build_vs_pause();
    else if (p == Page::RetroAchievements) {
        ra_user_ = hooks_.ra_user ? hooks_.ra_user() : std::string();
        build_retro();
    } else if (p == Page::Tour) {
        build_tour();
        if (from == Page::TourSlot || from == Page::TourRoute) selected_ = std::clamp(tour_slot_, 0, int(items_.size()) - 1);
    } else if (p == Page::TourSlot) build_tour_slot();
    else if (p == Page::Mods) {
        build_mods();
        // Back from a pack's page: on that pack again. The built-in mods are
        // one row further down, under their heading.
        const std::vector<mod_packs::Pack>* list = packs();
        if (from == Page::ModInfo && list && mod_index_ < list->size()) {
            const size_t row = mod_index_ + ((*list)[mod_index_].builtin ? 1 : 0);
            if (row < items_.size()) selected_ = int(row);
        }
        // Never on a heading: with no packs the page starts with BUILT-IN MODS.
        while (selected_ + 1 < int(items_.size()) && items_[size_t(selected_)].read_only) ++selected_;
    } else if (p == Page::ModInfo) build_mod_info();
    else if (p == Page::Music) {
        // Back to where it was opened from: the front end or SOUND.
        if (from != Page::Music) music_back_ = from == Page::Front ? Page::Front : Page::Sound;
        build_music();
    } else items_.clear();
}

void Menu::close() {
    if (editing_) end_edit(true);
    forget_password();
    leave_mods();
    page_ = Page::Closed;
}

void Menu::leave_mods() {
    if (!mods_dirty_) return;
    mods_dirty_ = false;
    if (hooks_.reload_mods) hooks_.reload_mods();
}

void Menu::open_front() {
    revealed_ = false;  // before PUSH START, only the hint until a press
    set_page(Page::Front);
}

void Menu::toggle() {
    // In a VS RACE the race's own page stands in for the pause menu: it holds
    // both games (or neither), and OPTIONS is no place to be in a race.
    if (open()) close();
    else set_page(hooks_.vs_racing && hooks_.vs_racing() ? Page::VsPause : Page::Main);
}

void Menu::show_achievements() { set_page(Page::Achievements); }

bool Menu::show_page(const std::string& name) {
    if (name == "front") { revealed_ = true; set_page(Page::Front); }  // asked for: shown at once
    else if (name == "timeattack") set_page(Page::TimeAttack);
    else if (name == "levelselect") set_page(Page::LevelSelect);
    else if (name == "zonetour") set_page(Page::Tour);
    else if (name == "tourslot") { tour_slot_ = 0; set_page(Page::TourSlot); }
    else if (name == "tourroute") show_tour_route(0, zone_tour::Event::None);
    else if (name == "cheats") set_page(Page::Cheats);
    else if (name == "codes") set_page(Page::Codes);
    else if (name == "lobby") set_page(Page::Lobby);
    else if (name == "gameplay") set_page(Page::Tether);
    else if (name == "savedata") set_page(Page::SaveData);
    else if (name == "speedrun") set_page(Page::Speedrun);
    else if (name == "netplay") set_page(Page::Netplay);
    else if (name == "vsrace") set_page(Page::VsRace);
    else if (name == "vsrules") set_page(Page::VsRules);
    else if (name == "vsteams") set_page(Page::VsTeams);
    else if (name == "morecontrols") set_page(Page::MoreControls);
    else if (name == "vspause") set_page(Page::VsPause);
    else if (name == "retroachievements") set_page(Page::RetroAchievements);
    else if (name == "controls") set_page(Page::Controls);
    else if (((name.rfind("keys", 0) == 0 && name.size() == 5) || (name.rfind("pad", 0) == 0 && name.size() == 4)) &&
             name.back() >= '1' && name.back() < '1' + kVsMaxPlayers) {
        keys_pad_ = name.rfind("pad", 0) == 0;
        keys_player_ = name.back() - '1';
        set_page(Page::Keys);
    }
    else if (name == "main") set_page(Page::Main);
    else if (name == "states") set_page(Page::States);
    else if (name == "statekeys") set_page(Page::StateKeys);
    else if (name == "options") set_page(Page::Options);
    else if (name == "video") set_page(Page::Video);
    else if (name == "sound") set_page(Page::Sound);
    else if (name == "input") set_page(Page::Input);
    else if (name == "extras") set_page(Page::Extras);
    else if (name == "mods") set_page(Page::Mods);
    else if (name == "music") set_page(Page::Music);
    else if (name == "awards") set_page(Page::Achievements);
    else return false;
    return true;
}

std::string Menu::page_name() const {
    switch (page_) {
    case Page::Front: return "front";
    case Page::Main: return "main";
    case Page::Options: return "options";
    case Page::Video: return "video";
    case Page::Sound: return "sound";
    case Page::Input: return "input";
    case Page::Extras: return "extras";
    case Page::Controls: return "controls";
    case Page::Keys: return "keys";
    case Page::TimeAttack: return "timeattack";
    case Page::LevelSelect: return "levelselect";
    case Page::Tour: return "zonetour";
    case Page::TourSlot: return "tourslot";
    case Page::TourRoute: return "tourroute";
    case Page::Achievements: return "awards";
    case Page::Cheats: return "cheats";
    case Page::Codes: return "codes";
    case Page::States: return "states";
    case Page::StateKeys: return "statekeys";
    case Page::Lobby: return "lobby";
    case Page::Tether: return "gameplay";
    case Page::SaveData: return "savedata";
    case Page::Speedrun: return "speedrun";
    case Page::Netplay: return "netplay";
    case Page::VsRace: return "vsrace";
    case Page::VsRules: return "vsrules";
    case Page::VsTeams: return "vsteams";
    case Page::MoreControls: return "morecontrols";
    case Page::VsPause: return "vspause";
    case Page::RetroAchievements: return "retroachievements";
    case Page::Mods: return "mods";
    case Page::ModInfo: return "modinfo";
    case Page::Music: return "music";
    default: return "";
    }
}

void Menu::select_row(const std::string& label) {
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].label == label && !items_[i].read_only) selected_ = int(i);
}

std::vector<std::string> Menu::labels() const {
    std::vector<std::string> out;
    for (const Item& it : items_) out.push_back(it.label);
    return out;
}

std::string Menu::selected_label() const {
    if (selected_ < 0 || selected_ >= int(items_.size())) return "";
    return items_[size_t(selected_)].label;
}

std::string Menu::selected_value() const {
    if (selected_ < 0 || selected_ >= int(items_.size()) || !items_[size_t(selected_)].value) return "";
    return items_[size_t(selected_)].value();
}

std::string Menu::selected_note() const {
    if (selected_ < 0 || selected_ >= int(items_.size())) return "";
    return items_[size_t(selected_)].note;
}

int Menu::zoom() const { return open() && cfg_ ? cfg_->menu_zoom() : 0; }

std::vector<std::pair<int, SDL_FRect>> Menu::drawn_rows() const {
    std::vector<std::pair<int, SDL_FRect>> out;
    for (const Hit& h : hits_)
        if (h.index >= 0) out.push_back({h.index, h.r});
    return out;
}

// The front end: what pressing Start on the title screen reaches. START GAME
// hands over to the game's own menus, so nothing the original offers is lost.
void Menu::build_front() {
    items_.clear();
    items_.push_back({"START GAME", {}, [this](int) {
        close();
        if (hooks_.start_game) hooks_.start_game();
    }});
    // Issue #160: the game as one straight road (frontend/zone_tour.h).
    items_.push_back({"ZONE TOUR", {}, [this](int) { set_page(Page::Tour); }});
    // Issue #90: a newer release, when the check at start found one, under
    // the two ways to play where the title screen shows it. Its page opens in the
    // browser, with the downloads.
    if (const std::string v = hooks_.new_version ? hooks_.new_version() : std::string(); !v.empty())
        items_.push_back({"NEW VERSION " + v, {}, [this](int) { if (hooks_.open_new_version) hooks_.open_new_version(); }});
    items_.push_back({"TIME ATTACK", {}, [this](int) { set_page(Page::TimeAttack); }});
    items_.push_back({"LEVEL SELECT", {}, [this](int) { set_page(Page::LevelSelect); }});
    items_.push_back({"OPTIONS", {}, [this](int) { set_page(Page::Options); }});
    items_.push_back({"CONTROLS", {}, [this](int) { set_page(Page::Controls); }});
    items_.push_back({"MUSIC PLAYER", {}, [this](int) { set_page(Page::Music); }});
    items_.push_back({"AWARDS", {}, [this](int) { set_page(Page::Achievements); }});
    // Issue #46: online two-player, hosted or joined from here. Near the end,
    // so the entries above keep their places.
    items_.push_back({"NETPLAY", {}, [this](int) { set_page(Page::Netplay); }});
    // Issue #203: two players racing, on one screen or online. After
    // NETPLAY for the same reason.
    items_.push_back({"VS RACE", {}, [this](int) { set_page(Page::VsRace); }});
    items_.push_back({"QUIT", {}, [this](int) { if (hooks_.quit) hooks_.quit(); }});
}

// The pause menu: the game has been handed control, so this can give it back
// or take it away again.
void Menu::build_main() {
    items_.clear();
    items_.push_back({"RESUME", {}, [this](int) { close(); }});
    // Save states and rewind (issue #40): a page of their own, so that the
    // row stays short enough for a phone.
    items_.push_back({"STATES", {}, [this](int) { set_page(Page::States); }});
    items_.push_back({"OPTIONS", {}, [this](int) { set_page(Page::Options); }});
    items_.push_back({"CONTROLS", {}, [this](int) { set_page(Page::Controls); }});
    items_.push_back({"AWARDS", {}, [this](int) { set_page(Page::Achievements); }});
    // The level editor (issue #229): only where it can open.
    if (hooks_.level_editor_offered && hooks_.level_editor_offered() && hooks_.open_level_editor)
        items_.push_back({"LEVEL EDITOR", {}, [this](int) { hooks_.open_level_editor(); }});
    // Netplay (issue #46): to see how it goes, or to leave, in the middle of
    // a game.
    items_.push_back({"NETPLAY", {}, [this](int) { set_page(Page::Netplay); }});
    // VS RACE (issue #203): while one is on, to see it or to leave it.
    if (hooks_.vs_active && hooks_.vs_active())
        items_.push_back({"VS RACE", {}, [this](int) { set_page(Page::VsRace); }});
    items_.push_back({"BACK TO TITLE", {}, [this](int) {
        close();
        if (hooks_.back_to_title) hooks_.back_to_title();
    }});
    items_.push_back({"QUIT", {}, [this](int) { if (hooks_.quit) hooks_.quit(); }});
}

// The buttons of a Mega Drive pad, in the order they sit on it rather than
// the order a map happens to store them in.
// The buttons of a Mega Drive pad and what each one does in this game, so the
// binding pages say more than "A". Measured rather than assumed: B is the one
// the game itself answers with a HOLD! bubble, C is the one that jumps, A
// takes ten rings off the counter the moment it is pressed, and X/Y/Z/Mode
// leave the picture and the game's state untouched anywhere they were tried
// (see ARCHITECTURE.md 8.4).
struct PadButton { const char* name; const char* does; };
const PadButton kPadButtons[] = {
    {"up", "LOOK UP"},        {"down", "CROUCH"},
    {"left", "MOVE LEFT"},    {"right", "MOVE RIGHT"},
    {"a", "PULL PARTNER IN - 10 RINGS"},
    {"b", "HOLD PARTNER STILL"},
    {"c", "JUMP"},
    {"x", "NOT USED BY THIS GAME"},
    {"y", "NOT USED BY THIS GAME"},
    {"z", "NOT USED BY THIS GAME"},
    {"start", "PAUSE"},
    {"mode", "NOT USED BY THIS GAME"},
};

// The buttons the emulated 6-button pad leaves alone, so opening the menu
// never costs the game one. SDL's own names, with what they are called on the
// controllers people actually have. SELECT ("back") is the pad's MODE, which
// this game never reads, so it can be the menu's instead; and SELECT + START
// together leaves START pausing the game on its own (issue #166: a ROG Ally's
// Guide button opens the handheld's own overlay). See input/menu_chord.h.
struct MenuButtonChoice { const char* name; const char* label; };
const MenuButtonChoice kMenuButtons[] = {
    {"leftstick", "LEFT STICK CLICK"},
    {"rightstick", "RIGHT STICK CLICK"},
    {"guide", "GUIDE / HOME / PS"},
    {"touchpad", "TOUCHPAD CLICK"},
    {"misc1", "SHARE / CAPTURE"},
    {menu_chord::kSelect, "SELECT"},
    {menu_chord::kSelectStart, "SELECT + START"},
};
constexpr int kMenuButtonCount = int(sizeof kMenuButtons / sizeof kMenuButtons[0]);

// Fast-forward on a pad (issue #45): the same spare buttons, and the triggers,
// which the emulated pad does not use either (SDL calls them axes; the
// frontend reads them as pressed past half way).
const MenuButtonChoice kFastForwardButtons[] = {
    {"righttrigger", "RIGHT TRIGGER"},
    {"lefttrigger", "LEFT TRIGGER"},
    {"rightstick", "RIGHT STICK CLICK"},
    {"leftstick", "LEFT STICK CLICK"},
    {"guide", "GUIDE / HOME / PS"},
    {"touchpad", "TOUCHPAD CLICK"},
    {"misc1", "SHARE / CAPTURE"},
    {"none", "NONE"},
};
constexpr int kFastForwardButtonCount = int(sizeof kFastForwardButtons / sizeof kFastForwardButtons[0]);
// What awaiting_ holds while a host key (fast-forward, save states, rewind)
// is being captured; the key page's captures are Mega Drive button names,
// which these are not.
const char kFastForwardCapture[] = "fast forward";
const char kSaveStateCapture[] = "save state";
const char kLoadStateCapture[] = "load state";
const char kSlotCapture[] = "next slot";
const char kRewindCapture[] = "rewind";
const char kRunStartCapture[] = "start run";
const char kRunResetCapture[] = "reset run";

// The gamepad buttons the host's own functions may use: the menu button's
// choices, the triggers, and NONE.
const MenuButtonChoice* pad_choice(const std::string& name) {
    for (const MenuButtonChoice& b : kFastForwardButtons)
        if (name == b.name) return &b;
    return nullptr;
}

// Whether a gamepad input is bound to a Mega Drive button, for any
// player. The host's functions step over those.
bool bound_to_game(const Config* c, const std::string& name) {
    for (int p = 0; p < kVsMaxPlayers; ++p)
        for (const auto& [button, bound] : c->pads_of(p))
            if (bound == name) return true;
    return false;
}

// Whether the menu button may be this choice: not a button fast-forward,
// rewind or the save states use (one button, one job), nor one a Mega Drive
// button other than MODE is bound to, which would stop working. SELECT +
// START is never taken: START alone still pauses and SELECT is still MODE.
bool menu_choice_free(const Config* c, const std::string& name) {
    if (name == menu_chord::kSelectStart) return true;
    if (name == c->ff_button || name == c->rewind_button || name == c->state_save_button ||
        name == c->state_load_button)
        return false;
    for (int p = 0; p < kVsMaxPlayers; ++p)
        for (const auto& [button, bound] : c->pads_of(p))
            if (bound == name && button != "mode") return false;
    return true;
}

std::string upper(std::string v) {
    for (char& c : v) c = char(std::toupper((unsigned char)c));
    return v;
}

std::string device_label(const Menu::Hooks& hooks, const std::string& dev) {
    if (dev == "auto") return "AUTO";
    if (dev == "keyboard") return "KEYBOARD";
    if (dev == "none") return "NONE";
    if (dev.rfind("pad", 0) == 0) {
        // "PAD 2" says nothing about which controller that is, so show the
        // name the system reports and fall back to the number.
        const int i = std::atoi(dev.c_str() + 3);
        if (hooks.pad_name) {
            const std::string name = hooks.pad_name(i - 1);
            if (!name.empty()) return upper(name);
        }
        return "PAD " + dev.substr(3);
    }
    return upper(dev);
}

std::vector<std::string> Menu::device_choices() const {
    std::vector<std::string> out{"auto", "keyboard"};
    const int pads = hooks_.pad_count ? hooks_.pad_count() : 0;
    for (int i = 1; i <= pads; ++i) out.push_back("pad" + std::to_string(i));
    out.push_back("none");
    return out;
}

void Menu::add_device_row(int p) {
    Config* c = cfg_;
    items_.push_back({std::to_string(p + 1) + "P DEVICE",
                      [this, c, p] { return device_label(hooks_, c->device[p]); },
                      [this, c, p](int step) {
                          if (!step) return;
                          const std::vector<std::string> all = device_choices();
                          int i = 0;
                          for (size_t k = 0; k < all.size(); ++k)
                              if (all[k] == c->device[p]) i = int(k);
                          i = (i + step + int(all.size())) % int(all.size());
                          c->device[p] = all[size_t(i)];
                      }});
}

void Menu::add_binding_rows(int p) {
    items_.push_back({std::to_string(p + 1) + "P KEYBOARD", {},
                      [this, p](int) { keys_player_ = p; keys_pad_ = false; set_page(Page::Keys); }});
    items_.push_back({std::to_string(p + 1) + "P GAMEPAD", {},
                      [this, p](int) { keys_player_ = p; keys_pad_ = true; set_page(Page::Keys); }});
}

// VS RACE's players beyond the game's own two (issue #203). Several on AUTO
// share out the gamepads nobody chose (input/device_assign.h).
void Menu::build_more_controls() {
    items_.clear();
    if (!cfg_) return;
    for (int p = 2; p < kVsMaxPlayers; ++p) add_device_row(p);
    for (int p = 2; p < kVsMaxPlayers; ++p) add_binding_rows(p);
    items_.push_back({"BACK", {}, [this](int) { back_out(); }});
}

void Menu::build_controls() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    for (int p = 0; p < 2; ++p) add_device_row(p);
    for (int p = 0; p < 2; ++p) add_binding_rows(p);
    // Players 3 and on are in a VS RACE only (issue #203).
    items_.push_back({"PLAYERS 3 AND UP", {}, [this](int) { set_page(Page::MoreControls); }, "for VS RACE on one screen"});
    // Escape opens this menu on a keyboard; on a pad it is whichever of the
    // buttons the game does not use is chosen here.
    items_.push_back({"MENU BUTTON",
                      [c] {
                          for (const MenuButtonChoice& b : kMenuButtons)
                              if (c->menu_button == b.name) return std::string(b.label);
                          return upper(c->menu_button);
                      },
                      [c](int step) {
                          if (!step) return;
                          int i = 0;
                          for (int k = 0; k < kMenuButtonCount; ++k)
                              if (c->menu_button == kMenuButtons[k].name) i = k;
                          // SELECT + START is always free, so this ends.
                          do i = (i + step + kMenuButtonCount) % kMenuButtonCount;
                          while (!menu_choice_free(c, kMenuButtons[i].name));
                          c->menu_button = kMenuButtons[i].name;
                      }});
    // Fast-forward (issue #45): Tab and the right trigger to begin with.
    // How it behaves (held or toggled, how fast) is under OPTIONS > INPUT.
    items_.push_back({"FAST FORWARD KEY",
                      [this, c] {
                          if (awaiting_ == kFastForwardCapture) return std::string("PRESS A KEY");
                          return c->ff_key.empty() ? std::string("-") : upper(c->ff_key);
                      },
                      [this](int step) { if (step == 0) awaiting_ = kFastForwardCapture; },
                      {}, /*read_only=*/false, /*pressed=*/true});
    items_.push_back({"FAST FORWARD PAD",
                      [c] {
                          for (const MenuButtonChoice& b : kFastForwardButtons)
                              if (c->ff_button == b.name) return std::string(b.label);
                          return upper(c->ff_button);
                      },
                      [c](int step) {
                          if (!step) return;
                          int i = 0;
                          for (int k = 0; k < kFastForwardButtonCount; ++k)
                              if (c->ff_button == kFastForwardButtons[k].name) i = k;
                          do i = (i + step + kFastForwardButtonCount) % kFastForwardButtonCount;
                          while (c->menu_button == kFastForwardButtons[i].name ||
                                 (std::string(kFastForwardButtons[i].name) != "none" &&
                                  (bound_to_game(c, kFastForwardButtons[i].name) ||
                                   c->rewind_button == kFastForwardButtons[i].name ||
                                   c->state_save_button == kFastForwardButtons[i].name ||
                                   c->state_load_button == kFastForwardButtons[i].name)));
                          c->ff_button = kFastForwardButtons[i].name;
                      }});
    // Issue #40: the keys and buttons for save states and rewind, on a page of
    // their own (this one is as long as a phone's screen allows).
    items_.push_back({"STATES AND REWIND", {}, [this](int) { set_page(Page::StateKeys); }});
    items_.push_back({"BACK", {}, [this](int) { const Page back = return_to_; set_page(back); }});
}

std::string* Menu::capture_target(const std::string& what) const {
    if (!cfg_) return nullptr;
    if (what == kFastForwardCapture) return &cfg_->ff_key;
    if (what == kSaveStateCapture) return &cfg_->state_save_key;
    if (what == kLoadStateCapture) return &cfg_->state_load_key;
    if (what == kSlotCapture) return &cfg_->state_slot_key;
    if (what == kRewindCapture) return &cfg_->rewind_key;
    if (what == kRunStartCapture) return &cfg_->sr_start_key;
    if (what == kRunResetCapture) return &cfg_->sr_reset_key;
    return nullptr;
}

void Menu::bind_pad(const char* name) {
    auto& binds = cfg_->pads_of(keys_player_);
    const std::string button = awaiting_;
    binds[button] = name;
    awaiting_.clear();
    for (std::string Config::*f : {&Config::ff_button, &Config::rewind_button, &Config::state_save_button,
                                   &Config::state_load_button})
        if (cfg_->*f == name) cfg_->*f = "none";
    // A game button bound to the menu button would either never reach the
    // game (SELECT, issue #166) or open the menu as well, so the menu moves
    // to the next button that is free. MODE on SELECT is the exception: the
    // game never reads it.
    if (cfg_->menu_button == name && button != "mode") {
        int i = 0;
        for (int k = 0; k < kMenuButtonCount; ++k)
            if (cfg_->menu_button == kMenuButtons[k].name) i = k;
        do i = (i + 1) % kMenuButtonCount;
        while (!menu_choice_free(cfg_, kMenuButtons[i].name));
        cfg_->menu_button = kMenuButtons[i].name;
    }
}

// Save states (issue #40), from the pause menu: the slot quick save and quick
// load use, and rewind on or off. Saving or loading closes the menu: the
// player wants the game, and the message says how it went.
void Menu::build_states() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    auto locked = [this] { return hooks_.states_locked ? hooks_.states_locked() : std::string(); };
    auto slot_note = [this, c, locked] {
        const std::string why = locked();
        if (!why.empty()) return why;
        return hooks_.state_info ? hooks_.state_info(c->state_slot) : std::string();
    };
    items_.push_back({"SAVE STATE", {}, [this, c](int step) {
        if (step != 0) return;
        close();
        if (hooks_.save_state) hooks_.save_state(c->state_slot);
    }});
    items_.push_back({"LOAD STATE", {}, [this, c](int step) {
        if (step != 0) return;
        close();
        if (hooks_.load_state) hooks_.load_state(c->state_slot);
    }});
    items_.push_back({"SLOT",
                      [c] { return std::to_string(c->state_slot); },
                      [this, c, slot_note](int s) {
                          if (!s) return;
                          c->state_slot = (c->state_slot - 1 + s + kStateSlots) % kStateSlots + 1;
                          // The note says what the slot holds, so it follows.
                          items_[size_t(selected_)].note = slot_note();
                      },
                      slot_note()});
    items_.push_back({"REWIND",
                      [c] { return on_off(c->rewind); },
                      [c](int s) { if (s) c->rewind = !c->rewind; },
                      locked().empty() ? std::string("hold the rewind key or button") : locked()});
    items_.push_back({"BACK", {}, [this](int) { set_page(return_to_); }});
}

// Rewind on or off, and the keys and buttons for save states and rewind
// (CONTROLS > STATES AND REWIND). Keys are captured like the fast-forward
// key; buttons step through the ones the game leaves alone, never one another
// host function holds. Ten rows, as many as a phone's screen holds.
void Menu::build_state_keys() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    items_.push_back({"REWIND",
                      [c] { return on_off(c->rewind); },
                      [c](int s) { if (s) c->rewind = !c->rewind; },
                      "keep the last minute to step back through"});
    items_.push_back({"TOUCH REWIND",
                      [c] { return on_off(c->touch_rewind); },
                      [c](int s) { if (s) c->touch_rewind = !c->touch_rewind; },
                      "an on-screen button for it"});
    auto key_row = [this](const char* label, const char* capture, std::string Config::*field) {
        Config* cc = cfg_;
        items_.push_back({label,
                          [this, cc, capture, field] {
                              if (awaiting_ == capture) return std::string("PRESS A KEY");
                              const std::string& v = cc->*field;
                              return v.empty() ? std::string("-") : upper(v);
                          },
                          [this, capture](int step) { if (step == 0) awaiting_ = capture; },
                          {}, /*read_only=*/false, /*pressed=*/true});
    };
    key_row("SAVE STATE KEY", kSaveStateCapture, &Config::state_save_key);
    key_row("LOAD STATE KEY", kLoadStateCapture, &Config::state_load_key);
    key_row("NEXT SLOT KEY", kSlotCapture, &Config::state_slot_key);
    key_row("REWIND KEY", kRewindCapture, &Config::rewind_key);
    auto pad_row = [this](const char* label, std::string Config::*field) {
        Config* cc = cfg_;
        items_.push_back({label,
                          [cc, field] {
                              const MenuButtonChoice* b = pad_choice(cc->*field);
                              return b ? std::string(b->label) : upper(cc->*field);
                          },
                          [cc, field](int step) {
                              if (!step) return;
                              int i = 0;
                              for (int k = 0; k < kFastForwardButtonCount; ++k)
                                  if (cc->*field == kFastForwardButtons[k].name) i = k;
                              // Not a button the menu, fast-forward or the other two hold.
                              auto taken = [cc, field](const std::string& name) {
                                  if (name == "none") return false;
                                  if (name == cc->menu_button || name == cc->ff_button || bound_to_game(cc, name))
                                      return true;
                                  for (std::string Config::*other : {&Config::state_save_button, &Config::state_load_button,
                                                                     &Config::rewind_button})
                                      if (other != field && name == cc->*other) return true;
                                  return false;
                              };
                              for (int tries = 0; tries < kFastForwardButtonCount; ++tries) {
                                  i = (i + step + kFastForwardButtonCount) % kFastForwardButtonCount;
                                  if (!taken(kFastForwardButtons[i].name)) break;
                              }
                              cc->*field = kFastForwardButtons[i].name;
                          }});
    };
    pad_row("SAVE STATE PAD", &Config::state_save_button);
    pad_row("LOAD STATE PAD", &Config::state_load_button);
    pad_row("REWIND PAD", &Config::rewind_button);
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Controls); }});
}

void Menu::add_character_rows(int* player, int* combi, bool* no_partner) {
    using namespace stage_select;
    // The names are the ROM's, so a ROM patch that renames a character shows
    // here. The two character rows skip the gap in the game's table, which
    // loads broken art, for as long as it has only the game's placeholder
    // for a name.
    std::vector<std::string> names = characters_;
    if (names.size() != size_t(kCharacterCount)) names.assign(std::begin(kCharacters), std::end(kCharacters));
    auto name_of = [names](int who) {
        return who >= 0 && who < kCharacterCount ? names[size_t(who)] : std::string();
    };
    auto step_character = [names](int& who, int s) {
        for (int i = 0; i < kCharacterCount; ++i) {
            who = (who + s + kCharacterCount) % kCharacterCount;
            if (!is_placeholder_name(names[size_t(who)])) return;
        }
    };
    sc_.player = player;
    sc_.player_row = int(items_.size());
    items_.push_back({"PLAYER",
                      [player, name_of] { return name_of(*player); },
                      [player, step_character](int s) { if (s) step_character(*player, s); }});
    sc_.combi = combi;
    sc_.no_partner = no_partner;
    sc_.combi_row = int(items_.size());
    if (!no_partner) {
        items_.push_back({"COMBI",
                          [combi, name_of] { return name_of(*combi); },
                          [combi, step_character](int s) { if (s) step_character(*combi, s); }});
        return;
    }
    // LEVEL SELECT (issue #55): NONE after the last character, where it
    // applies. The character picked before NONE stays in *combi: the request
    // still names it, and stepping on from NONE starts from either end.
    items_.push_back({"COMBI",
                      [this, combi, name_of] { return showcase_no_partner() ? std::string("NONE") : name_of(*combi); },
                      [this, combi, no_partner, step_character](int s) {
                          if (!s) return;
                          const bool offered = showcase_none_offered();
                          if (offered && *no_partner) {
                              *no_partner = false;
                              *combi = s > 0 ? kCharacterCount - 1 : 0;
                              step_character(*combi, s > 0 ? 1 : -1);
                              return;
                          }
                          *no_partner = false;
                          const int before = *combi;
                          step_character(*combi, s);
                          // Past the last character (or back past the first):
                          // NONE, in between.
                          const bool wrapped = s > 0 ? *combi <= before : *combi >= before;
                          if (offered && wrapped) {
                              *combi = before;
                              *no_partner = true;
                          }
                      },
                      "1 player, the attractions: NONE plays alone (SOLO)"});
}

void Menu::add_players_row(bool* two_players) {
    sc_.two_players = two_players;
    sc_.players_row = int(items_.size());
    items_.push_back({"PLAYERS",
                      [two_players] { return std::string(*two_players ? "2 PLAYERS" : "1 PLAYER"); },
                      [two_players](int s) { if (s) *two_players = !*two_players; }});
}

stage_select::Request Menu::showcase_request() const {
    stage_select::Request r;
    if (!sc_.place) return r;
    r.place = uint16_t(*sc_.place);
    r.level = uint16_t(*sc_.level);
    r.attime = uint16_t(*sc_.time);
    r.player = uint16_t(*sc_.player);
    r.combi = uint16_t(*sc_.combi);
    r.two_players = *sc_.two_players;
    return r;
}

bool Menu::showcase_no_partner() const {
    return sc_.no_partner && *sc_.no_partner && !sc_.timed && showcase_none_offered();
}

bool Menu::showcase_none_offered() const {
    if (!sc_.place || !sc_.two_players) return false;
    // ZONE TOUR's choice is for the whole road, most of it attractions.
    return sc_.tour ? !*sc_.two_players : level_select::partner_none_offered(*sc_.place, *sc_.two_players);
}

std::vector<int> Menu::showcase_levels() const {
    std::vector<int> out;
    if (!sc_.place) return out;
    for (int l = 0; l < 8; ++l)
        if (sc_.timed ? stage_select::has_level(*sc_.place, l) : level_select::has_level(*sc_.place, l))
            out.push_back(l);
    return out;
}

std::string Menu::showcase_level_label(int level) const {
    if (!sc_.place) return "";
    if (sc_.timed) return std::to_string(level);
    // The hub and the bonus stage have one level each, which the list page
    // showed as "-"; a chip of its own says there is the one.
    const std::string label = level_select::level_label(*sc_.place, level);
    return label == "-" ? "1" : label;
}

// LEVEL SELECT (issue #51, frontend/level_select.h): TIME ATTACK's choices
// without its clock, over more places -- the hub, the special stages and the
// bonus stage as well. Kept apart from TIME ATTACK's in the settings file.
void Menu::build_level_select() {
    items_.clear();
    sc_ = Showcase{};
    Config* c = cfg_;
    if (!c) return;
    if (!level_select::offered(c->ls_place)) c->ls_place = level_select::kPlaces[0];
    if (!level_select::has_level(c->ls_place, c->ls_level)) c->ls_level = level_select::first_level(c->ls_place);
    sc_.timed = false;
    sc_.place = &c->ls_place;
    sc_.level = &c->ls_level;
    sc_.time = &c->ls_time;

    sc_.place_row = int(items_.size());
    items_.push_back({"PLACE",
                      [c] { return std::string(stage_select::kPlaces[c->ls_place].name); },
                      [c](int s) {
                          if (!s) return;
                          c->ls_place = level_select::step_place(c->ls_place, s);
                          if (!level_select::has_level(c->ls_place, c->ls_level))
                              c->ls_level = level_select::first_level(c->ls_place);
                      }});
    sc_.level_row = int(items_.size());
    items_.push_back({"LEVEL",
                      [c] { return level_select::level_label(c->ls_place, c->ls_level); },
                      [c](int s) { if (s) c->ls_level = level_select::step_level(c->ls_place, c->ls_level, s); }});
    sc_.time_row = int(items_.size());
    items_.push_back({"AT-TIME",
                      [c] { return std::string(stage_select::kTimes[(c->ls_time >> 1) & 3]); },
                      [c](int s) { if (s) c->ls_time = ((c->ls_time / 2 + s + 4) % 4) * 2; }});
    add_character_rows(&c->ls_player, &c->ls_combi, &c->ls_no_partner);
    add_players_row(&c->ls_two_players);
    sc_.start_row = int(items_.size());
    items_.push_back({"START", {}, [this](int) {
        const stage_select::Request r = showcase_request();
        if (!level_select::valid(r)) return;
        const bool solo = showcase_no_partner();
        close();
        if (hooks_.start_level) hooks_.start_level(r, solo);
    }, "practice: no clock, records or saving"});
    sc_.back_row = int(items_.size());
    items_.push_back({"BACK", {}, [this](int) { const Page back = return_to_; set_page(back); }});
}

// ZONE TOUR (issue #160): its three slots, each with how far it has come, and
// a row to delete each one in use.
void Menu::build_tour() {
    items_.clear();
    zone_tour::File* f = tour_file();
    const bool netplay = hooks_.netplay_active && hooks_.netplay_active();
    for (int i = 0; f && i < zone_tour::kSlotCount; ++i) {
        const zone_tour::Slot& s = f->slots[i];
        std::string note = "a new tour";
        if (s.used) {
            auto name = [this](int who) {
                const size_t w = size_t(who);
                return w < characters_.size() ? characters_[w] : std::string(stage_select::kCharacters[w]);
            };
            note = name(s.player) + " - " + (s.solo() ? std::string("ALONE") : name(s.combi)) + " - " +
                   std::to_string(s.rings()) + (s.rings() == 1 ? " CHAOS RING" : " CHAOS RINGS");
        }
        // The tour starts stages, which would split two linked games.
        if (netplay) note = "not during netplay";
        Item it{"SLOT " + std::to_string(i + 1),
                [f, i] { return f->slots[i].used ? zone_tour::stop_label(f->slots[i].stop) : std::string("NEW"); },
                [this, f, i, netplay](int step) {
                    if (step != 0 || netplay) return;
                    tour_slot_ = i;
                    if (f->slots[i].used && f->slots[i].finished()) show_tour_route(i, zone_tour::Event::None);
                    else set_page(Page::TourSlot);
                },
                note};
        it.pressed = true;
        items_.push_back(std::move(it));
    }
    for (int i = 0; f && i < zone_tour::kSlotCount; ++i) {
        if (!f->slots[i].used) continue;
        Item del{"DELETE SLOT " + std::to_string(i + 1),
                 [this, i] { return std::string(confirm_slot_ == i ? "SURE? PRESS AGAIN" : "..."); },
                 [this, i](int step) {
                     // As RESET AWARDS: confirmed in place.
                     if (step != 0) return;
                     if (confirm_slot_ != i) { confirm_slot_ = i; return; }
                     delete_tour_slot(i);  // rebuilds the page, and this row with it
                 },
                 "to start it over"};
        del.pressed = true;
        items_.push_back(std::move(del));
    }
    items_.push_back({"BACK", {}, [this](int) { const Page back = return_to_; set_page(back); }});
}

void Menu::delete_tour_slot(int slot) {
    zone_tour::File* f = tour_file();
    if (!f) return;
    f->slots[slot] = zone_tour::Slot{};
    if (hooks_.tour_changed) hooks_.tour_changed();
    confirm_slot_ = -1;
    build_tour();
    selected_ = tour_slot_ = slot;  // now a new tour, to start over
}

void Menu::show_tour_stop(const zone_tour::Slot& s) {
    const zone_tour::Stop& at = zone_tour::kStops[std::clamp(s.stop, 0, zone_tour::kStopCount - 1)];
    tour_place_ = at.place;
    // The island's first picture is its opening, in the dark, and the final
    // battle's is too: the beach and the gates stand in for them.
    tour_level_ = at.acts > 1 ? at.level : 1;
    tour_time_ = at.acts > 1 ? s.time : 0;
}

void Menu::build_tour_slot() {
    items_.clear();
    sc_ = Showcase{};
    zone_tour::File* f = tour_file();
    tour_draft_ = f ? f->slots[tour_slot_] : zone_tour::Slot{};
    if (!tour_draft_.used || tour_draft_.finished()) tour_draft_ = zone_tour::Slot{};
    const bool fresh = !tour_draft_.used;
    show_tour_stop(tour_draft_);
    sc_.tour = true;
    sc_.place = &tour_place_;
    sc_.level = &tour_level_;
    sc_.time = &tour_time_;
    add_character_rows(&tour_draft_.player, &tour_draft_.combi, &tour_draft_.no_partner);
    add_players_row(&tour_draft_.two_players);
    sc_.start_row = int(items_.size());
    items_.push_back({"START", {}, [this](int) {
        zone_tour::File* file = tour_file();
        if (!file || (hooks_.netplay_active && hooks_.netplay_active())) return;
        tour_draft_.used = true;
        file->slots[tour_slot_] = tour_draft_;
        if (hooks_.tour_changed) hooks_.tour_changed();
        const int slot = tour_slot_;
        close();
        if (hooks_.start_tour) hooks_.start_tour(slot);
    }, "kept in the slot after every level"});
    sc_.back_row = int(items_.size());
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Tour); }});
    // Going on with a tour is one press; a new one picks its characters.
    if (!fresh) selected_ = sc_.start_row;
}

void Menu::show_tour_route(int slot, zone_tour::Event how, bool lights_out) {
    tour_slot_ = std::clamp(slot, 0, zone_tour::kSlotCount - 1);
    tour_how_ = how;
    tour_lights_out_ = lights_out;
    if (zone_tour::File* f = tour_file()) show_tour_stop(f->slots[tour_slot_]);
    set_page(Page::TourRoute);
    tour_shown_ms_ = SDL_GetTicks();
}

void Menu::tour_go_on() {
    // The buttons still being pressed as the level ended are not an answer.
    constexpr uint64_t kSettleMs = 500;
    if (transitions_ && SDL_GetTicks() - tour_shown_ms_ < kSettleMs) return;
    zone_tour::File* f = tour_file();
    if (!f || !f->slots[tour_slot_].used || f->slots[tour_slot_].finished()) {
        set_page(Page::Tour);
        return;
    }
    const int slot = tour_slot_;
    close();
    if (hooks_.start_tour) hooks_.start_tour(slot);
}

bool Menu::shown_stage(stage_select::Request* r) const {
    if (page_ == Page::TourRoute) {
        r->place = uint16_t(tour_place_);
        r->level = uint16_t(tour_level_);
        r->attime = uint16_t(tour_time_);
        return true;
    }
    if (!is_showcase() || !sc_.place) return false;
    *r = showcase_request();
    return true;
}

// TIME ATTACK: the fields the game's own stage select offers, so the choices
// are the game's rather than an invention of ours. Everything is kept in the
// settings file, so the same run can be set up again in one go.
void Menu::build_time_attack() {
    using namespace stage_select;
    items_.clear();
    sc_ = Showcase{};
    Config* c = cfg_;
    if (!c) return;
    sc_.timed = true;
    sc_.place = &c->ta_place;
    sc_.level = &c->ta_level;
    sc_.time = &c->ta_time;
    sc_.ghost = &c->ta_ghost;

    // A place only has certain levels, so changing the place pulls the level
    // to one it actually has.
    auto fix_level = [c] {
        if (!has_level(c->ta_place, c->ta_level)) c->ta_level = first_level(c->ta_place);
    };
    fix_level();

    sc_.place_row = int(items_.size());
    items_.push_back({"PLACE",
                      [c] { return std::string(kPlaces[c->ta_place].name); },
                      [c, fix_level](int s) {
                          if (!s) return;
                          c->ta_place = (c->ta_place + s + kPlayablePlaces) % kPlayablePlaces;
                          fix_level();
                      }});
    sc_.level_row = int(items_.size());
    items_.push_back({"LEVEL",
                      [c] { return std::to_string(c->ta_level); },
                      [c](int s) {
                          if (!s) return;
                          // Step to the next level this place has, wrapping.
                          for (int i = 0; i < 8; ++i) {
                              c->ta_level = (c->ta_level + s + 8) % 8;
                              if (has_level(c->ta_place, c->ta_level)) return;
                          }
                      }});
    sc_.time_row = int(items_.size());
    items_.push_back({"AT-TIME",
                      [c] { return std::string(kTimes[(c->ta_time >> 1) & 3]); },
                      [c](int s) { if (s) c->ta_time = ((c->ta_time / 2 + s + 4) % 4) * 2; }});
    add_character_rows(&c->ta_player, &c->ta_combi);
    // Not a setting: the record for whatever is selected above, so choosing a
    // stage shows what there is to beat. Left and right do nothing, and up
    // and down step over it.
    Item best{"BEST TIME",
              [c] {
                  const int b = best_time(*c, c->ta_place, c->ta_level);
                  return b ? format_time(b) : std::string("--");
              },
              [](int) {}};
    best.read_only = true;
    sc_.best_row = int(items_.size());
    items_.push_back(std::move(best));
    // Issue #41: a translucent copy of a run kept before races this one.
    // It is a second game running alongside, which a phone may not have the
    // time for, so there it starts off and says so.
    sc_.ghost_row = int(items_.size());
    items_.push_back({"GHOST",
                      [c] { return std::string(ghost::mode_name(ghost::Mode(c->ta_ghost))); },
                      [c](int s) { if (s) c->ta_ghost = (c->ta_ghost + s + 3) % 3; },
                      ghost::default_mode() == ghost::Mode::Off
                          ? "a second game: may slow a phone"
                          : "race a past run of the stage"});
    add_players_row(&c->ta_two_players);
    sc_.start_row = int(items_.size());
    items_.push_back({"START", {}, [this](int) {
        const Request r = showcase_request();
        if (!valid(r)) return;
        close();
        if (hooks_.start_stage) hooks_.start_stage(r);
    }});
    sc_.back_row = int(items_.size());
    items_.push_back({"BACK", {}, [this](int) { const Page back = return_to_; set_page(back); }});
}

void Menu::build_keys() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    const int p = keys_player_;
    const bool pad = keys_pad_;
    for (const PadButton& pb : kPadButtons) {
        const std::string button = pb.name;
        items_.push_back({upper(button),
                          [this, c, p, pad, button] {
                              if (awaiting_ == button)
                                  return std::string(pad ? "PRESS A BUTTON" : "PRESS A KEY");
                              const auto& binds = pad ? c->pads_of(p) : c->keys_of(p);
                              auto it = binds.find(button);
                              if (it == binds.end()) return std::string("-");
                              const MenuButtonChoice* b = pad ? pad_choice(it->second) : nullptr;
                              return b ? std::string(b->label) : upper(it->second);
                          },
                          [this, button](int step) {
                              // Enter starts the capture; left/right do nothing
                              // here, there is no list to step through.
                              if (step == 0) awaiting_ = button;
                          },
                          pb.does, /*read_only=*/false, /*pressed=*/true});
    }
    items_.push_back({"BACK", {}, [this](int) { set_page(keys_player_ > 1 ? Page::MoreControls : Page::Controls); }});
}

void Menu::build_options() {
    items_.clear();
    items_.push_back({"VIDEO", {}, [this](int) { set_page(Page::Video); }});
    items_.push_back({"SOUND", {}, [this](int) { set_page(Page::Sound); }});
    items_.push_back({"INPUT", {}, [this](int) { set_page(Page::Input); }});
    items_.push_back({"EXTRAS", {}, [this](int) { set_page(Page::Extras); }});
    // Issue #43: how the game plays. A category of its own, as EXTRAS is as
    // long as a phone's screen allows.
    items_.push_back({"GAMEPLAY", {}, [this](int) { set_page(Page::Tether); }});
    // Issue #157: the progress as a file, to keep or to take elsewhere.
    if (hooks_.export_saves || hooks_.import_saves)
        items_.push_back({"SAVE DATA", {}, [this](int) { set_page(Page::SaveData); }});
    items_.push_back({"BACK", {}, [this](int) { const Page back = return_to_; set_page(back); }});
}

// Issue #157 (frontend/save_transfer.h): EXPORT writes the DATA saves,
// awards, save states, ghosts and splits to one file; IMPORT reads one back,
// keeping what it replaces under Backups/, and starts the game again so that
// it reads the imported DATA save, as it would after turning the console on.
void Menu::build_save_data() {
    items_.clear();
    if (hooks_.export_saves)
        items_.push_back({"EXPORT SAVES", {}, [this](int step) { if (step == 0) hooks_.export_saves(); },
                          "all your progress as one file to keep or share"});
    if (hooks_.import_saves) {
        Item import{"IMPORT SAVES",
                    [this] { return confirm_reset_ ? std::string("SURE? PRESS AGAIN") : std::string("..."); },
                    [this](int step) {
                        // As RESET AWARDS: confirmed in place, and left and
                        // right must not trip it.
                        if (step != 0) return;
                        if (!confirm_reset_) { confirm_reset_ = true; return; }
                        confirm_reset_ = false;
                        hooks_.import_saves();
                    },
                    "replaces the saves here and restarts the game"};
        import.pressed = true;
        items_.push_back(std::move(import));
    }
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Options); }});
}

void Menu::build_video() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    auto video = [this] { if (hooks_.apply_video) hooks_.apply_video(); };

    items_.push_back({"WIDESCREEN",
                      [c] { return on_off(c->widescreen); },
                      [c](int s) { if (s) c->widescreen = !c->widescreen; }});
    // No WIDE LOBBY any more: WORLD ENTRANCE is widescreen as it is (issue
    // #61), and so is the INTRODUCTION Eggman scene (issue #5).
    items_.push_back({"WIDE HUD",
                      [c] { return on_off(c->wide_hud); },
                      [c](int s) { if (s) c->wide_hud = !c->wide_hud; },
                      "score, time and rings at the screen edge"});
    // Issue #136: the characters glide to their start instead of jumping.
    items_.push_back({"SMOOTH START",
                      [c] { return on_off(c->smooth_start); },
                      [c](int s) { if (s) c->smooth_start = !c->smooth_start; },
                      "characters glide into place as a level starts"});
    items_.push_back({"ASPECT RATIO",
                      [c] { return std::string(kAspectNames[int(c->viewport.aspect)]); },
                      [c](int s) { if (s) cycle(c->viewport.aspect, 5, s); }});
    items_.push_back({"SCALING",
                      [c] { return std::string(kScaleNames[int(c->viewport.scale)]); },
                      [c](int s) { if (s) cycle(c->viewport.scale, 3, s); }});
    items_.push_back({"SMOOTHING",
                      [c] { return on_off(c->linear_filter); },
                      [c, video](int s) { if (s) { c->linear_filter = !c->linear_filter; video(); } }});
    items_.push_back({"SCREEN",
                      [c] { return std::string(kWindowNames[int(c->window_mode)]); },
                      [c, video](int s) { if (s) { cycle(c->window_mode, 3, s); video(); } }});
    items_.push_back({"V-SYNC",
                      [c] { return on_off(c->vsync); },
                      [c, video](int s) { if (s) { c->vsync = !c->vsync; video(); } }});
    // Issue #54: frame rates and emulation time in a corner, to see how fast
    // the game runs (on a phone especially).
    items_.push_back({"SHOW FPS",
                      [c] { return on_off(c->show_fps); },
                      [c](int s) { if (s) c->show_fps = !c->show_fps; },
                      "frame rate and emulation time in a corner"});
    // Issue #49: this menu's rows, letters and touch targets. AUTO is LARGE
    // on a phone or tablet and says so. It changes as soon as it is stepped,
    // so the row being stepped grows under the finger.
    items_.push_back({"MENU SIZE",
                      [c] {
                          static const char* names[] = {"NORMAL", "LARGE", "EXTRA LARGE"};
                          const std::string zoom = names[std::clamp(c->menu_zoom(), 0, ui::kMenuSizes - 1)];
                          return c->menu_size < 0 ? "AUTO (" + zoom + ")" : zoom;
                      },
                      [c](int s) {
                          if (!s) return;
                          // -1 AUTO, then 0 .. kMenuSizes-1.
                          int at = c->menu_size + 1;
                          cycle(at, ui::kMenuSizes + 1, s);
                          c->menu_size = at - 1;
                      }});
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Options); }});
}

void Menu::build_sound() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    items_.push_back({"SOUND",
                      [c] { return on_off(c->audio); },
                      [c](int s) { if (s) c->audio = !c->audio; }});
    items_.push_back({"VOLUME",
                      [c] { return std::to_string(c->volume); },
                      [c](int s) { c->volume = std::clamp(c->volume + s * 5, 0, 100); }});
    items_.push_back({"MUSIC",
                      [c] { return std::to_string(c->music_volume); },
                      [c](int s) { c->music_volume = std::clamp(c->music_volume + s * 5, 0, 100); }});
    items_.push_back({"EFFECTS",
                      [c] { return std::to_string(c->effects_volume); },
                      [c](int s) { c->effects_volume = std::clamp(c->effects_volume + s * 5, 0, 100); }});
    // Issue #48: the game's music, from the pause menu this way (the game is
    // held while it plays) as well as from the front end.
    items_.push_back({"MUSIC PLAYER", {}, [this](int) { set_page(Page::Music); }, "the game's songs"});
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Options); }});
}

void Menu::build_input() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    items_.push_back({"TOUCH PAD",
                      [c] { return std::string(kTouchNames[int(c->touch)]); },
                      [c](int s) { if (s) cycle(c->touch, 3, s); }});
    items_.push_back({"TOUCH LAYOUT",
                      [c] { return std::string(c->touch_sonic_cd ? "SONIC CD" : "CLASSIC"); },
                      [c](int s) { if (s) c->touch_sonic_cd = !c->touch_sonic_cd; },
                      "SONIC CD: one big jump button, as in its mobile version"});
    items_.push_back({"TOUCH OPACITY",
                      [c] { return std::to_string(c->touch_opacity) + "%"; },
                      [c](int s) { c->touch_opacity = std::clamp(c->touch_opacity + s * 5, 0, 100); },
                      "the on-screen controls at rest"});
    items_.push_back({"PRESSED OPACITY",
                      [c] { return std::to_string(c->touch_pressed_opacity) + "%"; },
                      [c](int s) { c->touch_pressed_opacity = std::clamp(c->touch_pressed_opacity + s * 5, 0, 100); },
                      "and while held"});
    items_.push_back({"TOUCH STICK",
                      [c] { return std::string(c->touch_stick ? "JOYSTICK" : "D-PAD"); },
                      [c](int s) { if (s) c->touch_stick = !c->touch_stick; },
                      "the on-screen directions"});
    // Issue #45. The keys for it are on the CONTROLS page.
    items_.push_back({"TOUCH FAST FORWARD",
                      [c] { return on_off(c->touch_ff); },
                      [c](int s) { if (s) c->touch_ff = !c->touch_ff; },
                      "an on-screen button for it"});
    items_.push_back({"FAST FORWARD",
                      [c] { return std::string(c->ff_mode == FastForwardMode::Toggle ? "TOGGLE" : "HOLD"); },
                      [c](int s) { if (s) cycle(c->ff_mode, 2, s); },
                      "not in TIME ATTACK"});
    items_.push_back({"FAST FORWARD SPEED",
                      [c] {
                          return std::string(c->ff_speed == FastForwardSpeed::X2   ? "2X"
                                             : c->ff_speed == FastForwardSpeed::X4 ? "4X"
                                                                                   : "MAX");
                      },
                      [c](int s) { if (s) cycle(c->ff_speed, 3, s); }});
    items_.push_back({"6-BUTTON PAD",
                      [c] { return on_off(c->six_button); },
                      [c](int s) { if (s) c->six_button = !c->six_button; }});
    // Issue #194: not in the original game, so OFF to begin with.
    items_.push_back({"RUMBLE",
                      [c] { return std::string(rumble::kLevelNames[std::clamp(c->rumble, 0, rumble::kLevelCount - 1)]); },
                      [this, c](int s) {
                          if (!s) return;
                          cycle(c->rumble, rumble::kLevelCount, s);
                          if (c->rumble != 0 && hooks_.rumble_preview) hooks_.rumble_preview(c->rumble);
                      },
                      "hits, rings lost, enemies and the ring tether"});
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Options); }});
}

void Menu::build_extras() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    items_.push_back({"CHEATS", [c] { return on_off(c->any_cheat_on()); },
                      [this](int step) { if (step == 0) set_page(Page::Cheats); }});
    items_.back().pressed = true;
    // Issue #44: a page of its own, as CHEATS is, so this one stays short.
    items_.push_back({"LOBBY SHORTCUTS", [c] { return on_off(c->lobby_shortcuts); },
                      [this](int step) { if (step == 0) set_page(Page::Lobby); },
                      "pick your partner and the time of day"});
    items_.back().pressed = true;
    // Issue #47: the timer, splits and input display, on a page of their own.
    items_.push_back({"SPEEDRUN", [c] { return on_off(c->sr_timer || c->sr_splits || c->sr_input); },
                      [this](int step) { if (step == 0) set_page(Page::Speedrun); },
                      "timer, splits and input display"});
    items_.back().pressed = true;
    // Issue #42: the mod packs, on a page of their own (with the Android
    // MODS FOLDER row, which used to be here).
    items_.push_back({"MODS",
                      [this] {
                          const std::vector<mod_packs::Pack>* packs = hooks_.mod_packs ? hooks_.mod_packs() : nullptr;
                          int on = 0;
                          if (packs)
                              for (const auto& p : *packs) on += p.enabled ? 1 : 0;
                          return on ? std::to_string(on) + " ON" : std::string("NONE");
                      },
                      [this](int step) { if (step == 0) set_page(Page::Mods); }});
    items_.back().pressed = true;
    // Issue #8: this menu's own look. Both are made from the ROM, so they are
    // the game's rather than ours; PIXEL and PLAIN are the earlier look. Here
    // rather than under VIDEO, which is as long as a phone's screen allows.
    items_.push_back({"MENU FONT",
                      [c] { return std::string(c->menu_game_font ? "GAME" : "PIXEL"); },
                      [c](int s) { if (s) c->menu_game_font = !c->menu_game_font; },
                      "the game's own letters"});
    // Issue #37: CYCLE shows the zones in turn, a zone's name only that one.
    items_.push_back({"MENU BACKGROUND",
                      [c] {
                          if (!c->menu_backdrop_on()) return std::string("PLAIN");
                          const int zone = c->menu_backdrop_zone();
                          return zone < 0 ? std::string("CYCLE") : std::string(backdrop_specs()[size_t(zone)].name);
                      },
                      [c](int s) {
                          if (!s) return;
                          std::vector<std::string> values{"Cycle"};
                          for (int i : backdrop_menu_order()) values.push_back(backdrop_specs()[size_t(i)].zone);
                          values.push_back("Plain");
                          int at = 0;
                          const std::string now = parse_menu_background(c->menu_background);
                          for (size_t i = 0; i < values.size(); ++i)
                              if (values[i] == now) at = int(i);
                          cycle(at, int(values.size()), s);
                          c->menu_background = values[size_t(at)];
                      },
                      "the game's zones behind it"});
    items_.push_back({"DUMP GRAPHICS",
                      [c] { return on_off(c->dump_graphics); },
                      [c](int s) { if (s) c->dump_graphics = !c->dump_graphics; },
                      "save the graphics drawn to Mods/Textures/Dump"});
    if (hooks_.export_sprites)
        items_.push_back({"EXPORT SPRITES", {}, [this](int step) { if (step == 0) hooks_.export_sprites(); },
                          "every frame of the characters, to Mods/Textures/Sheets"});
    items_.push_back({"AWARDS",
                      [c] { return on_off(c->achievements); },
                      [c](int s) { if (s) c->achievements = !c->achievements; }});
    // Issue #167: a page of its own, with the login.
    if (hooks_.ra_available && hooks_.ra_available()) {
        items_.push_back({"RETROACHIEVEMENTS", [c] { return on_off(c->ra_enabled); },
                          [this](int step) { if (step == 0) set_page(Page::RetroAchievements); },
                          "casual mode, with your RetroAchievements account"});
        items_.back().pressed = true;
    }
    // Issue #90. Takes effect at the next start, which is when it asks.
    items_.push_back({"CHECK FOR UPDATES",
                      [c] { return on_off(c->check_updates); },
                      [c](int s) { if (s) c->check_updates = !c->check_updates; },
                      "ask GitHub for a newer version at start"});
    Item reset{"RESET AWARDS",
               [this] { return confirm_reset_ ? std::string("SURE? PRESS AGAIN")
                                              : std::string("..."); },
               [this](int step) {
                   // A value row, so that the confirmation can be shown
                   // in place; left and right must not trip it.
                   if (step != 0) return;
                   if (!confirm_reset_) { confirm_reset_ = true; return; }
                   confirm_reset_ = false;
                   if (hooks_.reset_awards) hooks_.reset_awards();
               }};
    reset.pressed = true;
    items_.push_back(std::move(reset));
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Options); }});
}

// Issue #20: the built-in cheats, and the player's own codes (CODES). Any
// of them on stops awards and time attack records.
void Menu::build_cheats() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    for (const auto& cheat : cheats::builtin()) {
        const std::string key = cheat.key;
        items_.push_back({cheat.name,
                          [c, key] { return on_off(c->cheats.count(key) != 0); },
                          [c, key](int s) {
                              if (!s) return;
                              if (c->cheats.count(key)) c->cheats.erase(key); else c->cheats.insert(key);
                          },
                          cheat.note});
    }
    // Issue #181: the player's own codes, typed in on a page of their own
    // (before, only in the config file, which a phone keeps out of reach).
    Item own{"CODES", [c] {
                 if (c->cheat_codes.empty()) return std::string("NONE");
                 int on = 0;
                 std::vector<cheats::Write> w;
                 for (const auto& code : c->cheat_codes) on += code.on && cheats::parse_codes(code.code, w);
                 return on ? std::to_string(on) + " ON" : std::string("OFF");
             },
             [this](int step) { if (step == 0) set_page(Page::Codes); }, "Action Replay codes of your own"};
    own.pressed = true;
    items_.push_back(std::move(own));
    Item note{"NO AWARDS OR RECORDS WHILE ON", {}, {}};
    note.read_only = true;
    items_.push_back(std::move(note));
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Extras); }});
}

// Issue #181: CHEATS > CODES. ADD A CODE is typed into (the system's text
// input, the on-screen keyboard on a phone; a pad's d-pad picks one
// character at a time, the hex digits first); a code that is not one stays
// in the row, to be put right, with the reason beside it. Each code is
// switched on and off as the built-in cheats are, and deleted from the
// DELETE rows after them, confirmed in place as ZONE TOUR's slots are.
void Menu::build_codes() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    Item add{"ADD A CODE",
             [this] {
                 if (editing_ == &code_draft_) return upper(code_draft_) + "_";
                 return code_draft_.empty() ? std::string("TYPE ONE") : upper(code_draft_);
             },
             [this](int step) {
                 if (step != 0) return;
                 begin_edit(&code_draft_, "0123456789abcdef:+ghijklmnopqrstuvwxyz- ", 47, [this] { add_typed_code(); });
             },
             code_error_.empty() ? std::string("Action Replay, as FFE009:63") : "not added: " + code_error_};
    add.pressed = true;
    items_.push_back(std::move(add));
    for (size_t i = 0; i < c->cheat_codes.size(); ++i) {
        const std::string why = cheats::why_not_a_code(c->cheat_codes[i].code);
        items_.push_back({c->cheat_codes[i].code,
                          [c, i, why] {
                              if (i >= c->cheat_codes.size()) return std::string();
                              return why.empty() ? on_off(c->cheat_codes[i].on) : std::string("INVALID");
                          },
                          [this, c, i](int step) {
                              if (step == 0 || i >= c->cheat_codes.size()) return;
                              c->cheat_codes[i].on = !c->cheat_codes[i].on;
                              confirm_code_ = -1;
                          },
                          why});
    }
    for (size_t i = 0; i < c->cheat_codes.size(); ++i) {
        Item del{"DELETE " + c->cheat_codes[i].code,
                 [this, i] { return std::string(confirm_code_ == int(i) ? "SURE? PRESS AGAIN" : "..."); },
                 [this, i](int step) {
                     if (step != 0) return;
                     if (confirm_code_ != int(i)) { confirm_code_ = int(i); return; }
                     delete_code(i);  // rebuilds the page, and this row with it
                 }};
        del.pressed = true;
        items_.push_back(std::move(del));
    }
    Item note{"NO AWARDS OR RECORDS WHILE ON", {}, {}};
    note.read_only = true;
    items_.push_back(std::move(note));
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Cheats); }});
}

void Menu::delete_code(size_t i) {
    Config* c = cfg_;
    confirm_code_ = -1;
    if (!c || i >= c->cheat_codes.size()) return;
    c->cheat_codes.erase(c->cheat_codes.begin() + std::ptrdiff_t(i));
    // On the next code's DELETE row, which has moved up one with its code
    // gone; after the last, the one before it, or ADD A CODE.
    const int keep = selected_ - 1;
    build_codes();
    selected_ = std::clamp(keep, 0, int(items_.size()) - 1);
    while (selected_ > 0 && items_[size_t(selected_)].read_only) --selected_;
}

void Menu::add_typed_code() {
    Config* c = cfg_;
    if (!c) return;
    bool blank = true;
    for (char ch : code_draft_) blank = blank && ch == ' ';
    if (blank) {
        code_draft_.clear();
        code_error_.clear();
    } else if (std::string why = cheats::why_not_a_code(code_draft_); !why.empty()) {
        code_error_ = why;
    } else {
        const std::string code = cheats::normalize_code(code_draft_);
        bool known = false;
        for (const auto& k : c->cheat_codes) known = known || k.code == code;
        if (known) {
            code_error_ = "already in the list";
        } else {
            c->cheat_codes.push_back({code, true});
            code_draft_.clear();
            code_error_.clear();
        }
    }
    confirm_code_ = -1;
    if (page_ != Page::Codes) return;
    build_codes();
    selected_ = 0;  // on ADD A CODE again, for the next one
}

// Issue #44 (runtime/lobby.h): in story mode, the partner and the time of
// day, put in place each time the game starts WORLD ENTRANCE or one of the
// five attractions. CATCHER and GAME leave the choice to the game. Reachable
// from the pause menu too, so it can be changed while walking the lobby.
void Menu::build_lobby() {
    using namespace stage_select;
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    std::vector<std::string> names = characters_;
    if (names.size() != size_t(kCharacterCount)) names.assign(std::begin(kCharacters), std::end(kCharacters));
    items_.push_back({"SHORTCUTS", [c] { return on_off(c->lobby_shortcuts); },
                      [c](int s) { if (s) c->lobby_shortcuts = !c->lobby_shortcuts; },
                      "story mode, not TIME ATTACK"});
    // CATCHER (-1), the characters, then NONE (lobby::kPartnerNone, issue
    // #55: the attractions played SOLO). The gap in the game's table (slot 1)
    // is skipped while it has only the placeholder for a name, as TIME
    // ATTACK does.
    items_.push_back({"PARTNER",
                      [c, names] {
                          if (c->lobby_partner == lobby::kPartnerNone) return std::string("NONE");
                          return c->lobby_partner < 0 || c->lobby_partner >= kCharacterCount
                                     ? std::string("CATCHER")
                                     : names[size_t(c->lobby_partner)];
                      },
                      [c, names](int s) {
                          if (!s) return;
                          // As positions: 0 CATCHER, 1 .. kCharacterCount the
                          // characters, kCharacterCount + 1 NONE.
                          const int count = kCharacterCount + 2;
                          int at = c->lobby_partner == lobby::kPartnerNone ? count - 1
                                   : c->lobby_partner < 0 || c->lobby_partner >= kCharacterCount
                                       ? 0
                                       : c->lobby_partner + 1;
                          for (int i = 0; i < count; ++i) {
                              at = (at + (s > 0 ? 1 : -1) + count) % count;
                              if (at == 0 || at == count - 1 || !is_placeholder_name(names[size_t(at - 1)])) break;
                          }
                          c->lobby_partner = at == 0 ? -1 : at == count - 1 ? lobby::kPartnerNone : at - 1;
                      },
                      "NONE: alone in the attractions (SOLO)"});
    items_.push_back({"TIME OF DAY",
                      [c] {
                          return c->lobby_time < 0 || c->lobby_time >= kTimeCount ? std::string("GAME")
                                                                                 : std::string(kTimes[c->lobby_time]);
                      },
                      [c](int s) {
                          if (!s) return;
                          int t = c->lobby_time + 1 + s;  // -1..3 as 0..4
                          t = (t + kTimeCount + 1) % (kTimeCount + 1);
                          c->lobby_time = t - 1;
                      },
                      "GAME: it moves on every second level"});
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Extras); }});
}

// OPTIONS > GAMEPLAY. Issue #43 (runtime/tether.h, docs/RING_TETHER.md): the
// Combi Ring's strength and what the partner does, in the five attractions'
// levels; issue #223 (runtime/physics.h, docs/PHYSICS.md): the characters'
// physics, the game's or Sonic 3 & Knuckles'. Off in TIME ATTACK. Reachable
// from the pause menu too, so it can be tried out in a level; a change
// applies from the next frame.
void Menu::build_tether() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    auto name = [](const char* const* names, int count, int v) {
        return std::string(names[std::clamp(v, 0, count - 1)]);
    };
    items_.push_back({"TETHER",
                      [c, name] { return name(tether::kStrengthNames, tether::kStrengthCount, c->tether_strength); },
                      [c](int s) { if (s) c->tether_strength = (c->tether_strength + s + tether::kStrengthCount) % tether::kStrengthCount; },
                      "how hard the Combi Ring pulls"});
    items_.push_back({"PARTNER",
                      [c, name] { return name(tether::kPartnerNames, tether::kPartnerCount, c->tether_partner); },
                      [c](int s) { if (s) c->tether_partner = (c->tether_partner + s + tether::kPartnerCount) % tether::kPartnerCount; },
                      "1 player. SOLO: hold CALL to bring back"});
    // Issue #223 (runtime/physics.h, docs/PHYSICS.md).
    items_.push_back({"PHYSICS",
                      [c, name] { return name(physics::kModeNames, physics::kModeCount, c->physics); },
                      [c](int s) { if (s) c->physics = (c->physics + s + physics::kModeCount) % physics::kModeCount; },
                      "S3K: run, jump and roll as in Sonic 3 and Knuckles"});
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Options); }});
}

// Issue #47 (frontend/speedrun.h, docs/SPEEDRUN.md): the overlays, where they
// go, and starting or resetting a run by hand -- the only way on a phone,
// which has no keys for it. Reachable from the pause menu too.
void Menu::build_speedrun() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    auto toggle = [this](const char* label, bool Config::*field, const char* note) {
        Config* cc = cfg_;
        items_.push_back({label, [cc, field] { return on_off(cc->*field); },
                          [cc, field](int s) { if (s) cc->*field = !(cc->*field); }, note});
    };
    toggle("TIMER", &Config::sr_timer, "real time and game time of the run");
    toggle("SPLITS", &Config::sr_splits, "each level finished, against your best");
    items_.push_back({"COMPARE", [c] { return std::string(c->sr_compare_game ? "GAME TIME" : "REAL TIME"); },
                      [c](int s) { if (s) c->sr_compare_game = !c->sr_compare_game; },
                      "what the splits and the best go by"});
    toggle("INPUT DISPLAY", &Config::sr_input, "the pads' buttons");
    auto corner_row = [this](const char* label, std::string Config::*field, speedrun::Corner fallback) {
        Config* cc = cfg_;
        static const char* kNames[] = {"TOP LEFT", "TOP RIGHT", "BOTTOM LEFT", "BOTTOM RIGHT"};
        items_.push_back({label,
                          [cc, field, fallback] { return std::string(kNames[int(speedrun::parse_corner(cc->*field, fallback))]); },
                          [cc, field, fallback](int s) {
                              if (!s) return;
                              speedrun::Corner k = speedrun::parse_corner(cc->*field, fallback);
                              cycle(k, 4, s);
                              cc->*field = speedrun::corner_name(k);
                          }});
    };
    corner_row("TIMER CORNER", &Config::sr_timer_corner, speedrun::Corner::TopRight);
    corner_row("INPUT CORNER", &Config::sr_input_corner, speedrun::Corner::BottomLeft);
    items_.push_back({"OPACITY", [c] { return std::to_string(c->sr_opacity) + "%"; },
                      [c](int s) { if (s) c->sr_opacity = std::clamp(c->sr_opacity + 5 * s, 10, 100); }});
    items_.push_back({"START RUN", {}, [this](int step) {
        if (step != 0) return;
        close();
        if (hooks_.speedrun_start) hooks_.speedrun_start();
    }, "or START on DATA LOAD starts one"});
    items_.push_back({"RESET RUN", {}, [this](int step) {
        if (step != 0) return;
        close();
        if (hooks_.speedrun_reset) hooks_.speedrun_reset();
    }, "or going back to the title"});
    auto key_row = [this](const char* label, const char* capture, std::string Config::*field) {
        Config* cc = cfg_;
        items_.push_back({label,
                          [this, cc, capture, field] {
                              if (awaiting_ == capture) return std::string("PRESS A KEY");
                              const std::string& v = cc->*field;
                              return v.empty() ? std::string("-") : upper(v);
                          },
                          [this, capture](int step) { if (step == 0) awaiting_ = capture; },
                          {}, /*read_only=*/false, /*pressed=*/true});
    };
    key_row("START RUN KEY", kRunStartCapture, &Config::sr_start_key);
    key_row("RESET RUN KEY", kRunResetCapture, &Config::sr_reset_key);
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Extras); }});
}

// Issue #46 (net/netplay.h, docs/NETPLAY.md): host or join a game, the
// address and port, the input delay, how it is going, and leaving.
void Menu::build_netplay() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    items_.push_back({"HOST A GAME", {}, [this](int step) {
        if (step == 0 && hooks_.netplay_host) hooks_.netplay_host();
    }, "you are player 1; your friend joins you"});
    items_.push_back({"JOIN A GAME", {}, [this](int step) {
        if (step == 0 && hooks_.netplay_join) hooks_.netplay_join();
    }, "you are player 2, at the address below"});
    items_.push_back({"ADDRESS",
                      [this, c] {
                          if (editing_ == &c->netplay_address) return upper(c->netplay_address) + "_";
                          return c->netplay_address.empty() ? std::string("TYPE ONE") : upper(c->netplay_address);
                      },
                      [this, c](int step) {
                          if (step == 0)
                              begin_edit(&c->netplay_address, "0123456789.:abcdefghijklmnopqrstuvwxyz-[]", 63, {});
                      },
                      "the host's address:port", false, /*pressed=*/true});
    items_.push_back({"PORT",
                      [this, c] {
                          if (editing_ == &port_text_) return port_text_ + "_";
                          return std::to_string(c->netplay_port);
                      },
                      [this, c](int step) {
                          if (step == 0) {
                              port_text_ = std::to_string(c->netplay_port);
                              begin_edit(&port_text_, "0123456789", 5, [this, c] {
                                  const int p = std::atoi(port_text_.c_str());
                                  if (p > 0 && p < 65536) c->netplay_port = p;
                              });
                          } else {
                              c->netplay_port = std::clamp(c->netplay_port + step, 1, 65535);
                          }
                      },
                      "the UDP port a host waits on", false, /*pressed=*/true});
    items_.push_back({"INPUT DELAY",
                      [c] { return std::to_string(c->netplay_delay) + (c->netplay_delay == 1 ? " FRAME" : " FRAMES"); },
                      [c](int s) { if (s) c->netplay_delay = std::clamp(c->netplay_delay + s, 0, 4); },
                      "more: fewer corrections, later controls"});
    items_.push_back({"STATUS", [this] { return hooks_.netplay_status ? hooks_.netplay_status() : std::string("OFF"); },
                      [](int) {}, "", /*read_only=*/true});
    items_.push_back({"DISCONNECT", {}, [this](int step) {
        if (step == 0 && hooks_.netplay_leave) hooks_.netplay_leave();
    }});
    items_.push_back({"BACK", {}, [this](int) { back_out(); }});
}

// Who is who in the TEAMS rows: each player's character and partner.
void Menu::add_vs_team_rows(int p, const std::string& who) {
    using namespace stage_select;
    std::vector<std::string> names = characters_;
    if (names.size() != size_t(kCharacterCount)) names.assign(std::begin(kCharacters), std::end(kCharacters));
    auto value = [names](const int* it) {
        return *it >= 0 && *it < kCharacterCount ? names[size_t(*it)] : std::string();
    };
    auto step_character = [names](int* it, int s) {
        for (int i = 0; s && i < kCharacterCount; ++i) {
            *it = (*it + s + kCharacterCount) % kCharacterCount;
            if (!is_placeholder_name(names[size_t(*it)])) return;
        }
    };
    int* player = &cfg_->vs_player[p];
    int* combi = &cfg_->vs_combi[p];
    items_.push_back({who + "PLAYER", [player, value] { return value(player); },
                      [player, step_character](int s) { step_character(player, s); }});
    items_.push_back({who + "PARTNER", [combi, value] { return value(combi); },
                      [combi, step_character](int s) { step_character(combi, s); }});
}

// Issue #203 (frontend/vs_race.h, docs/VS_RACE.md): VS RACE. Two to
// kVsMaxPlayers players race through a level, each in a game of their own,
// each with the team they pick, the others drawn as ghosts; the first to the
// goal wins. LOCAL is one screen split between them; ONLINE is netplay's link,
// from several devices with one or more players each: one hosts (and picks the
// stage), the others join, and the race starts from the lobby once all are
// ready.
void Menu::build_vs_race() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    using namespace stage_select;
    // The places a race can be run in: TIME ATTACK's, but INTRODUCTION,
    // which keeps no clock (vs_race::raceable).
    static const int kRacePlaces[] = {0, 1, 2, 3, 4, 5};
    constexpr int kRacePlaceCount = int(sizeof kRacePlaces / sizeof kRacePlaces[0]);
    auto fix_level = [c] {
        if (!has_level(c->vs_place, c->vs_level)) c->vs_level = first_level(c->vs_place);
    };
    if (c->vs_place < 0 || c->vs_place >= kRacePlaceCount) c->vs_place = 0;
    fix_level();
    const bool active = hooks_.vs_active && hooks_.vs_active();
    const bool lobby = hooks_.vs_in_lobby && hooks_.vs_in_lobby();
    const bool hosting = hooks_.vs_hosting && hooks_.vs_hosting();
    const std::vector<std::pair<std::string, std::string>> last =
        hooks_.vs_standings ? hooks_.vs_standings() : std::vector<std::pair<std::string, std::string>>{};
    auto standings = [this, &last] {
        for (const auto& [who, time] : last)
            items_.push_back({who, [time = time] { return time; }, [](int) {}, "", /*read_only=*/true});
    };
    if (lobby) {
        // Connected: the next race, once everyone is ready for it.
        items_.push_back({last.empty() ? "READY TO RACE" : "RACE AGAIN",
                          [this] { return std::string(hooks_.vs_ready && hooks_.vs_ready() ? "READY" : "PRESS WHEN READY"); },
                          [this](int step) {
                              if (step == 0 && hooks_.vs_set_ready) hooks_.vs_set_ready(!(hooks_.vs_ready && hooks_.vs_ready()));
                          },
                          hosting ? "it starts when all are ready: be the last one" : "it starts when everyone is ready", false,
                          /*pressed=*/true});
        items_.push_back({"STATUS", [this] { return hooks_.vs_status ? hooks_.vs_status() : std::string(); },
                          [](int) {}, "", /*read_only=*/true});
        if (hooks_.vs_places)
            items_.push_back({"PLAYERS",
                              [this] {
                                  const std::pair<int, int> n = hooks_.vs_places();
                                  return std::to_string(n.first) + " OF UP TO " + std::to_string(n.second);
                              },
                              [](int) {}, "", /*read_only=*/true});
        for (const VsDeviceRow& d : hooks_.vs_lobby ? hooks_.vs_lobby() : std::vector<VsDeviceRow>{}) {
            const int id = d.id;
            // (In characters the menu's font has: no brackets, no "&".)
            Item row{d.label + (d.players > 1 ? "  " + std::to_string(d.players) + "P" : ""),
                     [this, id] {
                         if (confirm_remove_ == id) return std::string("REMOVE? PRESS AGAIN");
                         for (const VsDeviceRow& now : hooks_.vs_lobby())
                             if (now.id == id) return now.names + " - " + now.state;
                         return std::string("GONE");
                     },
                     [this, id](int step) {
                         if (step != 0) return;
                         if (confirm_remove_ != id) { confirm_remove_ = id; return; }
                         confirm_remove_ = -1;
                         if (hooks_.vs_remove) hooks_.vs_remove(id);
                     }};
            row.read_only = !d.removable;
            row.pressed = true;
            if (d.removable) row.note = "press to take them out";
            items_.push_back(std::move(row));
        }
        standings();
        if (!hosting && hooks_.vs_offer) {
            const std::vector<std::string> lines = hooks_.vs_offer();
            static const char* const kOffer[] = {"THE HOST'S RACE", "ITS RULES"};
            for (size_t i = 0; i < lines.size() && i < 2; ++i)
                items_.push_back({kOffer[i],
                                  [this, i] {
                                      const std::vector<std::string> now = hooks_.vs_offer();
                                      return i < now.size() ? now[i] : std::string();
                                  },
                                  [](int) {}, "", /*read_only=*/true});
        }
    }
    if (!lobby) {
        items_.push_back({"MODE", [c] { return std::string(c->vs_online ? "ONLINE" : "LOCAL"); },
                          [this, c](int s) {
                              if (!s) return;
                              c->vs_online = !c->vs_online;
                              refresh();
                          },
                          "one screen, or over the Internet"});
        // How many, here: 2 and up on one screen; online from one.
        const bool online = c->vs_online;
        int* n = online ? &c->vs_here : &c->vs_players;
        const int least = online ? 1 : 2;
        items_.push_back({online ? "PLAYERS HERE" : "PLAYERS", [n] { return std::to_string(*n); },
                          [this, n, least](int s) {
                              if (!s) return;
                              const int span = kVsMaxPlayers - least + 1;
                              *n = least + ((*n - least + s) % span + span) % span;
                              refresh();
                          },
                          online ? "on this device; others join from theirs" : "each with a controller of their own"});
    }
    if (!lobby || hosting) {
        items_.push_back({"ZONE", [c] { return std::string(kPlaces[c->vs_place].name); },
                          [c, fix_level](int s) {
                              if (!s) return;
                              c->vs_place = (c->vs_place + s + kRacePlaceCount) % kRacePlaceCount;
                              fix_level();
                          },
                          c->vs_online ? "the host's choice is raced" : ""});
        items_.push_back({"ACT", [c] { return std::to_string(c->vs_level); },
                          [c](int s) {
                              if (!s) return;
                              for (int i = 0; i < 8; ++i) {
                                  c->vs_level = (c->vs_level + s + 8) % 8;
                                  if (has_level(c->vs_place, c->vs_level)) return;
                              }
                          }});
        items_.push_back({"TIME OF DAY", [c] { return std::string(kTimes[std::clamp(c->vs_time / 2, 0, kTimeCount - 1)]); },
                          [c](int s) {
                              if (s) c->vs_time = ((c->vs_time / 2 + s + kTimeCount) % kTimeCount) * 2;
                          }});
    }
    items_.push_back({"RULES AND NAMES", {}, [this](int step) { if (step == 0) set_page(Page::VsRules); },
                      "pausing, bosses, when it ends, your name"});
    const int teams = std::clamp(c->vs_online ? c->vs_here : c->vs_players, 1, kVsMaxPlayers);
    if (teams == 1) add_vs_team_rows(0, "YOUR ");
    else if (teams == 2) add_vs_team_rows(0, "1P "), add_vs_team_rows(1, "2P ");
    else
        items_.push_back({"TEAMS", {}, [this](int step) { if (step == 0) set_page(Page::VsTeams); },
                          "each player's character and partner"});
    if (teams > 1) {
        items_.push_back({"SPLIT SCREEN",
                          [c, teams] {
                              if (teams > 2) return std::string("2 X 2");
                              return std::string(vs_race::layout_name(vs_race::Layout(std::clamp(c->vs_layout, 0, 2))));
                          },
                          [c, teams](int s) { if (s && teams == 2) c->vs_layout = (std::clamp(c->vs_layout, 0, 2) + s + 3) % 3; },
                          teams > 2 ? "" : "auto: top / bottom, side by side on a tall screen", /*read_only=*/teams > 2});
        items_.push_back({"CONTROLLERS",
                          [this, c, teams] {
                              const int pads = hooks_.pad_count ? hooks_.pad_count() : 0;
                              const std::vector<input::Devices> d = input::assign_devices(c->device, teams, pads);
                              std::string without;
                              for (int p = 0; p < teams; ++p)
                                  if (!d[size_t(p)].any()) without += (without.empty() ? "" : ", ") + std::to_string(p + 1) + "P";
                              return without.empty() ? std::string("ALL SET") : without + " HAS NONE";
                          },
                          [this](int step) { if (step == 0) set_page(Page::Controls); },
                          "AUTO shares the gamepads out", false, /*pressed=*/true});
    }
    if (!c->vs_online) {
        items_.push_back({hooks_.vs_again && hooks_.vs_again() ? "REMATCH" : "START RACE", {}, [this](int step) {
            if (step == 0 && hooks_.vs_start_local) hooks_.vs_start_local();
        }, teams > 2 ? "every player with a controller of their own" : "player 2 plays with the second controller"});
        standings();
    } else if (!lobby) {
        items_.push_back({"HOST A RACE", {}, [this](int step) {
            if (step == 0 && hooks_.vs_host) hooks_.vs_host();
        }, "you pick the zone; the others join you"});
        items_.push_back({"OPEN FOR UP TO", [c] { return std::to_string(std::max(c->vs_up_to, std::min(c->vs_here + 1, kVsMaxPlayers))) + " PLAYERS"; },
                          [c](int s) {
                              if (!s) return;
                              const int least = std::min(c->vs_here + 1, kVsMaxPlayers), span = kVsMaxPlayers - least + 1;
                              c->vs_up_to = least + ((std::max(c->vs_up_to, least) - least + s) % span + span) % span;
                          },
                          "a race you host, with yours"});
        items_.push_back({"JOIN A RACE", {}, [this](int step) {
            if (step == 0 && hooks_.vs_join) hooks_.vs_join();
        }, "at the address below"});
        items_.push_back({"ADDRESS",
                          [this, c] {
                              if (editing_ == &c->netplay_address) return upper(c->netplay_address) + "_";
                              return c->netplay_address.empty() ? std::string("TYPE ONE") : upper(c->netplay_address);
                          },
                          [this, c](int step) {
                              if (step == 0)
                                  begin_edit(&c->netplay_address, "0123456789.:abcdefghijklmnopqrstuvwxyz-[]", 63, {});
                          },
                          "the host's address:port", false, /*pressed=*/true});
        items_.push_back({"PORT",
                          [this, c] {
                              if (editing_ == &port_text_) return port_text_ + "_";
                              return std::to_string(c->netplay_port);
                          },
                          [this, c](int step) {
                              if (step == 0) {
                                  port_text_ = std::to_string(c->netplay_port);
                                  begin_edit(&port_text_, "0123456789", 5, [this, c] {
                                      const int p = std::atoi(port_text_.c_str());
                                      if (p > 0 && p < 65536) c->netplay_port = p;
                                  });
                              } else {
                                  c->netplay_port = std::clamp(c->netplay_port + step, 1, 65535);
                              }
                          },
                          "the UDP port a host waits on", false, /*pressed=*/true});
        standings();
    }
    if (!lobby)
        items_.push_back({"STATUS", [this] { return hooks_.vs_status ? hooks_.vs_status() : std::string("NO RACE"); },
                          [](int) {}, "", /*read_only=*/true});
    if (active || c->vs_online)
        items_.push_back({"LEAVE THE RACE", {}, [this](int step) {
            if (step == 0 && hooks_.vs_leave) hooks_.vs_leave();
        }});
    items_.push_back({"BACK", {}, [this](int) { back_out(); }});
}

void Menu::build_vs_teams() {
    items_.clear();
    if (!cfg_) return;
    const int teams = std::clamp(cfg_->vs_online ? cfg_->vs_here : cfg_->vs_players, 1, kVsMaxPlayers);
    for (int p = 0; p < teams; ++p) add_vs_team_rows(p, std::to_string(p + 1) + "P ");
    items_.push_back({"BACK", {}, [this](int) { back_out(); }});
}

void Menu::vs_changed() {
    if (page_ != Page::VsRace) return;
    const std::string keep = selected_label();
    refresh();
    select_row(keep);
}

// A player's name, typed: kept as the game's letters can write it.
void Menu::add_vs_name_row(const std::string& label, std::string* name) {
    items_.push_back({label,
                      [this, name, label] {
                          if (editing_ == &name_text_ && selected_label() == label) return upper(name_text_) + "_";
                          return name->empty() ? std::string("TYPE ONE") : *name;
                      },
                      [this, name](int step) {
                          if (step != 0) return;
                          name_text_ = *name;
                          for (char& ch : name_text_)
                              if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
                          begin_edit(&name_text_, vs_race::kNameCharacters, vs_race::kMaxName,
                                     [this, name] { *name = vs_race::clean_name(name_text_); });
                      },
                      "letters, digits and - . ! ?", false, /*pressed=*/true});
}

void Menu::build_vs_rules() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    const char* whose = c->vs_online ? "online, the host's rules count" : "";
    items_.push_back({"PAUSING", [c] { return on_off(c->vs_pause); },
                      [c](int s) { if (s) c->vs_pause = !c->vs_pause; }, "a pause stops everyone"});
    items_.push_back({"RACE ENDS",
                      [c] { return std::string(vs_race::end_rule_name(vs_race::EndRule(std::clamp(c->vs_end, 0, vs_race::kEndRules - 1)))); },
                      [c](int s) {
                          if (s) c->vs_end = (std::clamp(c->vs_end, 0, vs_race::kEndRules - 1) + s + vs_race::kEndRules) % vs_race::kEndRules;
                      },
                      whose});
    items_.push_back({"BOSSES", [c] { return on_off(c->vs_bosses); },
                      [c](int s) { if (s) c->vs_bosses = !c->vs_bosses; }, "off: act 5 ends where its boss would begin"});
    items_.push_back({"HIT WITH NO RINGS", [c] { return std::string(c->vs_ringless ? "LOSES" : "AS IN THE GAME"); },
                      [c](int s) { if (s) c->vs_ringless = !c->vs_ringless; }, "your own character, not the partner"});
    const int players = std::clamp(c->vs_online ? c->vs_here : c->vs_players, 1, kVsMaxPlayers);
    for (int p = 0; p < players; ++p)
        add_vs_name_row(players == 1 ? std::string("YOUR NAME") : std::to_string(p + 1) + "P NAME", &c->vs_name[p]);
    items_.push_back({"SHOW NAMES", [c] { return on_off(c->vs_show_names); },
                      [c](int s) { if (s) c->vs_show_names = !c->vs_show_names; }, "over the characters' heads"});
    items_.push_back({"BACK", {}, [this](int) { back_out(); }});
}

void Menu::build_vs_pause() {
    items_.clear();
    items_.push_back({"RESUME", {}, [this](int step) { if (step == 0) close(); }});
    items_.push_back({"RACE", [this] { return hooks_.vs_pause_note ? hooks_.vs_pause_note() : std::string(); },
                      [](int) {}, "", /*read_only=*/true});
    std::string sides[kVsMaxPlayers];
    int here = 0;
    for (int p = 0; p < kVsMaxPlayers; ++p) {
        sides[p] = hooks_.vs_side ? hooks_.vs_side(p) : std::string();
        here += !sides[p].empty();
    }
    if (hooks_.vs_here) here = hooks_.vs_here();
    const bool many = hooks_.vs_many && hooks_.vs_many();
    for (int p = 0; p < kVsMaxPlayers; ++p) {
        if (sides[p].empty()) continue;
        // Online only this device's; on one screen each player has their own.
        items_.push_back({here < 2 ? std::string("SURRENDER") : sides[p] + " SURRENDERS",
                          [this, p] { return std::string(confirm_surrender_ == p ? "SURE? PRESS AGAIN" : ""); },
                          [this, p](int step) {
                              if (step != 0) return;
                              if (confirm_surrender_ != p) { confirm_surrender_ = p; return; }
                              close();
                              if (hooks_.vs_surrender) hooks_.vs_surrender(p);
                          },
                          many ? "the race goes on for the others" : "the other player wins", false, /*pressed=*/true});
    }
    items_.push_back({"LEAVE THE RACE", {}, [this](int step) {
        if (step == 0 && hooks_.vs_leave) hooks_.vs_leave();
    }, "back to the title"});
}

// Issue #167 (frontend/retro_achievements.h, docs/RETROACHIEVEMENTS.md):
// RetroAchievements in casual mode. Off until switched on here; the login
// asks for the account's name and password once, keeps only the token RA
// gives back, and forgets the password as soon as it is sent.
void Menu::build_retro() {
    items_.clear();
    Config* c = cfg_;
    if (!c) return;
    items_.push_back({"RETROACHIEVEMENTS", [c] { return on_off(c->ra_enabled); },
                      [this, c](int s) {
                          if (!s) return;
                          c->ra_enabled = !c->ra_enabled;
                          if (hooks_.ra_changed) hooks_.ra_changed();
                      },
                      "casual mode only; off by default"});
    // Names are letters and digits; passwords anything printable, with
    // their capitals kept.
    static const char kNameChars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
    static const char kPasswordChars[] =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    items_.push_back({"USERNAME",
                      [this] {
                          if (editing_ == &ra_user_) return upper(ra_user_) + "_";
                          return ra_user_.empty() ? std::string("TYPE IT") : upper(ra_user_);
                      },
                      [this](int step) {
                          if (step == 0) begin_edit(&ra_user_, kNameChars, 32, {}, /*keep_case=*/true);
                      },
                      "your RetroAchievements account", false, /*pressed=*/true});
    items_.push_back({"PASSWORD",
                      [this] {
                          // Never shown: a star a letter while typed.
                          if (editing_ == &ra_password_) return std::string(ra_password_.size(), '*') + "_";
                          return ra_password_.empty() ? std::string("TYPE IT") : std::string(ra_password_.size(), '*');
                      },
                      [this](int step) {
                          if (step == 0) begin_edit(&ra_password_, kPasswordChars, 128, {}, /*keep_case=*/true);
                      },
                      "sent once to log in, never kept", false, /*pressed=*/true});
    items_.push_back({"LOG IN", {}, [this, c](int step) {
        if (step != 0 || ra_user_.empty() || ra_password_.empty()) return;
        // Logging in is asking for it: on, too.
        if (!c->ra_enabled) {
            c->ra_enabled = true;
            if (hooks_.ra_changed) hooks_.ra_changed();
        }
        if (hooks_.ra_login) hooks_.ra_login(ra_user_, ra_password_);
        forget_password();
    }});
    items_.push_back({"STATUS", [this] { return hooks_.ra_status ? hooks_.ra_status() : std::string("OFF"); },
                      [](int) {}, "", /*read_only=*/true});
    items_.push_back({"LOG OUT", {}, [this](int step) {
        if (step != 0) return;
        forget_password();
        if (hooks_.ra_logout) hooks_.ra_logout();
    }, "forget the account on this device"});
    // Issue #207: RA's pop-ups, about half the size (the default) or the
    // size of the program's own notices.
    items_.push_back({"POP-UP SIZE", [c] { return std::string(c->ra_popup_small ? "SMALL" : "NORMAL"); },
                      [c](int s) {
                          if (s) c->ra_popup_small = !c->ra_popup_small;
                      },
                      "RetroAchievements' notices on screen"});
    // And where: the top right (the default), clear of the button hints
    // along the bottom, or the lower left as before.
    items_.push_back({"POP-UP CORNER", [c] { return std::string(c->ra_popup_top_right ? "TOP RIGHT" : "BOTTOM LEFT"); },
                      [c](int s) {
                          if (s) c->ra_popup_top_right = !c->ra_popup_top_right;
                      },
                      "where RetroAchievements' notices show"});
    Item note{"PAUSED WITH CHEATS, LEVEL SELECT, TIME ATTACK", {}, {}};
    note.read_only = true;
    items_.push_back(std::move(note));
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Extras); }});
}

void Menu::forget_password() {
    // Overwritten before they are let go, so no copy lingers in a freed
    // block: the password, and the copy a second edit of it keeps to put
    // back on Escape.
    auto wipe = [](std::string& s) {
        std::fill(s.begin(), s.end(), '\0');
        s.clear();
    };
    if (editing_ == &ra_password_ || edit_before_is_password_) {
        if (editing_ == &ra_password_) editing_ = nullptr;
        wipe(edit_before_);
        edit_before_is_password_ = false;
    }
    wipe(ra_password_);
}

void Menu::begin_edit(std::string* target, const char* allowed, size_t max_len, std::function<void()> done,
                      bool keep_case) {
    editing_ = target;
    edit_before_ = *target;
    edit_before_is_password_ = target == &ra_password_;
    edit_allowed_ = allowed;
    edit_max_ = max_len;
    edit_done_ = std::move(done);
    edit_keep_case_ = keep_case;
}

void Menu::end_edit(bool keep) {
    if (!editing_) return;
    std::string* target = editing_;
    editing_ = nullptr;
    if (!keep) {
        *target = edit_before_;
        return;
    }
    if (edit_done_) edit_done_();
}

bool Menu::on_text(const char* text) {
    if (!editing_ || !text) return false;
    for (const char* p = text; *p; ++p) {
        char ch = *p;
        if (ch >= 'A' && ch <= 'Z' && !edit_keep_case_) ch = char(ch - 'A' + 'a');
        if (!ch || !std::strchr(edit_allowed_, ch) || editing_->size() >= edit_max_) continue;
        editing_->push_back(ch);
    }
    return true;
}

bool Menu::edit_key(int key) {
    if (!editing_) return true;
    std::string& t = *editing_;
    const std::string allowed = edit_allowed_;
    switch (key) {
    case 0: end_edit(true); break;
    case 1: end_edit(false); break;
    case 2: if (!t.empty()) t.pop_back(); break;
    case 3: case 4: {
        // The last character steps through the ones allowed, as on a
        // console's name entry: all a pad has to type with.
        if (t.empty() || allowed.empty()) {
            if (!allowed.empty() && t.size() < edit_max_) t.push_back(allowed[0]);
            break;
        }
        size_t i = allowed.find(t.back());
        if (i == std::string::npos) i = 0;
        i = (i + (key == 3 ? 1 : allowed.size() - 1)) % allowed.size();
        t.back() = allowed[i];
        break;
    }
    case 5:
        if (!allowed.empty() && t.size() < edit_max_) t.push_back(t.empty() ? allowed[0] : t.back());
        break;
    }
    return true;
}

void Menu::front_changed() {
    if (page_ != Page::Front) return;
    const std::string keep = selected_label();
    build_front();
    selected_ = 0;
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].label == keep) selected_ = int(i);
}

void Menu::refresh() {
    const int keep = selected_, top = scroll_;
    info_lines_.clear();
    if (page_ == Page::Mods) build_mods();
    else if (page_ == Page::ModInfo) build_mod_info();
    else if (page_ == Page::VsRace) build_vs_race();
    else if (page_ == Page::VsPause) build_vs_pause();
    selected_ = items_.empty() ? 0 : std::clamp(keep, 0, int(items_.size()) - 1);
    scroll_ = top;
}

namespace {

// What a pack holds, in words.
std::string pack_contents(const mod_packs::Pack& p) {
    std::vector<std::string> what;
    if (p.textures) what.push_back("graphics");
    if (p.characters) what.push_back("characters");
    if (p.music) what.push_back("music");
    if (p.patches) what.push_back("ROM patches");
    if (p.touch) what.push_back("touch controls");
    if (p.samples) what.push_back("drum samples");
    if (p.levels) what.push_back("levels");
    std::string s;
    for (const auto& w : what) s += (s.empty() ? "" : ", ") + w;
    return s.empty() ? std::string("nothing yet") : s;
}

} // namespace

// Issue #42: the mod packs, highest priority first. Left/right turns the
// highlighted one on or off; Enter (or a second tap) opens its page, with
// its description and MOVE UP / MOVE DOWN. Leaving the page after a change
// has the app apply it (leave_mods), as RELOAD MODS does at once.
void Menu::build_mods() {
    items_.clear();
    if (std::vector<mod_packs::Pack>* list = packs()) {
        for (size_t i = 0; i < list->size(); ++i) {
            const mod_packs::Pack& p = (*list)[i];
            // Issue #146: the mods that come with the game, after the packs,
            // under a heading of their own.
            if (p.builtin && (i == 0 || !(*list)[i - 1].builtin)) {
                Item head{"BUILT-IN MODS", {}, {}, "by the community, off until turned on"};
                head.read_only = true;
                items_.push_back(std::move(head));
            }
            Item it{upper(p.title()),
                    [this, i] {
                        const std::vector<mod_packs::Pack>* l = packs();
                        return l && i < l->size() && (*l)[i].enabled ? std::string("ON") : std::string("OFF");
                    },
                    [this, i](int step) {
                        std::vector<mod_packs::Pack>* l = packs();
                        if (!l || i >= l->size()) return;
                        if (step == 0) {
                            mod_index_ = i;
                            set_page(Page::ModInfo);
                            return;
                        }
                        if (cfg_) mod_packs::set_enabled(cfg_->mod_order, *l, i, !(*l)[i].enabled);
                        mods_dirty_ = true;
                        if (hooks_.mods_changed) hooks_.mods_changed();
                        refresh();
                    },
                    p.loose ? std::string("your own files")
                    : p.builtin ? "by " + p.info.author
                    : p.too_new ? std::string("NEEDS A NEWER GAME")
                                : p.info.version};
            // Enter opens the pack's page rather than switching it.
            it.pressed = true;
            items_.push_back(std::move(it));
        }
    }
    const bool restart = hooks_.mods_need_restart && hooks_.mods_need_restart();
    items_.push_back({"RELOAD MODS", {},
                      [this](int step) {
                          if (step != 0) return;
                          mods_dirty_ = false;
                          if (hooks_.reload_mods) hooks_.reload_mods();
                          refresh();
                      },
                      restart ? "patches and stats: restart the game" : "read the Mods folder again"});
    const std::vector<mod_packs::Pack>* list = packs();
    if (!list || std::none_of(list->begin(), list->end(), [](const mod_packs::Pack& p) { return !p.builtin; })) {
        Item none{"NO MODS YET", {}, {}, "a folder per mod in Mods, see README"};
        none.read_only = true;
        items_.push_back(std::move(none));
    }
    if (hooks_.share_mods_folder) {
        Item folder{"MODS FOLDER",
                    [this] { return hooks_.mods_folder && !hooks_.mods_folder().empty() ? std::string("SHARED")
                                                                                       : std::string("ALLOW ACCESS"); },
                    [this](int step) { if (step == 0 && hooks_.share_mods_folder) hooks_.share_mods_folder(); },
                    "ChaotixRecompiled/Mods in your phone's storage"};
        folder.pressed = true;
        items_.push_back(std::move(folder));
    }
    // Issue #229: each level as it loads, written as a level mod to edit
    // (EXTRAS is full; this is where mods are made anyway).
    items_.push_back({"DUMP LEVELS",
                      [this] { return on_off(cfg_ && cfg_->dump_levels); },
                      [this](int s) { if (s && cfg_) cfg_->dump_levels = !cfg_->dump_levels; },
                      "save the levels played to Mods/Levels/Dump"});
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Extras); }});
}

// One pack: what mod.ini says about it (drawn under the heading, with its
// preview), and switching and moving it.
void Menu::build_mod_info() {
    items_.clear();
    std::vector<mod_packs::Pack>* list = packs();
    if (!list || mod_index_ >= list->size()) {
        items_.push_back({"BACK", {}, [this](int) { set_page(Page::Mods); }});
        return;
    }
    const mod_packs::Pack& p = (*list)[mod_index_];
    if (p.loose) {
        info_lines_.push_back("Files in the Mods folder's own Textures, Characters, Music, Patches and Touch "
                              "folders. They come before every pack.");
    } else {
        std::string by = p.info.version.empty() ? std::string() : "Version " + p.info.version;
        if (!p.info.author.empty()) by += (by.empty() ? "By " : ", by ") + p.info.author;
        if (!by.empty()) info_lines_.push_back(by);
        std::string d = p.info.description;
        for (size_t at; (at = d.find('\n')) != std::string::npos; d.erase(0, at + 1)) info_lines_.push_back(d.substr(0, at));
        if (!d.empty()) info_lines_.push_back(d);
        if (!p.info.url.empty()) info_lines_.push_back(p.info.url);
        if (!p.has_ini) info_lines_.push_back("(no mod.ini: named after its folder, " + p.id + ")");
    }
    if (p.builtin)
        info_lines_.push_back("Built into the game: a change to its code, not files. Off unless turned on here.");
    else
        info_lines_.push_back("Has: " + pack_contents(p) + ". Place " + std::to_string(mod_index_ + 1) + " of " +
                              std::to_string(list->size()) + ", the first winning.");
    if (p.too_new) info_lines_.push_back("Made for version " + p.info.min_version + " or later; it may not work.");
    if (p.changes_game())
        info_lines_.push_back("Patches and character stats apply when the game is started again.");

    items_.push_back({"ENABLED",
                      [this] {
                          const std::vector<mod_packs::Pack>* l = packs();
                          return l && mod_index_ < l->size() && (*l)[mod_index_].enabled ? std::string("ON")
                                                                                         : std::string("OFF");
                      },
                      [this](int s) {
                          std::vector<mod_packs::Pack>* l = packs();
                          if (!s || !l || mod_index_ >= l->size()) return;
                          if (cfg_) mod_packs::set_enabled(cfg_->mod_order, *l, mod_index_, !(*l)[mod_index_].enabled);
                          mods_dirty_ = true;
                          if (hooks_.mods_changed) hooks_.mods_changed();
                      }});
    if (!p.loose && !p.builtin) {
        auto mover = [this](int delta) {
            return [this, delta](int step) {
                std::vector<mod_packs::Pack>* l = packs();
                if (step != 0 || !l || !cfg_) return;
                if (mod_packs::move(cfg_->mod_order, *l, mod_index_, delta)) {
                    mod_index_ = size_t(long(mod_index_) + delta);
                    mods_dirty_ = true;
                    if (hooks_.mods_changed) hooks_.mods_changed();
                    refresh();  // its place, in the text above
                }
            };
        };
        items_.push_back({"MOVE UP", {}, mover(-1), "wins over the packs below it"});
        items_.push_back({"MOVE DOWN", {}, mover(+1)});
    }
    items_.push_back({"BACK", {}, [this](int) { set_page(Page::Mods); }});
}

// Issue #48 (frontend/jukebox.h): the controls, then the SOUND TEST's songs
// by number and name. The app plays them on a machine of its own while this
// page is open, and holds the game meanwhile.
void Menu::build_music() {
    items_.clear();
    Config* c = cfg_;
    const std::vector<jukebox::Track> tracks = tracks_;
    auto status = [this] { return hooks_.music_status ? hooks_.music_status() : jukebox::Status{}; };
    auto name_of = [tracks](uint8_t id) {
        for (const auto& t : tracks)
            if (t.id == id) return jukebox::track_label(t);
        char buf[8];
        std::snprintf(buf, sizeof buf, "%02d", int(id));
        return std::string(buf);
    };
    Item now{"NOW PLAYING",
             [status, name_of] {
                 const jukebox::Status s = status();
                 if (s.failed) return std::string("NOT AVAILABLE");
                 if (!s.ready) return std::string("STARTING...");
                 if (!s.id) return std::string("STOPPED");
                 return name_of(s.id) + "  " + jukebox::format_time(s.seconds) + (s.fading ? "  FADING" : "");
             },
             [this, tracks, status](int step) {
                 // Enter here plays or stops, as a player's one button does.
                 if (step != 0 || tracks.empty()) return;
                 if (status().id) { if (hooks_.music_stop) hooks_.music_stop(); }
                 else if (hooks_.music_play) hooks_.music_play(status().last ? status().last : tracks.front().id);
             }};
    now.pressed = true;
    items_.push_back(std::move(now));
    // PLAY: the track chosen last, or the first; nothing while one plays.
    items_.push_back({"PLAY", {}, [this, tracks, status](int step) {
        if (step != 0 || !hooks_.music_play || tracks.empty() || status().id) return;
        const jukebox::Status s = status();
        hooks_.music_play(s.last ? s.last : tracks.front().id);
    }});
    items_.push_back({"STOP", {}, [this](int step) { if (step == 0 && hooks_.music_stop) hooks_.music_stop(); }});
    items_.push_back({"NEXT", {}, [this](int step) { if (step == 0 && hooks_.music_step) hooks_.music_step(+1); }});
    items_.push_back({"PREVIOUS", {}, [this](int step) { if (step == 0 && hooks_.music_step) hooks_.music_step(-1); }});
    items_.push_back({"FADE OUT", {}, [this](int step) { if (step == 0 && hooks_.music_fade) hooks_.music_fade(); }});
    if (c) {
        static const char* const kRepeat[] = {"LOOP TRACK", "PLAY ONCE", "PLAY ALL"};
        items_.push_back({"REPEAT", [c] { return std::string(kRepeat[std::clamp(c->music_repeat, 0, 2)]); },
                          [c](int s) { if (s) cycle(c->music_repeat, 3, s); }});
        static const int kFade[] = {0, 60, 90, 120, 180, 300};
        constexpr int kFades = int(sizeof kFade / sizeof kFade[0]);
        items_.push_back({"FADE OUT AFTER",
                          [c] { return c->music_fade_after > 0 ? jukebox::format_time(c->music_fade_after) : std::string("NEVER"); },
                          [c](int s) {
                              if (!s) return;
                              int at = 0;
                              for (int i = 0; i < kFades; ++i)
                                  if (kFade[i] == c->music_fade_after) at = i;
                              cycle(at, kFades, s);
                              c->music_fade_after = kFade[at];
                          },
                          "once and all"});
    }
    // The game's own SOUND TEST (issue #102), with its keyboards and level
    // meters: the game itself is taken there, as START GAME hands it over.
    if (hooks_.game_sound_test)
        items_.push_back({"GAME'S SOUND TEST", {}, [this](int) {
                              close();
                              hooks_.game_sound_test();
                          },
                          "the original screen"});
    for (const jukebox::Track& t : tracks) {
        const uint8_t id = t.id;
        Item it{jukebox::track_label(t),
                [status, id] {
                    const jukebox::Status s = status();
                    return s.id == id ? std::string("PLAYING") : std::string();
                },
                [this, id](int step) {
                    if (step != 0 || !hooks_.music_play) return;
                    hooks_.music_play(id);
                },
                hooks_.music_replaced && hooks_.music_replaced(id) ? "REPLACED BY MOD" : ""};
        it.pressed = true;  // Enter plays it; left and right do nothing
        items_.push_back(std::move(it));
    }
    items_.push_back({"BACK", {}, [this](int) { set_page(music_back_); }});
}

void Menu::move(int delta) {
    confirm_reset_ = false;
    confirm_surrender_ = -1;
    confirm_remove_ = -1;
    confirm_slot_ = -1;
    if (items_.empty()) return;
    const int n = int(items_.size());
    const int step = delta < 0 ? -1 : 1;
    // A row that only shows something (a record) is stepped over rather than
    // stopped on, so it does not sit in the way of the entries below it.
    for (int moved = 0; moved < n; ++moved) {
        selected_ = (selected_ + step + n) % n;
        if (!items_[size_t(selected_)].read_only) break;
    }
    anim_ = 0;
}

void Menu::activate(int step) {
    if (selected_ < 0 || selected_ >= int(items_.size())) return;
    const Item& it = items_[size_t(selected_)];
    // An action ignores left/right. A value steps forward on "activate", so
    // Enter, the pad's confirm button and a tap all change it, unless it is a
    // row that is pressed rather than stepped.
    if (!it.value && step != 0) return;
    if (it.value && step == 0 && !it.pressed && !it.read_only) step = +1;
    if (it.act) it.act(step);
}

void Menu::back_out() {
    if (page_ == Page::Front) {
        close();
        if (hooks_.front_closed) {
            hooks_.front_closed();
        }
        return;
    }
    if (page_ == Page::Music) {
        set_page(music_back_);
    } else if (page_ == Page::VsPause) {
        close();  // back to the race
    } else if (is_row_page(page_)) {
        close();
    } else {
        const Page up = parent_of(page_);
        set_page(up != Page::Closed ? up : return_to_);
    }
}

bool Menu::on_key(SDL_Keycode key) {
    if (!open()) return false;
    if (editing_) {
        switch (key) {
        case SDLK_RETURN: case SDLK_KP_ENTER: return edit_key(0);
        case SDLK_ESCAPE: return edit_key(1);
        case SDLK_BACKSPACE: case SDLK_LEFT: return edit_key(2);
        case SDLK_UP: return edit_key(3);
        case SDLK_DOWN: return edit_key(4);
        case SDLK_RIGHT: return edit_key(5);
        default: return true;  // typed characters come as text
        }
    }
    if (!awaiting_.empty()) {
        // Capturing a binding. Escape abandons it; on a gamepad page a key is
        // simply the wrong kind of answer and is ignored.
        if (key == SDLK_ESCAPE) awaiting_.clear();
        else if (std::string* target = capture_target(awaiting_)) {
            const char* name = SDL_GetScancodeName(SDL_GetScancodeFromKey(key, nullptr));
            if (name && *name) {
                *target = name;
                awaiting_.clear();
            }
        } else if (!keys_pad_ && cfg_) {
            const SDL_Scancode sc = SDL_GetScancodeFromKey(key, nullptr);
            const char* name = SDL_GetScancodeName(sc);
            if (name && *name) {
                auto& binds = cfg_->keys_of(keys_player_);
                binds[awaiting_] = name;
                awaiting_.clear();
            }
        }
        return true;
    }
    if (waiting_for_title()) {
        // Before PUSH START: the keys that would drive the entries skip to
        // the title instead; Escape closes the front end as it always does.
        switch (key) {
        case SDLK_LEFT: case SDLK_RIGHT: case SDLK_UP: case SDLK_DOWN:
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
            skip_intro();
            return true;
        default:
            break;
        }
    }
    if (page_ == Page::TourRoute && key != SDLK_ESCAPE) {
        // Any button: a letter, the arrows, Enter. Not Alt, Shift or a
        // function key, which may be for the window.
        if (!(key & SDLK_SCANCODE_MASK) || key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP ||
            key == SDLK_DOWN || key == SDLK_KP_ENTER)
            tour_go_on();
        return true;
    }
    switch (key) {
    case SDLK_ESCAPE:
        back_out();
        return true;
    case SDLK_LEFT:
        if (is_row_page(page_)) move(-1); else activate(-1);
        return true;
    case SDLK_RIGHT:
        if (is_row_page(page_)) move(+1); else activate(+1);
        return true;
    case SDLK_UP:
        if (page_ == Page::Achievements) --scroll_; else if (is_list_page(page_)) move(-1);
        return true;
    case SDLK_DOWN:
        if (page_ == Page::Achievements) ++scroll_; else if (is_list_page(page_)) move(+1);
        return true;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE:
        if (page_ == Page::Achievements) set_page(return_to_); else activate(0);
        return true;
    default:
        return true;  // the menu swallows everything else while it is open
    }
}

bool Menu::on_pad_trigger(const char* name) {
    if (!open()) return false;
    // The triggers do nothing else in the menu; fast-forward and rewind,
    // which may use them, are read as held, not here.
    if (!awaiting_.empty() && !capture_target(awaiting_) && keys_pad_ && cfg_ && name && *name) bind_pad(name);
    return true;
}

bool Menu::on_menu_chord() {
    if (!open()) return false;
    // Typing, or waiting for a button to bind: as for the one-button menu
    // button, the press is theirs.
    if (!editing_ && awaiting_.empty()) back_out();
    return true;
}

bool Menu::on_pad(Uint8 button) {
    if (!open()) return false;
    if (editing_) {
        switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return edit_key(0);
        case SDL_GAMEPAD_BUTTON_EAST: return edit_key(1);
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return edit_key(2);
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return edit_key(3);
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return edit_key(4);
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return edit_key(5);
        default: return true;
        }
    }
    if (!awaiting_.empty()) {
        // The mirror of the keyboard case: only a gamepad page takes a button.
        // The fast-forward key wants a key; the pad's back button gives up.
        if (capture_target(awaiting_)) {
            if (button == SDL_GAMEPAD_BUTTON_EAST) awaiting_.clear();
        } else if (keys_pad_ && cfg_) {
            const char* name = SDL_GetGamepadStringForButton(SDL_GamepadButton(button));
            if (name && *name) bind_pad(name);
        }
        return true;
    }
    // The button that opened the menu closes it again, the way Escape does.
    if (cfg_ && SDL_GetGamepadButtonFromString(cfg_->menu_button.c_str()) == SDL_GamepadButton(button)) {
        back_out();
        return true;
    }
    if (waiting_for_title()) {
        switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        case SDL_GAMEPAD_BUTTON_DPAD_UP: case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        case SDL_GAMEPAD_BUTTON_SOUTH:
            skip_intro();
            return true;
        default:
            break;
        }
    }
    if (page_ == Page::TourRoute) {  // any button (the menu button, above, leaves)
        tour_go_on();
        return true;
    }
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        if (is_row_page(page_)) move(-1); else activate(-1);
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        if (is_row_page(page_)) move(+1); else activate(+1);
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        if (page_ == Page::Achievements) --scroll_; else if (is_list_page(page_)) move(-1);
        return true;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        if (page_ == Page::Achievements) ++scroll_; else if (is_list_page(page_)) move(+1);
        return true;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        if (page_ == Page::Achievements) set_page(return_to_); else activate(0);
        return true;
    case SDL_GAMEPAD_BUTTON_EAST:
        // The pad's "back" button backs out exactly like Escape, so closing
        // the front menu with it hands the game over too.
        back_out();
        return true;
    default:
        return true;
    }
}

bool Menu::on_touch_down(float x, float y) {
    if (!open()) return false;
    // A tap anywhere ends the typing, keeping the text (the on-screen
    // keyboard's own return key does too).
    if (editing_) end_edit(true);
    drag_y_ = y;
    drag_total_ = 0;
    for (const Hit& h : hits_) {
        if (x < h.r.x || x > h.r.x + h.r.w || y < h.r.y || y > h.r.y + h.r.h) continue;
        // The markers of a list longer than the screen step through it.
        if (h.index == kScrollUp || h.index == kScrollDown) {
            // AWARDS scrolls its cards; the lists move their selection.
            if (page_ == Page::Achievements) scroll_ += h.index == kScrollUp ? -1 : +1;
            else move(h.index == kScrollUp ? -1 : +1);
            drag_total_ = 1e9f;
            return true;
        }
        // The showcase's chips, arrows and START act on the first tap.
        if (h.tap) {
            if (h.index >= 0 && h.index != selected_) {
                selected_ = h.index;
                anim_ = 0;
            }
            const std::function<void()> act = h.tap;  // it may rebuild the page
            act();
            drag_total_ = 1e9f;
            return true;
        }
        // A tap on an entry selects it; a second tap acts on it, which keeps
        // one finger enough to drive the whole menu. On a value, the "<"
        // arrow steps it back and anywhere else on the row steps it forward.
        if (h.index == selected_) {
            const bool back = h.back_w > 0 && x >= h.back_x && x < h.back_x + h.back_w;
            activate(back ? -1 : 0);
        } else {
            selected_ = h.index;
            anim_ = 0;
        }
        drag_total_ = 1e9f;  // this touch is spoken for
        return true;
    }
    return true;
}

bool Menu::on_touch_up() {
    if (!open()) return false;
    if (page_ == Page::Achievements && drag_total_ < 1e8f) set_page(return_to_);
    return true;
}

// Issue #3: the front end is drawn on the game's own title screen, which fills
// the window as the game does in play; the app says where it is.
void Menu::set_picture(const SDL_FRect& image, int fb_width, int fb_height, int fb_extra) {
    picture_ = image;
    picture_fb_w_ = std::max(1, fb_width);
    picture_fb_h_ = std::max(1, fb_height);
    picture_extra_ = std::max(0, fb_extra);
}

SDL_FRect Menu::push_start_box(const SDL_FRect& image, int fb_width, int fb_height, int fb_extra) {
    // The title screen shows PUSH START in a lime-green frame under the
    // logo: columns 114-206 and lines 75-101 of its 320x224 picture once it
    // has settled (from about frame 1520 after power-on; it zooms in before
    // that), measured on the program's own screenshots of it. The selected
    // entry covers the inside of the frame's outer edge, columns 115-205 and
    // lines 76-100, so the game's prompt does not show beside ours. A wide
    // frame buffer has its extra columns either side (the title's horizon
    // goes on there since issue #77), so the box moves with the margin.
    constexpr float kX = 115, kY = 76, kW = 90, kH = 24;
    const float sx = image.w / float(std::max(1, fb_width)), sy = image.h / float(std::max(1, fb_height));
    return {image.x + (float(std::max(0, fb_extra)) + kX) * sx, image.y + kY * sy, kW * sx, kH * sy};
}

float Menu::title_picture_y(float y, float window_w, float window_h) {
    // A portrait window has room to spare above and below the picture; the
    // front end wants it all below, for its list.
    return window_h > window_w ? std::min(y, std::round(window_h * 0.03f)) : y;
}

SDL_FRect Menu::picture_rect(ui::Ui& g) const {
    if (picture_.w > 0 && picture_.h > 0) return picture_;
    const float W = g.width(), H = g.height();
    float w = W, h = W * 3.0f / 4.0f;
    if (h > H) {
        h = H;
        w = H * 4.0f / 3.0f;
    }
    return {(W - w) * 0.5f, title_picture_y((H - h) * 0.5f, W, H), w, h};
}

SDL_FRect Menu::title_box(ui::Ui& g) const {
    if (picture_.w > 0 && picture_.h > 0)
        return push_start_box(picture_, picture_fb_w_, picture_fb_h_, picture_extra_);
    return push_start_box(picture_rect(g), 320, 224, 0);
}

void Menu::set_backdrop(SDL_Texture* texture, float width, float height, ui::Color tint, ui::Color accent) {
    backdrop_ = texture;
    backdrop_w_ = width;
    backdrop_h_ = height;
    zone_tint_ = tint;
    zone_accent_ = accent;
}

bool Menu::backdrop_on() const { return backdrop_ && cfg_ && cfg_->menu_backdrop_on(); }

ui::Color Menu::accent() const { return backdrop_on() ? zone_accent_ : award_art::color::magenta; }

void Menu::fill(ui::Ui& g, const SDL_FRect& r, ui::Color plain, uint8_t tint_alpha) const {
    if (!backdrop_on()) {
        g.rect(r, plain);
        return;
    }
    // The zone's picture, then its own colour over it: translucent enough to
    // show the place, dark enough that white and yellow letters stay clear.
    g.image_cover(backdrop_, backdrop_w_, backdrop_h_, r);
    g.rect(r, zone_tint_.alpha(tint_alpha));
}

void Menu::draw(ui::Ui& g, achievements::Tracker& ach) {
    if (!open()) return;
    hits_.clear();
    anim_ += 0.08f;
    // The game's letters are the menu's only: the touch controls and the
    // notifications keep the pixel face.
    g.enable_game_font(cfg_ && cfg_->menu_game_font);

    // The front end is the title screen itself, with nothing over it but its
    // entries. Every other page dims the game behind it rather than covering
    // it, in the awards' near-black purple.
    if (page_ != Page::Front) g.rect({0, 0, g.width(), g.height()}, award_art::color::ink.alpha(150));

    if (page_ == Page::Front)
        draw_front(g);
    else if (page_ == Page::Main)
        draw_row_page(g, "Left/Right choose  Enter select  Esc close");
    else if (is_showcase())
        draw_showcase(g);
    else if (page_ == Page::TourRoute)
        draw_tour_route(g);
    else if (is_list_page(page_))
        draw_options(g);
    else
        draw_achievements(g, ach);
    g.enable_game_font(false);
    if (page_opened_ms_) {
        // Out of the dark, the same time at any refresh rate.
        constexpr float kPageFadeMs = 140.0f;
        const float t = float(SDL_GetTicks() - page_opened_ms_) / kPageFadeMs;
        if (t >= 1.0f) page_opened_ms_ = 0;
        else g.rect({0, 0, g.width(), g.height()}, award_art::color::ink.alpha(uint8_t(220.0f * (1.0f - t))));
    }
}

// The front end (issue #3): the entries on the game's title screen. The
// selected entry is on a purple plaque laid over the box the title shows PUSH
// START in, with a spinning ring at each end -- the two rings of the game's
// combi -- for the cursor, so the chosen entry is always where the player
// looks for PUSH START. In a landscape window the entries after it, in the
// order Down reaches them (round past the last to the first), are stacked
// under it on smaller banners over the characters, three of them, fading. In
// a portrait one the whole menu is a column in the room under the picture, in
// its own order, the selected entry's place marked. Nothing is drawn above the
// box, so the logo and the line under it stay clear. Before PUSH START is up
// only the hint is drawn (set_title_ready), and while the front end is open
// the app keeps the title from giving way to the attract demo
// (runtime/title_hold.h), so the plaque is only ever over the title.
void Menu::draw_front(ui::Ui& g) {
    namespace art = award_art;
    namespace col = award_art::color;
    using ui::Font;
    const size_t n = items_.size();
    if (n == 0) return;
    const float W = g.width(), H = g.height();
    const bool portrait = H > W;
    const float edge = std::max(2.0f, std::round(g.px(3)));
    const float margin = g.px(8);
    const int sel = std::clamp(selected_, 0, int(n) - 1);
    // A larger MENU SIZE (issue #49) spaces the entries a little more as well,
    // as the lists do, so a finger has more to land on.
    const float extra = g.px(4.0f * float(g.zoom()));
    const float lp = g.line_height(Font::Pixel);
    auto clamp_to = [](float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); };

    // The hint along the foot, on a dark strip of its own so that it reads
    // over any part of the title; whole phrases only. Before PUSH START is up
    // (the boot screens, the intro and the logo's zoom) it is all there is:
    // the plaque would float over the city and the road, and the first press
    // skips to the title and brings the entries up (waiting_for_title).
    const bool waiting = waiting_for_title();
    const char* hint = waiting ? "Enter skip intro  Esc close" : "Up/Down choose  Enter select  Esc close";
    if (g.text_width(kHintFont, hint) + g.px(24) > W - margin * 2)
        hint = waiting ? "Enter skip intro" : "Up/Down choose  Enter select";
    const float lh_hint = g.line_height(kHintFont);
    const float hint_h = lh_hint + g.px(12);
    auto draw_hint = [&] {
        const float hw = std::min(g.text_width(kHintFont, hint) + g.px(24), W - margin * 2);
        const SDL_FRect hr{(W - hw) * 0.5f, H - hint_h - g.px(4), hw, hint_h};
        g.rect(hr, col::ink.alpha(170), hint_h * 0.5f);
        g.text_fit(kHintFont, hr.x + g.px(12), hr.y + (hint_h - lh_hint) * 0.5f, hw - g.px(24), hint, col::text_dim);
    };
    if (waiting) {
        // A tap anywhere skips too: a finger has no Enter.
        hits_.push_back({{0, 0, W, H}, -1, 0, 0, [this] { skip_intro(); }});
        draw_hint();
        return;
    }
    const float top = g.px(4), bottom = std::max(top + lp * 2, H - hint_h - g.px(8));

    // The plaque: at least the PUSH START box, larger if its letters need it.
    // The large letters, unless they and the rings would not fit across the
    // window (a portrait one at a larger MENU SIZE): then the smaller ones,
    // so that it still has its rings.
    const SDL_FRect box = title_box(g);
    const std::string& label = items_[size_t(sel)].label;
    Font font = Font::PixelBig;
    for (Font f : {Font::PixelBig, Font::Pixel}) {
        font = f;
        const float h = std::max(box.h, g.line_height(f) + g.px(20) + extra);
        const float r = std::min(h * 0.3f, g.line_height(f) * 0.75f);
        // ...or when they would make the plaque much taller than the box
        // (a portrait window, where the letters are sized to its height).
        if (g.text_width(f, label) + h * 0.32f + (r * 2 + g.px(12)) * 2 + g.px(24) <= W - margin * 2 &&
            h <= box.h * 1.35f)
            break;
    }
    const float lf = g.line_height(font);
    const float plaque_h = std::min(std::max(box.h, lf + g.px(20) + extra), bottom - top);
    const float lean = plaque_h * 0.32f;
    const float ring_r = std::min(plaque_h * 0.3f, lf * 0.75f);
    const float ring_room = ring_r * 2 + g.px(12);
    const float tw = g.text_width(font, label);
    const float plaque_w = std::min(std::max(box.w + lean, tw + lean + ring_room * 2 + g.px(24)), W - margin * 2);
    // Too narrow for the rings and the words even so: the words keep the room.
    const bool rings = plaque_w - lean - ring_room * 2 - g.px(12) >= tw;
    const float cx = clamp_to(box.x + box.w * 0.5f, margin + plaque_w * 0.5f, W - margin - plaque_w * 0.5f);
    // Taller than the box, it grows downwards only: above the box are the
    // logo and the line under it, which stay clear.
    const float cy = clamp_to(box.y + std::max(box.h, plaque_h) * 0.5f, top + plaque_h * 0.5f,
                              bottom - plaque_h * 0.5f);
    const SDL_FRect plaque{cx - plaque_w * 0.5f, cy - plaque_h * 0.5f, plaque_w, plaque_h};

    // The entries after it, all as wide as the longest.
    // A portrait column is a little closer set, so that a phone holds all of
    // it at LARGE.
    float pitch = lp + g.px(portrait ? 12.0f : 16.0f) + extra;
    float row_h = lp + g.px(10) + extra * 0.5f;
    const float nlean = row_h * 0.4f;
    float nw = 0;
    for (const Item& it : items_) nw = std::max(nw, g.text_width(Font::Pixel, it.label));
    nw = std::min(nw + nlean * 2 + g.px(36), W - margin * 2);
    const float text_room = std::max(0.0f, nw - nlean * 2 - g.px(16));
    const float gap = g.px(6) + extra * 0.5f;
    float list_y = plaque.y + plaque.h + gap;
    if (portrait) list_y = std::max(list_y, picture_rect(g).y + picture_rect(g).h + gap);
    if (portrait) {
        // A little closer still where that is what it takes to show them all.
        const float all = (bottom - list_y) / float(n) - 0.01f;
        if (all < pitch && all >= lp + g.px(8) + extra) {
            pitch = all;
            row_h = std::min(row_h, pitch - g.px(2));
        }
    }
    const int room = int(std::max(0.0f, bottom - list_y) / pitch);
    auto entry = [&](int i, float slot_y, uint8_t a, bool here) {
        const SDL_FRect slot{cx - nw * 0.5f, slot_y, nw, pitch};
        const SDL_FRect b{slot.x, slot_y + (pitch - row_h) * 0.5f, nw, row_h};
        // The selected entry's own place in the column: purple edged in
        // magenta, in full brightness, as the plaque is.
        if (here) art::banner(g, b, nlean, col::magenta, col::magenta, 0);
        art::banner(g, here ? SDL_FRect{b.x + edge, b.y + edge, b.w - edge * 2, b.h - edge * 2} : b, nlean,
                    here ? col::purple : col::night.alpha(a), col::ink.alpha(a), edge);
        const std::string& l = items_[size_t(i)].label;
        const float w = std::min(g.text_width(Font::Pixel, l), text_room);
        g.text_fit(Font::Pixel, cx - w * 0.5f, b.y + (row_h - lp) * 0.5f, text_room, l,
                   here ? ui::theme::text : col::text_dim.alpha(a));
        hits_.push_back({slot, i});
    };
    // Which entries the arrows beside the plaque need to stand in for.
    bool before_shown = sel == 0, after_shown = sel == int(n) - 1;
    if (portrait) {
        // The whole menu in its own order, START GAME to QUIT, with the
        // selected entry's place marked; a column too long for the room
        // shows a window of it that keeps the entries either side of the
        // selection in view.
        const int fit = std::max(1, std::min(int(n), room));
        const int first = std::clamp(sel - (fit - 1) / 2, 0, int(n) - fit);
        for (int k = 0; k < fit; ++k) {
            const int i = first + k;
            entry(i, list_y + pitch * float(k), 235, i == sel);
        }
        before_shown = before_shown || sel - 1 >= first;
        after_shown = after_shown || sel + 1 < first + fit;
    } else {
        // Landscape: the entries after it, in the order Down reaches them
        // (round past the last to the first), fading out over the characters.
        const int shown = std::min({int(n) - 1, 3, room});
        for (int d = 1; d <= shown; ++d)
            entry((sel + d) % int(n), list_y + pitch * float(d - 1), uint8_t(d == 1 ? 235 : d == 2 ? 185 : 135),
                  false);
        before_shown = before_shown || shown >= int(n) - 1;
        after_shown = after_shown || shown > 0;
    }

    // The plaque, with a magenta stripe under it as under the AWARDS title.
    art::banner(g, {plaque.x + g.px(10), plaque.y + plaque.h - g.px(4), plaque.w - g.px(10), g.px(12)},
                lean * 0.3f, col::magenta, col::ink, edge);
    art::banner(g, plaque, lean, col::purple, col::ink, edge);

    // Arrows that step the selection, since a finger has no Up/Down: up
    // whenever the entry before this one is not shown (where a tap would
    // reach it), down likewise for the one after. Beside the plaque, or with
    // no room beside it at its right-hand end in place of the ring.
    const bool more_up = !before_shown, more_down = !after_shown;
    const float mh = std::min(plaque.h * 0.5f - g.px(3), lp + g.px(12)), mw = mh * 1.7f;
    const bool inside = plaque.x + plaque.w + g.px(8) + mw > W - g.px(4);
    const bool markers = more_up || more_down;
    const float mx = inside ? plaque.x + plaque.w - lean * 0.5f - edge - g.px(4) - mw : plaque.x + plaque.w + g.px(8);
    const float right_room = markers && inside ? mw + g.px(8) : (rings ? ring_room : 0.0f);
    const float left_room = rings ? ring_room : (markers && inside ? mw + g.px(8) : 0.0f);

    const float ring_x = lean * 0.5f + edge + g.px(6) + ring_r;
    if (rings) {
        const float turn = anim_ * 0.12f;
        art::ring(g, plaque.x + ring_x, cy, ring_r, turn);
        if (!(markers && inside))
            art::ring(g, plaque.x + plaque.w - ring_x, cy, ring_r, turn + 0.25f);  // a quarter turn behind
    }
    const float text_w = std::max(0.0f, plaque.w - lean - left_room - right_room - g.px(12));
    const float mid = plaque.x + lean * 0.5f + g.px(6) + left_room + text_w * 0.5f;
    g.text_fit(font, mid - std::min(tw, text_w) * 0.5f, cy - lf * 0.5f, text_w, label, ui::theme::text);

    // The arrows' targets go before the plaque's, which they may sit on.
    if (markers) {
        auto marker = [&](float my, bool up, int index) {
            const SDL_FRect m{mx, my, mw, mh};
            art::banner(g, m, mh * 0.3f, col::magenta, col::ink, edge);
            art::arrowhead(g, m.x + mw * 0.5f, m.y + mh * 0.5f, mh * 0.3f, up, col::gold, edge);
            hits_.push_back({{m.x - g.px(2), m.y - g.px(2), m.w + g.px(4), m.h + g.px(4)}, index});
        };
        if (more_up) marker(cy - mh - g.px(3), true, kScrollUp);
        if (more_down) marker(cy + g.px(3), false, kScrollDown);
    }
    hits_.push_back({plaque, sel});
    draw_hint();
}

void Menu::draw_row_page(ui::Ui& g, const char* hint) {
    const float item_h = g.line_height(ui::Font::Pixel);
    const float hint_h = g.line_height(kHintFont);
    const float gap = g.px(34);
    // Measure first so each line can be centred as a whole. A row too wide for
    // the window (a larger MENU SIZE, a narrow window) carries on onto a
    // second line rather than running off both sides.
    const float room = g.width() - g.px(32) * 2;
    std::vector<std::pair<size_t, float>> lines;  // first entry, width
    for (size_t i = 0; i < items_.size(); ++i) {
        const float w = g.text_width(ui::Font::Pixel, items_[i].label);
        if (lines.empty() || lines.back().second + gap + w > room) lines.push_back({i, w});
        else lines.back().second += gap + w;
    }
    if (lines.empty()) lines.push_back({0, 0.0f});
    const float line_h = item_h + g.px(22);
    // A band across the lower part, tall enough to hold the row and the hint,
    // so the art above it stays visible.
    const float band_h = g.px(26) + item_h + line_h * float(lines.size() - 1) + g.px(14) + hint_h + g.px(16);
    const float band_y = std::max(0.0f, g.height() - band_h - g.px(24));
    // Solid, or a zone's picture under a heavy tint: the title screen behind
    // it is bright, and a bar across the bottom is what these menus looked
    // like anyway.
    fill(g, {0, band_y, g.width(), band_h}, ui::theme::background, 205);
    g.rect({0, band_y, g.width(), g.px(3)}, accent());
    g.rect({0, band_y + band_h - g.px(3), g.width(), g.px(3)}, accent());

    size_t line = 0;
    float x = 0, y = band_y + g.px(26);
    for (size_t i = 0; i < items_.size(); ++i) {
        if (line < lines.size() && lines[line].first == i) {
            if (i > 0) y += line_h;
            // A single entry wider than the window is shortened rather than
            // centred off both of its sides.
            x = std::max(g.px(28), (g.width() - lines[line].second) * 0.5f);
            ++line;
        }
        const bool sel = int(i) == selected_;
        const float fit = std::max(0.0f, g.width() - x - g.px(8));
        const float w = std::min(g.text_width(ui::Font::Pixel, items_[i].label), fit);
        if (sel) {
            // The selected entry gets a marker that bobs, the way these menus
            // have always done it.
            const float bob = std::sin(anim_ * 3.0f) * g.px(2);
            g.text(ui::Font::Pixel, x - g.px(24) + bob, y, ">", accent());
            g.text_fit(ui::Font::Pixel, x, y, fit, items_[i].label, ui::theme::text);
            g.rect({x, y + item_h + g.px(4), w, g.px(3)}, accent());
        } else {
            g.text_fit(ui::Font::Pixel, x, y, fit, items_[i].label, ui::theme::text_faint);
        }
        SDL_FRect r{x - g.px(24), y - g.px(10), w + g.px(34), item_h + g.px(20)};
        r.x = std::max(0.0f, r.x);
        r.w = std::min(r.w, g.width() - r.x);
        hits_.push_back({r, int(i)});
        x += w + gap;
    }

    g.text_fit(kHintFont, std::max(g.px(8), (g.width() - g.text_width(kHintFont, hint)) * 0.5f),
               band_y + band_h - g.px(16) - hint_h, g.width() - g.px(16), hint, faint());
}

namespace {

// Splits s into lines no wider than max_w in f, at the given separator (a
// space for words, two for the hints' "Up/Down choose  Enter rebind"
// groups). A piece too wide for a line keeps a line to itself.
std::vector<std::string> wrap_lines(ui::Ui& g, ui::Font f, const std::string& s, float max_w, const std::string& sep) {
    std::vector<std::string> lines;
    std::string line;
    size_t at = 0;
    while (at <= s.size()) {
        size_t end = s.find(sep, at);
        if (end == std::string::npos) end = s.size();
        const std::string piece = s.substr(at, end - at);
        const std::string tried = line.empty() ? piece : line + sep + piece;
        if (!line.empty() && g.text_width(f, tried) > max_w) {
            lines.push_back(line);
            line = piece;
        } else {
            line = tried;
        }
        at = end + sep.size();
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

} // namespace

void Menu::draw_options(ui::Ui& g) {
    // Room for the selection marker inside the panel, and a margin outside
    // it; on a window too narrow for the whole panel (a portrait one, a larger
    // MENU SIZE) both shrink before the column does.
    const bool narrow = g.width() < g.px(560 + 34 * 2 + 24);
    const float pad = narrow ? g.px(28) : g.px(34);
    const std::string keys_heading = std::to_string(keys_player_ + 1) + (keys_pad_ ? "P GAMEPAD" : "P KEYBOARD");
    const char* heading = page_ == Page::TimeAttack ? "TIME ATTACK"
                        : page_ == Page::LevelSelect ? "LEVEL SELECT"
                        : page_ == Page::Tour ? "ZONE TOUR"
                        : page_ == Page::Cheats ? "CHEATS"
                        : page_ == Page::Codes ? "CODES"
                        : page_ == Page::Video ? "VIDEO"
                        : page_ == Page::Sound ? "SOUND"
                        : page_ == Page::Input ? "INPUT"
                        : page_ == Page::Extras ? "EXTRAS"
                        : page_ == Page::Controls ? "CONTROLS"
                        : page_ == Page::States ? "SAVE STATES"
                        : page_ == Page::StateKeys ? "STATES AND REWIND"
                        : page_ == Page::Keys
                              ? keys_heading.c_str()
                        : page_ == Page::Mods ? "MODS"
                        : page_ == Page::Music ? "MUSIC PLAYER"
                        : page_ == Page::Netplay ? "NETPLAY"
                        : page_ == Page::VsRace ? "VS RACE"
                        : page_ == Page::VsRules ? "RULES AND NAMES"
                        : page_ == Page::VsTeams ? "TEAMS"
                        : page_ == Page::MoreControls ? "PLAYERS 3 AND UP"
                        : page_ == Page::VsPause ? "VS RACE"
                        : page_ == Page::SaveData ? "SAVE DATA"
                        : "OPTIONS";
    std::string pack_heading = heading;
    if (page_ == Page::ModInfo) {
        const std::vector<mod_packs::Pack>* list = packs();
        pack_heading = list && mod_index_ < list->size() ? upper((*list)[mod_index_].title()) : "MOD";
    }
    const float widest = std::min(g.width() - pad * 2 - (narrow ? g.px(8) : g.px(24)), g.px(560));
    // As wide as the page needs (issue #3), not a fixed width with half of it
    // empty: its longest row with its value, its heading on its banner and
    // its hint, in steps of 40 units so that stepping a value does not make
    // the panel twitch. A pack's page keeps the whole width for its words.
    float need = g.px(300);
    if (!info_lines_.empty()) need = widest;
    g.cap_small_game_scale(std::max(1, (g.label_game_scale() + 1) / 2));  // the notes' scale (below)
    for (const Item& it : items_) {
        float w = g.text_width(ui::Font::Pixel, it.label);
        if (!it.note.empty()) w += g.text_width(kNoteFont, it.note) + g.px(16);
        if (it.value) w += g.text_width(ui::Font::Pixel, it.value()) + g.px(60);
        need = std::max(need, w);
    }
    g.cap_small_game_scale(0);
    need = std::max({need, g.text_width(kHintFont, "Up/Down choose  Left/Right change  Esc back"),
                     g.text_width(ui::Font::PixelBig, pack_heading) +
                         (g.line_height(ui::Font::PixelBig) + g.px(18)) * 0.9f + g.px(40)});
    need = std::ceil(need / g.px(40)) * g.px(40);
    const float column = std::min(widest, need);
    float x = (g.width() - column) * 0.5f;
    // The music player's keyboards (issue #102) go to the right of its list
    // when the window has room for both; the pair is centred together.
    const jukebox::Keys* keys = page_ == Page::Music && hooks_.music_keys ? hooks_.music_keys() : nullptr;
    const float keys_gap = g.px(24);
    const float keys_w = std::min(g.px(560), g.width() - (column + pad * 2) - keys_gap - g.px(32));
    const bool show_keys = keys && keys_w >= g.px(300);
    if (show_keys) x = (g.width() - (column + pad * 2 + keys_gap + keys_w)) * 0.5f + pad;
    // A larger MENU SIZE (issue #49) spaces the rows a little more as well,
    // so a finger has more to land on than the letters alone would give it.
    const float extra = g.px(4.0f * float(g.zoom()));
    const float row_h = g.line_height(ui::Font::Pixel) + g.px(16) + extra;
    const float head_h = g.line_height(ui::Font::PixelBig) + g.px(22);
    // A value too wide to sit beside its label - a controller's own name, say
    // - gets a line of its own rather than running into it.
    std::vector<bool> wrapped(items_.size(), false);
    // The notes are captions, so their letters stay well under the labels':
    // at most half the labels' scale, rounded up, which lets two lines of
    // them stack in a label's height. A note too long for one line beside its
    // label takes two there, wrapped at words, the value moving to a line of
    // its own if that makes the room; only where even that is too narrow (a
    // phone held upright) does the note go on lines of its own below.
    const int note_scale = std::min(g.small_game_scale(), std::max(1, (g.label_game_scale() + 1) / 2));
    g.cap_small_game_scale(note_scale);
    const float note_gap = g.px(16), note_indent = g.px(16);
    const float label_h = g.line_height(ui::Font::Pixel);
    std::vector<std::vector<std::string>> notes(items_.size());
    // Lines in the game's letters stack close; a note it cannot draw keeps
    // the pixel face's taller lines.
    std::vector<float> note_pitch(items_.size(), 0.0f);
    std::vector<bool> note_below(items_.size(), false);
    std::vector<float> note_room(items_.size(), 0.0f), notes_h(items_.size(), 0.0f);
    std::vector<float> row_hs(items_.size(), row_h);
    float rows_h = 0;
    for (size_t i = 0; i < items_.size(); ++i) {
        const Item& it = items_[i];
        const float label_w = g.text_width(ui::Font::Pixel, it.label);
        const float value_w = it.value ? g.text_width(ui::Font::Pixel, it.value()) + g.px(60) : 0.0f;
        note_pitch[i] = g.uses_game_font(kNoteFont, it.note) ? g.letter_height(kNoteFont) + g.px(3)
                                                             : g.line_height(kNoteFont) + g.px(2);
        // Whether the note goes beside the label in at most two lines no
        // wider than room.
        auto beside = [&](float room) {
            if (room < g.px(40)) return false;
            std::vector<std::string> lines = wrap_lines(g, kNoteFont, it.note, room, " ");
            if (lines.size() > 2) return false;
            for (const std::string& l : lines)
                if (g.text_width(kNoteFont, l) > room) return false;
            notes[i] = std::move(lines);
            note_room[i] = room;
            return true;
        };
        if (it.note.empty()) {
            wrapped[i] = it.value && label_w + value_w > column;
        } else if (beside(column - label_w - note_gap - value_w)) {
        } else if (it.value && beside(column - label_w - note_gap)) {
            wrapped[i] = true;
        } else {
            notes[i] = wrap_lines(g, kNoteFont, it.note, column - note_indent, " ");
            note_below[i] = true;
            note_room[i] = column - note_indent;
            wrapped[i] = it.value && label_w + value_w > column;
        }
        const float block = float(notes[i].size()) * note_pitch[i];
        notes_h[i] = note_below[i] ? block : std::max(0.0f, block - label_h);
        row_hs[i] = row_h + notes_h[i] + (wrapped[i] ? row_h : 0.0f);
        rows_h += row_hs[i];
    }
    g.cap_small_game_scale(0);

    // The hint along the foot: on one line at the largest scale it fits, or
    // else on two, its groups ("Enter rebind") kept whole. Room is left for
    // the marker that says more rows are below.
    const float marker_w = g.px(48);
    const char* hint = page_ == Page::Keys || page_ == Page::StateKeys
                           ? "Up/Down choose  Enter rebind  Esc back"
                       : page_ == Page::Mods ? "Up/Down choose  Left/Right on/off  Enter details"
                       : page_ == Page::Tour ? "Up/Down choose  Enter select  Esc back"
                       : page_ == Page::Music ? "Up/Down choose  Enter play  Esc back"
                                             : "Up/Down choose  Left/Right change  Esc back";
    const float hint_room = column - marker_w - g.px(12);
    int hint_scale = g.small_game_scale();
    for (;; --hint_scale) {
        g.cap_small_game_scale(hint_scale);
        if (g.text_width(kHintFont, hint) <= hint_room || hint_scale <= 1) break;
    }
    std::vector<std::string> hint_lines;
    if (g.text_width(kHintFont, hint) <= hint_room) {
        hint_lines = {hint};
    } else {
        // Two lines, at the largest scale whose lines all fit.
        for (hint_scale = g.small_game_scale(); hint_scale >= 1; --hint_scale) {
            g.cap_small_game_scale(hint_scale);
            hint_lines = wrap_lines(g, kHintFont, hint, hint_room, "  ");
            bool fits = true;
            for (const std::string& l : hint_lines) fits = fits && g.text_width(kHintFont, l) <= hint_room;
            if (fits || hint_scale == 1) break;
        }
    }
    const float hint_line_h = g.letter_height(kHintFont) + g.px(4);
    const float hint_h = float(hint_lines.size()) * hint_line_h;
    g.cap_small_game_scale(0);

    // A pack's page (issue #42): its description under the heading, wrapped
    // to the panel beside its preview image, in at most a third of the
    // screen.
    const float info_line_h = g.line_height(ui::Font::Small) + g.px(4);
    std::vector<std::string> info;
    SDL_Texture* preview = nullptr;
    SDL_FRect preview_r{};
    float info_h = 0;
    float preview_w = 0, preview_h = 0;
    if (!info_lines_.empty()) {
        const std::vector<mod_packs::Pack>* list = packs();
        if (page_ == Page::ModInfo && hooks_.mod_preview && list && mod_index_ < list->size())
            preview = hooks_.mod_preview((*list)[mod_index_], &preview_w, &preview_h);
        const float pw = preview_w, ph = preview_h;
        const float max_info = std::max(info_line_h * 3, g.height() / 3);
        float text_w = column;
        if (preview && pw > 0 && ph > 0) {
            const float k = std::min({column * 0.4f / pw, max_info / ph, g.px(160) / ph});
            preview_r = {x + column - pw * k, 0, pw * k, ph * k};
            text_w = column - preview_r.w - g.px(14);
        }
        // Word wrap, by bytes at spaces: a word too long for a line keeps a
        // line to itself and is shortened when drawn.
        for (const std::string& para : info_lines_) {
            std::string line;
            size_t at = 0;
            while (at <= para.size()) {
                size_t sp = para.find(' ', at);
                if (sp == std::string::npos) sp = para.size();
                const std::string word = para.substr(at, sp - at);
                const std::string tried = line.empty() ? word : line + " " + word;
                if (!line.empty() && g.text_width(ui::Font::Small, tried) > text_w) {
                    info.push_back(line);
                    line = word;
                } else {
                    line = tried;
                }
                at = sp + 1;
            }
            info.push_back(line);
        }
        const size_t max_lines = size_t(std::max(1.0f, max_info / info_line_h));
        if (info.size() > max_lines) {
            info.resize(max_lines);
            info.back() += " ...";
        }
        info_h = std::max(float(info.size()) * info_line_h, preview_r.h) + g.px(12);
    }

    // A list longer than the screen (mod packs) shows a window of it that
    // follows the selection, with a marker above and below where there is
    // more; a tap on a marker steps the selection that way.
    const float rows_room = g.height() - g.px(28) - g.px(16) - g.px(30) - head_h - info_h - g.px(12) - hint_h;
    // A row is never taller than that room: a note wrapped below its label
    // to more lines than it leaves keeps as many as fit, the last one
    // shortened.
    for (size_t i = 0; i < items_.size(); ++i) {
        std::vector<std::string>& lines = notes[i];
        if (!note_below[i]) continue;
        const float spare = rows_room - row_h - (wrapped[i] ? row_h : 0.0f);
        const size_t keep = size_t(std::max(1.0f, std::floor(spare / note_pitch[i])));
        if (lines.size() <= keep) continue;
        lines.resize(keep);
        lines.back() += " ...";
        rows_h -= row_hs[i];
        notes_h[i] = float(keep) * note_pitch[i];
        row_hs[i] = row_h + notes_h[i] + (wrapped[i] ? row_h : 0.0f);
        rows_h += row_hs[i];
    }
    size_t first = 0, last = items_.size();  // the rows drawn: [first, last)
    if (rows_h > rows_room && !items_.empty()) {
        auto h_of = [&](size_t i) { return row_hs[i]; };
        const size_t sel = size_t(std::clamp(selected_, 0, int(items_.size()) - 1));
        first = std::min(size_t(std::max(scroll_, 0)), sel);
        float used = 0;
        for (size_t i = first; i <= sel; ++i) used += h_of(i);
        while (used > rows_room && first < sel) used -= h_of(first++);
        last = sel + 1;
        while (last < items_.size() && used + h_of(last) <= rows_room) used += h_of(last++);
        scroll_ = int(first);
        rows_h = used;
    }
    const float body = head_h + info_h + rows_h + g.px(12) + hint_h;
    const float total = body + g.px(30);
    float y = std::max(g.px(14), (g.height() - total) * 0.5f) + g.px(16);
    const float panel_top = y - g.px(16);

    const SDL_FRect panel{x - pad, panel_top, column + pad * 2, total};
    // The awards' colours (issue #3): near-black purple, edged in magenta,
    // over the dimmed title -- no zone's picture inside it, which made two
    // pictures one over the other.
    g.panel(panel, award_art::color::ink.alpha(235), award_art::color::magenta, g.px(4), g.px(3));
    if (show_keys) draw_music_keys(g, {panel.x + panel.w + keys_gap, panel.y, keys_w, panel.h}, *keys);

    // The page's name on the AWARDS title's slanted banner (issue #3), so
    // every page reached from the title screen wears the same header.
    {
        const float lean = (g.line_height(ui::Font::PixelBig) + g.px(18)) * 0.45f;
        const float hx = std::max(g.px(2), x - lean * 0.5f - g.px(6));
        award_art::heading(g, hx, y - g.px(8), ui::Font::PixelBig, pack_heading,
                           column + (x - hx) - (first > 0 ? g.px(56) : 0.0f));
    }
    // More rows above or below the window: an arrow on a small banner, as on
    // the awards' pages, at the heading's right and at the hint's.
    const float marker_edge = std::max(2.0f, std::round(g.px(3)));
    auto marker = [&](float my, float mh, bool up) {
        const SDL_FRect m{x + column - marker_w, my, marker_w, mh};
        award_art::banner(g, m, mh * 0.3f, award_art::color::magenta, award_art::color::ink, marker_edge);
        award_art::arrowhead(g, m.x + marker_w * 0.5f, m.y + mh * 0.5f, mh * 0.3f, up, award_art::color::gold,
                             marker_edge);
        hits_.push_back({{m.x - g.px(4), m.y - g.px(6), m.w + g.px(8), m.h + g.px(12)}, up ? kScrollUp : kScrollDown});
    };
    if (first > 0) marker(y, std::min(head_h - g.px(10), g.px(30)), true);
    y += head_h;

    if (!info.empty()) {
        if (preview) {
            // Sized to the picture's own shape, so "cover" draws all of it.
            preview_r.y = y;
            g.image_cover(preview, preview_w, preview_h, preview_r);
        }
        float iy = y;
        for (const std::string& line : info) {
            g.text_fit(ui::Font::Small, x, iy, preview ? column - preview_r.w - g.px(14) : column, line,
                       ui::theme::text_dim);
            iy += info_line_h;
        }
        y += info_h;
    }

    y += extra * 0.5f;  // the rows' extra room, half above the letters
    for (size_t i = first; i < last; ++i) {
        const bool sel = int(i) == selected_;
        const Item& it = items_[i];
        if (sel) {
            // The cursor is a spinning ring, as on the title screen.
            const float rr = g.line_height(ui::Font::Pixel) * 0.36f;
            award_art::ring(g, x - g.px(10) - rr, y + g.line_height(ui::Font::Pixel) * 0.5f, rr, anim_ * 0.12f);
        }
        const float label_w = g.text_fit(ui::Font::Pixel, x, y, column, it.label,
                                     sel ? ui::theme::text : ui::theme::text_dim);
        if (!it.note.empty()) {
            // Smaller and dimmer than the label, on the same middle line, so
            // it reads as a caption rather than as a second entry; or, when
            // it does not fit there, on lines of its own just below.
            g.cap_small_game_scale(note_scale);
            const float block = float(notes[i].size()) * note_pitch[i] - g.px(3);
            float ny = note_below[i] ? y + label_h + g.px(2) : y + std::max(0.0f, (label_h - block) * 0.5f);
            const float nx = note_below[i] ? x + note_indent : x + label_w + note_gap;
            for (const std::string& line : notes[i]) {
                g.text_fit(kNoteFont, nx, ny, note_room[i], line, ui::theme::text_faint);
                ny += note_pitch[i];
            }
            g.cap_small_game_scale(0);
        }
        const float this_h = row_hs[i];
        Hit hit{{x - g.px(24), y - g.px(4) - extra * 0.5f, column + g.px(48), this_h}, int(i)};
        if (it.value) {
            const std::string v = it.value();
            const float vw = g.text_width(ui::Font::Pixel, v);
            // Wrapped values sit on the next line, indented, and are shortened
            // if even a whole line cannot hold them.
            const float vy = wrapped[i] ? y + row_h + notes_h[i] : y;
            const float vx = wrapped[i] ? x + g.px(16) : x + column - vw;
            const float room = wrapped[i] ? column - g.px(46) : column;
            g.text_fit(ui::Font::Pixel, vx, vy, room, v,
                       sel ? award_art::color::magenta : ui::theme::text_dim);
            // Arrows only where left/right actually does something: on the
            // key page the value changes by capturing a press instead.
            if (sel && !it.pressed && !it.read_only) {
                const float aw = wrapped[i] ? std::min(vw, room) : vw;
                const float ax = wrapped[i] ? vx : x + column - vw;
                g.text(ui::Font::Pixel, ax - g.px(22), vy, "<", award_art::color::magenta);
                g.text(ui::Font::Pixel, ax + aw + g.px(10), vy, ">", award_art::color::magenta);
            }
            // The "<" arrow's area, padded to a finger's width. It is taken
            // from where the arrow is drawn when the row is selected, so it
            // is right for the second tap, the one that changes the value.
            if (!it.pressed && !it.read_only) {
                const float ax = wrapped[i] ? vx : x + column - vw;
                hit.back_x = ax - g.px(40);
                hit.back_w = g.px(40);
            }
        }
        hits_.push_back(hit);
        y += this_h;
    }

    y -= extra * 0.5f;
    g.cap_small_game_scale(hint_scale);
    for (size_t l = 0; l < hint_lines.size(); ++l)
        g.text_fit(kHintFont, x, y + g.px(8) + float(l) * hint_line_h, hint_room, hint_lines[l],
                   ui::theme::text_faint);
    g.cap_small_game_scale(0);
    if (last < items_.size()) marker(y + g.px(6), std::max(hint_h, g.px(22)), false);
}

// Issue #102: the keyboards of the game's own SOUND TEST, beside MUSIC
// PLAYER's list. A row for each FM channel and each PSG tone, the key being
// played lit (FM red, PSG green, brighter as it is louder), a level bar at
// the row's end, and a pad for each PWM sample, lit when struck and fading,
// in its voice's colour. Seven octaves, C1 to B7, which every song keeps to.
void Menu::draw_music_keys(ui::Ui& g, const SDL_FRect& area, const jukebox::Keys& k) {
    namespace col = award_art::color;
    constexpr int kLow = 24, kOctaves = 7, kWhite = kOctaves * 7;
    const float m = g.px(14);
    const float label_w = g.text_width(ui::Font::Pixel, "PSG3") + g.px(10);
    const float meter_w = g.px(10);
    const float pads_h = g.px(46);
    // As tall as its rows, centred beside the list.
    const float row_h = std::min(g.px(36), (area.h - 2 * m - pads_h - g.px(10)) / 9.0f);
    const float content_h = 2 * m + row_h * 9.0f + g.px(6) + pads_h;
    const SDL_FRect r{area.x, area.y + (area.h - content_h) * 0.5f, area.w, content_h};
    g.panel(r, col::ink.alpha(235), col::magenta, g.px(4), g.px(3));
    const float kx = r.x + m + label_w;
    const float kw = r.w - 2 * m - label_w - meter_w - g.px(8);
    const float rows_top = r.y + m;
    const float white_w = kw / float(kWhite);
    const ui::Color white{214, 210, 228}, black{24, 18, 40};
    static const int kWhiteOf[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};  // white key index in the octave
    auto mix = [](ui::Color a, ui::Color b, float t) {
        auto f = [t](uint8_t x, uint8_t y) { return uint8_t(float(x) + (float(y) - float(x)) * t); };
        return ui::Color{f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
    };
    for (int row = 0; row < 9; ++row) {
        const bool fm = row < 6;
        const jukebox::Keys::Key key = fm ? k.fm[row] : k.psg[row - 6];
        const ui::Color lit = fm ? ui::Color{236, 40, 40} : ui::Color{60, 220, 90};
        const float y = rows_top + row_h * float(row);
        const float h = row_h - g.px(4);
        const std::string name = fm ? "FM" + std::to_string(row + 1) : "PSG" + std::to_string(row - 5);
        g.text(ui::Font::Pixel, r.x + m, y + (h - g.line_height(ui::Font::Pixel)) * 0.5f, name, col::gold);
        const int note = key.note - kLow;
        const bool on = key.note >= 0 && note >= 0 && note < kOctaves * 12;
        const ui::Color hot = mix(white, lit, 0.45f + 0.55f * key.level);
        for (int w = 0; w < kWhite; ++w) {
            const bool this_key = on && kWhiteOf[note % 12] >= 0 && note / 12 * 7 + kWhiteOf[note % 12] == w;
            g.rect({kx + white_w * float(w), y, std::max(1.0f, white_w - g.px(1)), h}, this_key ? hot : white);
        }
        for (int o = 0; o < kOctaves; ++o)
            for (int s = 0; s < 12; ++s) {
                if (kWhiteOf[s] >= 0) continue;
                const bool this_key = on && note == o * 12 + s;
                const float bx = kx + white_w * float(o * 7 + kWhiteOf[s - 1] + 1) - white_w * 0.3f;
                g.rect({bx, y, white_w * 0.6f, h * 0.6f}, this_key ? hot : black);
            }
        // The channel's level.
        const float mx = kx + kw + g.px(8);
        g.rect({mx, y, meter_w, h}, col::night);
        const float lh = h * (on ? key.level : 0.0f);
        g.rect({mx, y + h - lh, meter_w, lh}, lit);
    }
    // PWM: a pad for each sample, two staggered rows.
    const float py = rows_top + row_h * 9.0f + g.px(6);
    g.text(ui::Font::Pixel, r.x + m, py + (pads_h - g.line_height(ui::Font::Pixel)) * 0.5f, "PWM", col::gold);
    static const ui::Color kVoice[4] = {{255, 210, 40}, {236, 40, 40}, {200, 60, 230}, {60, 220, 90}};
    constexpr int kPads = jukebox::Keys::kPwmSamples / 2;
    const float pw = std::min(kw / (float(kPads) + 0.5f), pads_h * 0.6f);
    for (int i = 0; i < jukebox::Keys::kPwmSamples; ++i) {
        const int rr = i / kPads, c = i % kPads;
        const float cx = kx + pw * (float(c) + 0.5f + 0.5f * float(rr));
        const float cy = py + pads_h * (rr ? 0.72f : 0.28f);
        const float t = float(k.pwm[i]) / 255.0f;
        const ui::Color fill = t > 0 ? mix(white, kVoice[k.pwm_voice[i] & 3], 0.3f + 0.7f * t) : white;
        const float rx = pw * 0.48f, ry = pads_h * 0.24f;
        const SDL_FPoint hex[6] = {{cx - rx, cy}, {cx - rx * 0.5f, cy - ry}, {cx + rx * 0.5f, cy - ry},
                                   {cx + rx, cy}, {cx + rx * 0.5f, cy + ry}, {cx - rx * 0.5f, cy + ry}};
        g.poly(hex, 6, fill);
    }
}

// TIME ATTACK and LEVEL SELECT (issue #53): the zone showcase. A landscape
// window has the stage's picture on the left, about three fifths of the
// width, with the place's name over its foot between arrows and the rows of
// levels and times of day under it; the cards on the right. A portrait one
// (or one too narrow for both) stacks the same pieces in one column. A
// column taller than the window scrolls to keep the selected entry in view,
// as the long lists do. Everything is measured in the menu's letters, so
// MENU SIZE grows all of it.
void Menu::draw_showcase(ui::Ui& g) {
    const Showcase& s = sc_;
    if (!s.place || !s.level || !s.time || !s.player || !s.combi || !s.two_players) return;
    using ui::Font;
    const float W = g.width(), H = g.height();
    const int zoom = g.zoom();
    const float M = std::clamp(W * 0.03f, g.px(6), g.px(20));
    const float lh_s = g.line_height(Font::Small);
    const float lh_p = g.line_height(Font::Pixel);
    const float lh_b = g.line_height(Font::PixelBig);
    const ui::Color acc = accent();
    const ui::Color yellow = ui::theme::highlight;
    const float bob = std::sin(anim_ * 3.0f) * g.px(2);

    // The whole window: the zone's picture under a heavy tint, or plain.
    fill(g, {0, 0, W, H}, ui::theme::background.alpha(238), 222);

    // --- Header: the page's name, and BACK. -------------------------------
    const float head_h = lh_b + g.px(14);
    const float head_y = std::max(g.px(4), M * 0.6f);
    const std::string back_label = "< BACK";
    const float back_w = g.text_width(Font::Pixel, back_label) + g.px(28);
    const float back_h = std::min(head_h, lh_p + g.px(14) + g.px(2.0f * float(zoom)));
    const SDL_FRect back_r{W - M - back_w, head_y + (head_h - back_h) * 0.5f, back_w, back_h};
    const char* title = s.timed ? "TIME ATTACK" : s.tour ? "ZONE TOUR" : "LEVEL SELECT";
    // The large letters, or the smaller ones on a narrow window at a larger
    // MENU SIZE rather than cut short.
    // (The banner it is on takes its lean twice and some room besides.)
    const Font title_font =
        g.text_width(Font::PixelBig, title) + (lh_b + g.px(18)) * 0.9f + g.px(40) <= back_r.x - M - g.px(12)
            ? Font::PixelBig : Font::Pixel;
    // On the AWARDS title's banner (issue #3), as every page from the title
    // screen is.
    award_art::heading(g, M, head_y + (head_h - g.line_height(title_font) - g.px(18)) * 0.5f, title_font, title,
                       back_r.x - M - g.px(12));
    {
        const bool sel = selected_ == s.back_row;
        g.rect(back_r, sel ? acc.alpha(90) : ui::theme::background.alpha(160), g.px(4));
        g.outline(back_r, sel ? acc : ui::theme::outline_strong, g.px(4), sel ? g.px(3) : g.px(2));
        g.text(Font::Pixel, back_r.x + g.px(14), back_r.y + (back_r.h - lh_p) * 0.5f, back_label,
               sel ? ui::theme::text : ui::theme::text_dim);
        if (s.back_row >= 0) {
            const int row = s.back_row;
            hits_.push_back({back_r, row, 0, 0, [this, row] { items_[size_t(row)].act(0); }});
        }
    }

    // --- Hint along the foot. --------------------------------------------
    const float lh_hint = g.line_height(kHintFont);
    const float hint_h = lh_hint + g.px(10);
    // As much of it as the width takes, whole phrases only.
    const char* hint = "Up/Down choose  Left/Right change  Enter start  Esc back";
    for (const char* shorter : {"Up/Down choose  Left/Right change  Esc back", "Up/Down choose  Left/Right change"})
        if (g.text_width(kHintFont, hint) > W - 2 * M) hint = shorter;
    g.text_fit(kHintFont, M, H - hint_h + (hint_h - lh_hint) * 0.5f - g.px(2), W - 2 * M, hint, faint());

    const float body_top = head_y + head_h + g.px(10);
    const float body_bottom = H - hint_h - g.px(2);
    const float body_h = std::max(g.px(40), body_bottom - body_top);
    const float body_w = W - 2 * M;

    // --- Measurements. ---------------------------------------------------
    const float gap = g.px(10);
    const float rp = g.px(8);                 // inside a row or card
    const float mark = g.px(22);              // the bobbing marker's room
    const float chip_h = lh_p + g.px(12) + g.px(3.0f * float(zoom));
    const float chip_pad = g.px(11);
    const float chip_gap = g.px(7);
    const bool special = !s.timed && *s.place == level_select::kSpecialStage;
    const std::string act_caption = special ? "STAGE" : "ACT";
    float cap_w = 0;
    for (const char* c : {"STAGE", "ACT", "TIME", "GHOST", "PLAYERS"}) cap_w = std::max(cap_w, g.text_width(Font::Pixel, c));
    cap_w += g.px(12);
    const float aw = g.text_width(Font::Pixel, "<");

    // The choices of each row of chips.
    struct Choices {
        int row = -1;
        std::string caption;
        std::vector<std::string> labels;
        std::vector<std::function<void()>> set;
        int current = -1;
    };
    // ZONE TOUR's act and time of day are the road's: shown, not picked.
    std::vector<int> levels = s.tour ? std::vector<int>{} : showcase_levels();
    Choices act{s.level_row, act_caption, {}, {}, -1};
    if (s.tour) {
        const zone_tour::Stop& at = zone_tour::kStops[std::clamp(tour_draft_.stop, 0, zone_tour::kStopCount - 1)];
        for (int i = 1; i <= at.acts; ++i) act.labels.push_back(std::to_string(i));
        act.current = at.act - 1;
    }
    for (size_t i = 0; i < levels.size(); ++i) {
        const int l = levels[i];
        act.labels.push_back(showcase_level_label(l));
        int* level = s.level;
        act.set.push_back([level, l] { *level = l; });
        if (l == *s.level) act.current = int(i);
    }
    Choices times{s.time_row, "TIME", {}, {}, (*s.time >> 1) & 3};
    for (int i = 0; i < stage_select::kTimeCount; ++i) {
        times.labels.push_back(stage_select::kTimes[i]);
        int* t = s.time;
        if (!s.tour) times.set.push_back([t, i] { *t = i * 2; });
    }
    Choices players{s.players_row, "PLAYERS", {"1 PLAYER", "2 PLAYERS"}, {}, *s.two_players ? 1 : 0};
    {
        bool* two = s.two_players;
        players.set = {[two] { *two = false; }, [two] { *two = true; }};
    }
    Choices ghosts{s.ghost_row, "GHOST", {}, {}, s.ghost ? *s.ghost : 0};
    if (s.ghost)
        for (int i = 0; i < 3; ++i) {
            ghosts.labels.push_back(ghost::mode_name(ghost::Mode(i)));
            int* gh = s.ghost;
            ghosts.set.push_back([gh, i] { *gh = i; });
        }

    // A row of chips laid out in `width`: the caption on the left, or above
    // the chips when there is no room beside them, and the chips flowing onto
    // further lines when one is not enough.
    struct ChipRow {
        bool caption_above = false;
        float h = 0;
        std::vector<SDL_FRect> chips;  // relative to the row
    };
    auto chip_w = [&](const std::string& label) { return g.text_width(Font::Pixel, label) + chip_pad * 2; };
    auto flow_chips = [&](const Choices& c, float width, bool above, int* lines) {
        ChipRow r;
        r.caption_above = above;
        const float x0 = above ? rp + mark : rp + mark + cap_w;
        const float y0 = above ? rp + lh_p + g.px(6) : rp;
        const float room = std::max(g.px(20), width - x0 - rp);
        float x = 0, y = 0;
        *lines = 1;
        for (const auto& l : c.labels) {
            const float w = std::min(chip_w(l), room);
            if (x > 0 && x + w > room) {
                x = 0;
                y += chip_h + chip_gap;
                ++*lines;
            }
            r.chips.push_back({x0 + x, y0 + y, w, chip_h});
            x += w + chip_gap;
        }
        r.h = y0 + y + chip_h + rp;
        return r;
    };
    auto layout_chips = [&](const Choices& c, float width) {
        int beside = 0, above = 0;
        ChipRow r = flow_chips(c, width, false, &beside);
        if (beside == 1) return r;
        ChipRow a = flow_chips(c, width, true, &above);
        return above < beside || chip_w(c.labels.empty() ? std::string() : c.labels[0]) > width - rp * 2 - mark - cap_w
                   ? a : r;
    };

    // The cards' size: the sprite's box and the room for the longest name.
    std::vector<std::string> names = characters_;
    if (names.size() != size_t(stage_select::kCharacterCount))
        names.assign(std::begin(stage_select::kCharacters), std::end(stage_select::kCharacters));
    float name_w = 0;
    for (int i = 0; i < stage_select::kCharacterCount; ++i)
        if (!stage_select::is_placeholder_name(names[size_t(i)]))
            name_w = std::max(name_w, g.text_width(Font::Pixel, names[size_t(i)]));
    // The sprites: every character's, so that one scale suits them all and
    // switching keeps them in proportion. The box is about twice the
    // tallest at NORMAL on a 720-line window.
    float sprite_w = 0, sprite_h = 0;
    if (hooks_.character_sprite)
        for (int i = 0; i < stage_select::kCharacterCount; ++i) {
            float w = 0, h = 0;
            if (hooks_.character_sprite(i, &w, &h)) {
                sprite_w = std::max(sprite_w, w);
                sprite_h = std::max(sprite_h, h);
            }
        }
    if (sprite_h <= 0) { sprite_w = 34; sprite_h = 55; }
    float sprite_box = std::max(g.px(120), lh_p * 2 + g.px(18)) + g.px(6.0f * float(zoom));
    const float least_box = lh_p * 2 + g.px(18);
    const float full_box = sprite_box;
    float card_h = sprite_box + rp * 2;
    const float card_need = mark + sprite_box + g.px(12) + aw + g.px(12) + name_w + g.px(12) + aw + rp * 2;
    // Standing up: the sprite between the caption and the name, for two
    // cards side by side in one column.
    const float vcard_h = rp + lh_p + g.px(6) + sprite_box + g.px(6) + lh_p + rp;
    const float vcard_need = std::max(rp * 2 + mark + name_w + (aw + g.px(12)) * 2, sprite_box + rp * 2);
    const float records_h = s.timed ? 0.0f : rp * 2 + lh_p + g.px(4) + lh_s;
    const float start_h = lh_b + g.px(22) + g.px(4.0f * float(zoom));
    const float pic_aspect = 320.0f / 224.0f;  // the stage pictures are 4:3, 320x224
    // The place's name over the picture: in the large letters, unless they would
    // cover too much of it (a phone's narrow picture at a larger MENU SIZE).
    auto name_font = [&](const SDL_FRect& pic, const std::string& name) {
        const bool fits = g.text_width(Font::PixelBig, name) <= pic.w - g.px(28) - (aw + g.px(14)) * 2;
        return fits && lh_b + g.px(14) <= pic.h * 0.2f ? Font::PixelBig : Font::Pixel;
    };

    // The picture's size for a width and the height it may take: as large
    // as fits, and at a whole multiple of its pixels when that is close.
    auto picture_size = [&](float max_w, float max_h) {
        float w = std::max(g.px(80), max_w), h = w / pic_aspect;
        if (h > max_h) { h = std::max(g.px(56), max_h); w = h * pic_aspect; }
        const float k = w / 320.0f;
        const float whole = std::floor(k);
        if (whole >= 1.0f && whole / k >= 0.85f) { w = 320.0f * whole; h = 224.0f * whole; }
        return SDL_FRect{0, 0, std::round(w), std::round(h)};
    };

    // --- Where everything goes. -----------------------------------------
    // Each piece in its column's own coordinates (y from the column's top);
    // the columns scroll on their own when taller than the window.
    const std::string place_name = s.tour ? zone_tour::zone_name(*s.place) : stage_select::kPlaces[std::clamp(*s.place, 0, stage_select::kPlaceCount - 1)].name;
    bool band_below = false;
    Font below_font = Font::Pixel;
    SDL_FRect pic_box{};
    enum Piece { kPicture, kAct, kTime, kPlayer, kCombi, kRecords, kGhost, kPlayers, kStart, kPieces };
    SDL_FRect at[kPieces] = {};
    int col_of[kPieces] = {};
    SDL_FRect view[2] = {};
    float content_h[2] = {0, 0};
    int columns = 1;
    ChipRow act_l, time_l, players_l, ghost_l;
    float ghost_top = 0;  // in the records card

    auto records_height = [&](float width) {
        if (!s.timed) return records_h;
        ghost_l = layout_chips(ghosts, width);
        ghost_top = rp + lh_p + g.px(6);
        return ghost_top + ghost_l.h;
    };

    const float gutter = g.px(20);
    float right_need = std::max(card_need, rp * 2 + mark + cap_w + chip_w("1 PLAYER") + chip_gap + chip_w("2 PLAYERS"));
    float right_w = std::clamp(body_w * 0.38f, std::min(right_need, body_w * 0.5f), body_w * 0.5f);
    bool landscape = W > H * 1.05f && body_w - gutter - right_w >= body_w * 0.42f;
    if (landscape) {
        columns = 2;
        float left_w = body_w - gutter - right_w;
        // The rows under the picture, at the picture's width, which the
        // height may make narrower than the column.
        act_l = layout_chips(act, left_w);
        time_l = layout_chips(times, left_w);
        float rows_h = act_l.h + time_l.h + gap * 2;
        SDL_FRect pic = picture_size(left_w, body_h - rows_h);
        if (pic.h < body_h * 0.4f) pic = picture_size(left_w, body_h * 0.4f);
        // The rows as wide as the picture, unless that would fold them.
        float lw = std::max(pic.w, std::min(left_w, g.px(240)));
        const ChipRow act_n = layout_chips(act, lw), time_n = layout_chips(times, lw);
        if (act_n.h + time_n.h > act_l.h + time_l.h + 0.5f) {
            lw = left_w;
        } else {
            act_l = act_n;
            time_l = time_n;
        }
        rows_h = act_l.h + time_l.h + gap * 2;
        // The right column takes what the picture leaves, within reason, and
        // the two are centred across the window together.
        right_w = std::min(body_w - lw - gutter, std::max(right_need * 1.15f, body_w * 0.36f));
        const float total_w = lw + gutter + right_w;
        const float x0 = M + std::max(0.0f, (body_w - total_w) * 0.5f);
        pic_box = pic;
        if (g.text_width(Font::PixelBig, place_name) > pic.w - g.px(28) - (aw + g.px(14)) * 2) {
            // The name under the picture (see the column below).
            band_below = true;
            below_font = g.text_width(Font::PixelBig, place_name) <= lw - g.px(28) - (aw + g.px(14)) * 2
                             ? Font::PixelBig : Font::Pixel;
            at[kPicture] = {0, 0, lw, pic.h + g.px(6) + g.line_height(below_font) + g.px(14)};
        } else {
            at[kPicture] = {0, 0, pic.w, pic.h};
        }
        at[kAct] = {0, at[kPicture].h + gap, lw, act_l.h};
        at[kTime] = {0, at[kAct].y + act_l.h + gap, lw, time_l.h};
        content_h[0] = at[kTime].y + time_l.h;
        float y = 0;
        players_l = layout_chips(players, right_w);
        // The cards give up some of their height on a short window, down to
        // two lines of letters, so that the column fits if it can.
        {
            const float rest = records_height(right_w) + players_l.h + start_h + gap * 4;
            const float fit = (std::max(body_h, content_h[0]) - rest) * 0.5f - rp * 2;
            sprite_box = std::clamp(fit, least_box, sprite_box);
            card_h = sprite_box + rp * 2;
        }
        for (Piece p : {kPlayer, kCombi}) {
            at[p] = {0, y, right_w, card_h};
            y += card_h + gap;
        }
        const float rh = records_height(right_w);
        at[kRecords] = {0, y, right_w, rh};
        y += rh + gap;
        at[kPlayers] = {0, y, right_w, players_l.h};
        y += players_l.h + gap;
        at[kStart] = {0, y, right_w, start_h};
        content_h[1] = y + start_h;
        // START at the foot of the picture's rows when the right column is
        // the shorter, so the two columns end together.
        if (content_h[1] < content_h[0]) {
            at[kStart].y += content_h[0] - content_h[1];
            content_h[1] = content_h[0];
        }
        for (Piece p : {kPlayer, kCombi, kRecords, kPlayers, kStart}) col_of[p] = 1;
        const float tall = std::max(content_h[0], content_h[1]);
        const float top = tall < body_h ? body_top + (body_h - tall) * 0.5f : body_top;
        view[0] = {x0, top, lw, std::min(body_h, body_bottom - top)};
        view[1] = {x0 + lw + gutter, top, right_w, std::min(body_h, body_bottom - top)};
        // A larger MENU SIZE on a short window leaves the picture's column no
        // room: one column then, which scrolls, with a picture worth seeing.
        if (content_h[0] > body_h + 0.5f) landscape = false;
    }
    if (!landscape) {
        columns = 1;
        band_below = false;
        for (int& c : col_of) c = 0;
        sprite_box = full_box;
        card_h = sprite_box + rp * 2;
        // One column, as wide as a phone allows and no wider than reads well.
        const float cw = std::min(body_w, std::max(g.px(420), body_w * 0.7f));
        act_l = layout_chips(act, cw);
        time_l = layout_chips(times, cw);
        players_l = layout_chips(players, cw);
        // On a short, wide window the picture may take most of the height: the
        // column scrolls anyway.
        const SDL_FRect pic = picture_size(cw, W > H ? body_h * 0.8f : std::max(body_h * 0.45f, g.px(120)));
        float y = 0;
        pic_box = pic;
        // A name too long to go over the picture goes under it instead.
        if (g.text_width(Font::PixelBig, place_name) > pic.w - g.px(28) - (aw + g.px(14)) * 2) {
            band_below = true;
            below_font = g.text_width(Font::PixelBig, place_name) <= cw - g.px(28) - (aw + g.px(14)) * 2
                             ? Font::PixelBig : Font::Pixel;
            at[kPicture] = {0, y, cw, pic.h + g.px(6) + g.line_height(below_font) + g.px(14)};
        } else {
            at[kPicture] = {(cw - pic.w) * 0.5f, y, pic.w, pic.h};
        }
        y += at[kPicture].h + gap;
        at[kAct] = {0, y, cw, act_l.h};
        y += act_l.h + gap;
        at[kTime] = {0, y, cw, time_l.h};
        y += time_l.h + gap;
        // The two cards side by side when they fit, standing up if they
        // must, else one above the other.
        if (cw >= card_need * 2 + gap || cw >= vcard_need * 2 + gap) {
            const float half = (cw - gap) * 0.5f;
            const float h = cw >= card_need * 2 + gap ? card_h : vcard_h;
            at[kPlayer] = {0, y, half, h};
            at[kCombi] = {half + gap, y, half, h};
            y += h + gap;
        } else {
            at[kPlayer] = {0, y, cw, card_h};
            y += card_h + gap;
            at[kCombi] = {0, y, cw, card_h};
            y += card_h + gap;
        }
        const float rh = records_height(cw);
        at[kRecords] = {0, y, cw, rh};
        y += rh + gap;
        at[kPlayers] = {0, y, cw, players_l.h};
        y += players_l.h + gap;
        at[kStart] = {0, y, cw, start_h};
        content_h[0] = y + start_h;
        const float top = content_h[0] < body_h ? body_top + (body_h - content_h[0]) * 0.5f : body_top;
        view[0] = {M + (body_w - cw) * 0.5f, top, cw, std::min(body_h, body_bottom - top)};
    }
    if (s.timed) {
        at[kGhost] = {at[kRecords].x, at[kRecords].y + ghost_top, at[kRecords].w, ghost_l.h};
        col_of[kGhost] = col_of[kRecords];
    }

    // The selected entry's piece, kept in view.
    auto piece_of_row = [&](int row) -> int {
        if (row < 0) return -1;
        if (row == s.place_row) return kPicture;
        if (row == s.level_row) return kAct;
        if (row == s.time_row) return kTime;
        if (row == s.player_row) return kPlayer;
        if (row == s.combi_row) return kCombi;
        if (row == s.ghost_row) return kGhost;
        if (row == s.players_row) return kPlayers;
        if (row == s.start_row) return kStart;
        return -1;
    };
    for (int c = 0; c < columns; ++c) {
        const float most = std::max(0.0f, content_h[c] - view[c].h);
        float& sc = sc_scroll_[c];
        const int p = piece_of_row(selected_);
        if (p >= 0 && col_of[p] == c) {
            const float y0 = at[p].y - gap * 0.5f, y1 = at[p].y + at[p].h + gap * 0.5f;
            if (y0 < sc) sc = y0;
            if (y1 > sc + view[c].h) sc = y1 - view[c].h;
        }
        sc = std::clamp(sc, 0.0f, most);
        if (most <= 0) sc = 0;
    }
    // A piece on the screen.
    auto screen = [&](int p) {
        const int c = col_of[p];
        return SDL_FRect{view[c].x + at[p].x, view[c].y + at[p].y - sc_scroll_[c], at[p].w, at[p].h};
    };
    // Touch targets are only where they can be seen: cut to the column.
    int clip_col = 0;
    auto add_hit = [&](SDL_FRect r, int row, std::function<void()> tap = {}, float back_x = 0, float back_w = 0) {
        if (row < 0) return;
        const SDL_FRect v = view[clip_col];
        const float y0 = std::max(r.y, v.y), y1 = std::min(r.y + r.h, v.y + v.h);
        if (y1 - y0 < std::min(r.h, g.px(16)) * 0.6f) return;
        const float x0 = std::max(r.x, 0.0f), x1 = std::min(r.x + r.w, W);
        if (x1 <= x0) return;
        hits_.push_back({{x0, y0, x1 - x0, y1 - y0}, row, back_x, back_w, std::move(tap)});
    };
    auto step_tap = [this](int row, int step) {
        return std::function<void()>([this, row, step] {
            if (row >= 0 && items_[size_t(row)].act) items_[size_t(row)].act(step);
        });
    };

    // A frame for a row or a card: quiet, or in the accent when selected.
    auto frame = [&](const SDL_FRect& r, bool sel) {
        g.rect(r, ui::theme::background.alpha(sel ? 200 : 150), g.px(6));
        g.outline(r, sel ? acc : ui::theme::outline, g.px(6), sel ? g.px(3) : g.px(1.5f));
    };
    auto marker = [&](float x, float y, bool sel) {
        if (sel) g.text(Font::Pixel, x + bob, y, ">", acc);
    };
    // Text in the yellow of a choice: the game's letters tinted, or the
    // pixel face in that colour.
    auto yellow_text = [&](Font f, float x, float y, float w, const std::string& t) {
        g.tint_game_font(true);
        const float drawn = g.text_fit(f, x, y, w, t, yellow);
        g.tint_game_font(false);
        return drawn;
    };
    auto draw_chips = [&](const SDL_FRect& r, const Choices& c, const ChipRow& l, bool sel) {
        frame(r, sel);
        const float cy = r.y + (l.caption_above ? rp : rp + (chip_h - lh_p) * 0.5f);
        marker(r.x + rp - g.px(2), cy, sel);
        g.text_fit(Font::Pixel, r.x + rp + mark, cy, r.w - rp * 2 - mark, c.caption,
                   sel ? ui::theme::text : ui::theme::text_dim);
        for (size_t i = 0; i < l.chips.size(); ++i) {
            const SDL_FRect cr{r.x + l.chips[i].x, r.y + l.chips[i].y, l.chips[i].w, l.chips[i].h};
            const bool cur = int(i) == c.current;
            if (cur) {
                g.rect(cr, yellow.alpha(sel ? 70 : 46), g.px(4));
                g.outline(cr, yellow.alpha(sel ? 255 : 200), g.px(4), g.px(2));
            } else {
                g.rect(cr, ui::theme::surface.alpha(170), g.px(4));
                g.outline(cr, ui::theme::outline, g.px(4), g.px(1));
            }
            const float tw = std::min(g.text_width(Font::Pixel, c.labels[i]), cr.w - chip_pad);
            const float tx = cr.x + (cr.w - tw) * 0.5f, ty = cr.y + (cr.h - lh_p) * 0.5f;
            if (cur) yellow_text(Font::Pixel, tx, ty, cr.w - chip_pad, c.labels[i]);
            else g.text_fit(Font::Pixel, tx, ty, cr.w - chip_pad, c.labels[i], ui::theme::text_faint);
            if (i < c.set.size()) add_hit(cr, c.row, c.set[i]);
        }
        // The row's caption and the space around the chips select it.
        add_hit(r, c.row);
    };
    // Hits are pushed in drawing order and the first that contains a tap
    // wins, so a chip goes before the row it lies on (draw_chips adds the
    // row last); the same for the arrows on the picture and the cards.
    auto draw_card = [&](const SDL_FRect& r, int row, const char* caption, int who, bool mirror) {
        const bool sel = selected_ == row;
        frame(r, sel);
        // Lying down (the sprite on the left) when the card is as tall as
        // one, else standing up (the sprite between the caption and name).
        const bool lying = r.h < vcard_h - 0.5f;
        const float bw = std::min(sprite_box, lying ? r.w * 0.4f : r.w - rp * 2);
        const SDL_FRect box = lying ? SDL_FRect{r.x + rp + mark, r.y + rp, bw, sprite_box}
                                    : SDL_FRect{r.x + (r.w - bw) * 0.5f, r.y + rp + lh_p + g.px(6), bw, sprite_box};
        // who < 0: PARTNER NONE (issue #55), an empty stand rather than a
        // character -- the box dimmed, a faint frame where one would stand.
        const bool none = who < 0;
        g.rect(box, none ? ui::theme::background.alpha(110) : ui::theme::surface.alpha(150), g.px(4));
        float tw = 0, th = 0;
        SDL_Texture* tex = !none && hooks_.character_sprite ? hooks_.character_sprite(who, &tw, &th) : nullptr;
        if (none) {
            const float in = g.px(10);
            g.outline({box.x + in, box.y + in, box.w - in * 2, box.h - in * 2}, ui::theme::outline, g.px(4),
                      g.px(1.5f));
            const float sw = g.text_width(Font::Pixel, "SOLO");
            g.text_fit(Font::Pixel, box.x + std::max(in, (box.w - sw) * 0.5f), box.y + (box.h - lh_p) * 0.5f,
                       box.w - in * 2, "SOLO", ui::theme::text_faint);
        } else if (tex && tw > 0 && th > 0) {
            // One whole multiple of their pixels for every character (from
            // the largest), standing on the box's floor.
            const float fit = std::min((box.w - g.px(8)) / sprite_w, (box.h - g.px(8)) / sprite_h);
            const float k = fit >= 1.0f ? std::floor(fit) : fit;
            const float w = tw * k, h = th * k;
            g.image(tex, {0, 0, tw, th},
                    {std::round(box.x + (box.w - w) * 0.5f), std::round(box.y + box.h - g.px(4) - h), w, h}, fit < 1.0f,
                    mirror);
        } else {
            g.text(Font::PixelBig, box.x + (box.w - g.text_width(Font::PixelBig, "?")) * 0.5f,
                   box.y + (box.h - lh_b) * 0.5f, "?", ui::theme::text_faint);
        }
        float tx, tr, ty, ny;
        if (lying) {
            tx = box.x + box.w + g.px(12);
            tr = r.x + r.w - rp;
            const float block = lh_p * 2 + g.px(8);
            ty = r.y + (r.h - block) * 0.5f;
            ny = ty + lh_p + g.px(8);
            marker(r.x + rp - g.px(2), r.y + (r.h - lh_p) * 0.5f, sel);
        } else {
            tx = r.x + rp + mark;
            tr = r.x + r.w - rp;
            ty = r.y + rp;
            ny = box.y + box.h + g.px(6);
            marker(r.x + rp - g.px(2), ty, sel);
        }
        g.text_fit(Font::Pixel, tx, ty, tr - tx, caption, sel ? ui::theme::text_dim : ui::theme::text_faint);
        const float lx = lying ? tx : r.x + rp;
        const std::string name = none ? std::string("NONE")
                                 : who < int(names.size()) ? names[size_t(who)] : std::string("?");
        g.text(Font::Pixel, lx, ny, "<", sel ? acc : ui::theme::text_faint);
        g.text(Font::Pixel, tr - aw, ny, ">", sel ? acc : ui::theme::text_faint);
        const float room = tr - aw - g.px(8) - (lx + aw + g.px(8));
        const float nw = std::min(g.text_width(Font::Pixel, name), room);
        g.text_fit(Font::Pixel, lx + aw + g.px(8) + (room - nw) * 0.5f, ny, room, name,
                   sel ? ui::theme::text : ui::theme::text_dim);
        // The arrows' targets: the name's line, a finger's height either side;
        // the rest of the card selects it.
        const float hw = std::max(g.px(40), aw + g.px(20));
        const float hy = std::max(r.y, ny - g.px(14));
        const float hh = std::min(r.y + r.h, ny + lh_p + g.px(14)) - hy;
        add_hit({lx - g.px(10), hy, hw, hh}, row, step_tap(row, -1));
        add_hit({tr - hw + g.px(10), hy, hw, hh}, row, step_tap(row, +1));
        add_hit(r, row);
    };

    // --- Drawing, a column at a time. -------------------------------------
    const stage_select::Request req = showcase_request();
    for (int c = 0; c < columns; ++c) {
        clip_col = c;
        const SDL_FRect v = view[c];
        // Room for the frames' outlines and the marker's bob either side.
        const SDL_FRect clip{v.x - g.px(6), v.y - g.px(4), v.w + g.px(12), v.h + g.px(8)};
        g.clip(&clip);
        const size_t first_hit = hits_.size();
        for (int p = 0; p < kPieces; ++p) {
            if (col_of[p] != c) continue;
            const SDL_FRect r = screen(p);
            if (r.y > v.y + v.h || r.y + r.h < v.y) continue;
            switch (p) {
            case kPicture: {
                const bool sel = selected_ == s.place_row;
                float tw = 0, th = 0;
                int state = kPictureNone;
                SDL_Texture* tex = hooks_.stage_picture ? hooks_.stage_picture(req, &tw, &th, &state) : nullptr;
                const bool exact = state == kPictureReady && tex;
                // The picture, and the band with the place's name: over its
                // foot, or under it at the column's width (band_below).
                const SDL_FRect pr = band_below ? SDL_FRect{std::round(r.x + (r.w - pic_box.w) * 0.5f), r.y, pic_box.w, pic_box.h} : r;
                const Font nf = band_below ? below_font : name_font(r, place_name);
                const float band_h = g.line_height(nf) + g.px(14);
                const std::string& name = place_name;
                const float o = sel ? g.px(3) : g.px(2);
                g.rect({pr.x - o, pr.y - o, pr.w + o * 2, pr.h + o * 2}, sel ? acc : ui::theme::outline_strong, g.px(3));
                if (tex && tw > 0 && th > 0) {
                    if (exact && std::fabs(tw / th - pic_aspect) < 0.01f) {
                        const float k = pr.w / tw;
                        g.image(tex, {0, 0, tw, th}, pr, std::fabs(k - std::round(k)) > 0.01f);
                    } else {
                        g.image_cover(tex, tw, th, pr);
                    }
                    if (!exact) g.rect(pr, ui::theme::background.alpha(120));
                } else {
                    // Nothing of the place yet (or none to be had): the menu's own
                    // zone, darkened, rather than an empty box.
                    g.rect(pr, ui::theme::surface);
                    if (backdrop_) {
                        g.image_cover(backdrop_, backdrop_w_, backdrop_h_, pr);
                        g.rect(pr, ui::theme::background.alpha(185));
                    }
                }
                if (state == kPictureMaking) {
                    // Being made: a word and a few dots that move, in the
                    // middle of the picture, until it is there.
                    const int dots = int(anim_ * 2.0f) % 4;
                    const std::string word = "LOADING" + std::string(size_t(dots), '.');
                    const float ww = g.text_width(Font::Pixel, "LOADING...");
                    g.text(Font::Pixel, pr.x + (pr.w - ww) * 0.5f, pr.y + ((band_below ? pr.h : pr.h - band_h) - lh_p) * 0.5f, word,
                           ui::theme::text_dim);
                }
                // The place's name over the picture's foot, between arrows.
                const SDL_FRect band = band_below ? SDL_FRect{r.x, pr.y + pr.h + g.px(6), r.w, band_h}
                                                  : SDL_FRect{r.x, r.y + r.h - band_h, r.w, band_h};
                if (band_below) {
                    g.rect(band, ui::theme::background.alpha(170), g.px(6));
                    g.outline(band, sel ? acc : ui::theme::outline, g.px(6), sel ? g.px(3) : g.px(1.5f));
                } else {
                    g.rect({band.x, band.y - g.px(10), band.w, g.px(10)}, ui::theme::background.alpha(70));
                    g.rect(band, ui::theme::background.alpha(170));
                }
                const float ny = band.y + (band_h - g.line_height(nf)) * 0.5f;
                const float ay = band.y + (band_h - lh_p) * 0.5f;
                const float lx = band.x + g.px(14);
                const float room = std::max(g.px(20), band.w - g.px(28) - (aw + g.px(14)) * 2);
                if (s.place_row >= 0) g.text(Font::Pixel, lx, ay, "<", sel ? acc : ui::theme::text_dim);
                const float nw = g.text_fit(nf, lx + aw + g.px(14), ny, room, name, ui::theme::text);
                const float rx = lx + aw + g.px(14) + nw + g.px(14);
                if (s.place_row >= 0) g.text(Font::Pixel, rx, ay, ">", sel ? acc : ui::theme::text_dim);
                const float hw = std::max(g.px(44), aw + g.px(28));
                const int row = s.place_row;
                add_hit({band.x, band.y, std::max(hw, lx + aw + g.px(8) - band.x), band.h}, row, step_tap(row, -1));
                add_hit({rx - g.px(10), band.y, hw, band.h}, row, step_tap(row, +1));
                add_hit(band, row);
                break;
            }
            case kAct: draw_chips(r, act, act_l, selected_ == s.level_row); break;
            case kTime: draw_chips(r, times, time_l, selected_ == s.time_row); break;
            case kPlayer: draw_card(r, s.player_row, "PLAYER", *s.player, false); break;
            case kCombi:
                draw_card(r, s.combi_row, *s.two_players ? "PARTNER  2P" : "PARTNER",
                          showcase_no_partner() ? -1 : *s.combi, true);
                break;
            case kRecords:
                if (s.timed) {
                    // The record for the stage chosen, and the ghost row.
                    const bool sel = selected_ == s.ghost_row;
                    g.rect(r, ui::theme::background.alpha(150), g.px(6));
                    g.outline(r, ui::theme::outline, g.px(6), g.px(1.5f));
                    const float y = r.y + rp + g.px(2);
                    g.text(Font::Pixel, r.x + rp + mark, y, "BEST TIME", ui::theme::text_dim);
                    const std::string best = s.best_row >= 0 ? items_[size_t(s.best_row)].value() : std::string();
                    const float bw = g.text_width(Font::Pixel, best);
                    yellow_text(Font::Pixel, r.x + r.w - rp - g.px(6) - bw, y, bw + g.px(2), best);
                    const SDL_FRect gr = screen(kGhost);
                    if (sel) g.outline(gr, acc, g.px(6), g.px(3));
                    // The ghost's chips, without a frame of their own.
                    const float cy = gr.y + (ghost_l.caption_above ? rp : rp + (chip_h - lh_p) * 0.5f);
                    marker(gr.x + rp - g.px(2), cy, sel);
                    g.text(Font::Pixel, gr.x + rp + mark, cy, "GHOST", sel ? ui::theme::text : ui::theme::text_dim);
                    for (size_t i = 0; i < ghost_l.chips.size(); ++i) {
                        const SDL_FRect cr{gr.x + ghost_l.chips[i].x, gr.y + ghost_l.chips[i].y, ghost_l.chips[i].w,
                                           ghost_l.chips[i].h};
                        const bool cur = int(i) == ghosts.current;
                        g.rect(cr, cur ? yellow.alpha(sel ? 70 : 46) : ui::theme::surface.alpha(170), g.px(4));
                        g.outline(cr, cur ? yellow.alpha(sel ? 255 : 200) : ui::theme::outline, g.px(4),
                                  cur ? g.px(2) : g.px(1));
                        const float tw = g.text_width(Font::Pixel, ghosts.labels[i]);
                        const float tx = cr.x + (cr.w - tw) * 0.5f, ty = cr.y + (cr.h - lh_p) * 0.5f;
                        if (cur) yellow_text(Font::Pixel, tx, ty, cr.w, ghosts.labels[i]);
                        else g.text(Font::Pixel, tx, ty, ghosts.labels[i], ui::theme::text_faint);
                        add_hit(cr, s.ghost_row, ghosts.set[i]);
                    }
                    add_hit(gr, s.ghost_row);
                } else if (s.tour) {
                    // The slot, and what the choices come to.
                    g.rect(r, ui::theme::background.alpha(150), g.px(6));
                    g.outline(r, ui::theme::outline, g.px(6), g.px(1.5f));
                    const int won = tour_draft_.rings();
                    g.text_fit(Font::Pixel, r.x + rp + mark, r.y + rp, r.w - rp * 2 - mark,
                               "SLOT " + std::to_string(tour_slot_ + 1) + " - " + std::to_string(won) +
                                   (won == 1 ? " CHAOS RING" : " CHAOS RINGS"), acc);
                    g.text_fit(Font::Small, r.x + rp + mark, r.y + rp + lh_p + g.px(4), r.w - rp * 2 - mark,
                               showcase_no_partner()                  ? "No partner: played as PARTNER SOLO, no awards."
                               : tour_draft_.stop == 0 ? "Knuckles and Espio play the island."
                                                       : "Kept after every level.",
                               ui::theme::text_dim);
                } else {
                    // LEVEL SELECT keeps nothing: it says so where the
                    // records would be.
                    g.rect(r, ui::theme::background.alpha(150), g.px(6));
                    g.outline(r, ui::theme::outline, g.px(6), g.px(1.5f));
                    g.text_fit(Font::Pixel, r.x + rp + mark, r.y + rp, r.w - rp * 2 - mark, "PRACTICE", acc);
                    // With PARTNER NONE (issue #55), how the level is played,
                    // or that the partner stays where NONE does not apply.
                    const bool kept_none = s.no_partner && *s.no_partner && !showcase_no_partner();
                    g.text_fit(Font::Small, r.x + rp + mark, r.y + rp + lh_p + g.px(4), r.w - rp * 2 - mark,
                               showcase_no_partner() ? "No partner: played as PARTNER SOLO."
                               : kept_none           ? "NONE is for 1 player in the attractions."
                                                     : "No clock, records or saving.",
                               ui::theme::text_dim);
                }
                break;
            case kPlayers: draw_chips(r, players, players_l, selected_ == s.players_row); break;
            case kStart: {
                const bool sel = selected_ == s.start_row;
                g.rect(r, acc.alpha(sel ? 210 : 120), g.px(8));
                g.outline(r, sel ? yellow : acc, g.px(8), sel ? g.px(3) : g.px(2));
                const float tw = g.text_width(Font::PixelBig, "START");
                const float ty = r.y + (r.h - lh_b) * 0.5f;
                if (sel) {
                    yellow_text(Font::PixelBig, r.x + (r.w - tw) * 0.5f + bob, ty, tw + g.px(4), "START");
                } else {
                    g.text(Font::PixelBig, r.x + (r.w - tw) * 0.5f, ty, "START", ui::theme::text);
                }
                const int row = s.start_row;
                add_hit(r, row, [this, row] { items_[size_t(row)].act(0); });
                break;
            }
            default: break;
            }
        }
        g.clip(nullptr);
        // More above or below: markers at the column's right, which step the
        // selection that way.
        const float most = content_h[c] - v.h;
        const float mw = g.px(48);
        if (sc_scroll_[c] > 0.5f) {
            const SDL_FRect m{v.x + v.w - mw, v.y, mw, lh_p + g.px(10)};
            g.rect(m, ui::theme::background.alpha(220), g.px(4));
            award_art::arrowhead(g, m.x + mw * 0.5f, m.y + m.h * 0.5f, m.h * 0.3f, true, acc, std::max(2.0f, std::round(g.px(3))));
            hits_.insert(hits_.begin() + std::ptrdiff_t(first_hit), Hit{m, kScrollUp});
        }
        if (most - sc_scroll_[c] > 0.5f) {
            const SDL_FRect m{v.x + v.w - mw, v.y + v.h - lh_p - g.px(10), mw, lh_p + g.px(10)};
            g.rect(m, ui::theme::background.alpha(220), g.px(4));
            award_art::arrowhead(g, m.x + mw * 0.5f, m.y + m.h * 0.5f, m.h * 0.3f, false, acc, std::max(2.0f, std::round(g.px(3))));
            hits_.insert(hits_.begin() + std::ptrdiff_t(first_hit), Hit{m, kScrollDown});
        }
    }
}

// ZONE TOUR's route screen (issue #160), in the awards' shapes
// (award_art.h): the road from the island to WORLD ENTRANCE with a medallion
// for each zone, gold once it is done, and a ring over the one that comes
// next; below it (after it on a portrait screen) that stop's picture, name,
// act and time of day, and the Chaos Rings won.
void Menu::draw_tour_route(ui::Ui& g) {
    namespace art = award_art;
    namespace col = award_art::color;
    using ui::Font;
    const zone_tour::File* f = tour_file();
    const zone_tour::Slot slot = f ? f->slots[tour_slot_] : zone_tour::Slot{};
    const bool done = slot.finished();
    const int here = zone_tour::zone_of(slot.stop);
    const float W = g.width(), H = g.height();
    const bool portrait = H > W;
    const float M = std::clamp(W * 0.03f, g.px(6), g.px(24));
    const float lh_p = g.line_height(Font::Pixel), lh_b = g.line_height(Font::PixelBig);
    const float edge = std::max(2.0f, std::round(g.px(3)));
    fill(g, {0, 0, W, H}, ui::theme::background.alpha(238), 205);

    // LEAVE, for a finger, which has no Escape; a tap anywhere else goes on.
    // An X where the page's name needs the room.
    auto head_need = [&](Font f) { return g.text_width(f, "ZONE TOUR") + (g.line_height(f) + g.px(18)) * 0.9f + g.px(50); };
    std::string leave_label = "LEAVE";
    if (W - M * 2 - g.text_width(Font::Pixel, leave_label) - g.px(40) < head_need(Font::Pixel)) leave_label = "X";
    const float lw = g.text_width(Font::Pixel, leave_label) + g.px(28), lh = lh_p + g.px(14);
    const SDL_FRect leave{W - M - lw, M, lw, lh};
    g.rect(leave, ui::theme::background.alpha(160), g.px(4));
    g.outline(leave, ui::theme::outline_strong, g.px(4), g.px(2));
    g.text(Font::Pixel, leave.x + g.px(14), leave.y + (lh - lh_p) * 0.5f, leave_label, ui::theme::text_dim);
    hits_.push_back({leave, -1, 0, 0, [this] { set_page(Page::Tour); }});
    hits_.push_back({{0, 0, W, H}, -1, 0, 0, [this] { tour_go_on(); }});

    const float head_room = leave.x - M - g.px(12);
    const SDL_FRect head = art::heading(g, M, M, head_need(Font::PixelBig) <= head_room ? Font::PixelBig : Font::Pixel,
                                        "ZONE TOUR", head_room);

    // How the last stop went.
    std::string how;
    switch (tour_how_) {
    case zone_tour::Event::Cleared: how = zone_tour::stop_label(slot.stop - 1) + " CLEAR!"; break;
    case zone_tour::Event::Again: how = tour_lights_out_ ? "THE LIGHTS ARE STILL OUT" : "TRY AGAIN!"; break;
    case zone_tour::Event::Finished: case zone_tour::Event::Over: how = "THE TOUR IS COMPLETE!"; break;
    case zone_tour::Event::None: break;
    }
    float y = std::max(head.y + head.h, leave.y + leave.h) + g.px(14);
    if (!how.empty()) {
        g.tint_game_font(true);
        const float w = std::min(g.text_width(Font::Pixel, how), W - M * 2);
        g.text_fit(Font::Pixel, (W - w) * 0.5f, y, W - M * 2, how, ui::theme::highlight);
        g.tint_game_font(false);
    }
    y += lh_p + g.px(8);

    // Small letters at the largest scale that takes a line no wider than room.
    auto small_scale = [&](const std::string& t, float room) {
        int k = g.small_game_scale();
        for (;; --k) {
            g.cap_small_game_scale(k);
            if (k <= 1 || g.text_width(Font::PixelSmall, t) <= room) break;
        }
        g.cap_small_game_scale(0);
        return k;
    };
    const char* hint = "Any button goes on  Esc leave";
    g.cap_small_game_scale(small_scale(hint, W - M * 2));
    const float hint_h = g.line_height(kHintFont) + g.px(12);
    const float hw = std::min(g.text_width(kHintFont, hint), W - M * 2);
    g.text_fit(kHintFont, (W - hw) * 0.5f, H - hint_h, W - M * 2, hint, faint());
    g.cap_small_game_scale(0);
    const float bottom = H - hint_h - g.px(8);

    // The panel of what comes next, and the road in what is left: both in
    // full, or (a larger MENU SIZE on a small screen) a shorter panel, and
    // then a road without its names.
    const int n = zone_tour::kZoneCount;
    // A zone's name on two lines, "BOTANIC" over "BASE".
    auto halves = [](int zone) {
        const std::string name = zone_tour::zone_name(zone_tour::kZones[zone]);
        const size_t sp = name.find(' ');
        return std::pair<std::string, std::string>(name.substr(0, sp), sp == std::string::npos ? "" : name.substr(sp + 1));
    };
    const float pip = g.px(5);
    const float pitch_x = (W - M * 2) / float(n);
    Font label = Font::Pixel;
    int label_scale = 0;
    bool labels_fit = true;
    if (portrait) {
        for (int i = 0; i < n; ++i)
            if (g.text_width(Font::Pixel, zone_tour::zone_name(zone_tour::kZones[i])) > W - M * 2 - g.px(150))
                labels_fit = false;
    } else {
        for (int i = 0; i < n; ++i)
            for (const std::string& w : {halves(i).first, halves(i).second})
                if (g.text_width(Font::Pixel, w) > pitch_x - g.px(6)) label = Font::PixelSmall;
        if (label == Font::PixelSmall) {
            label_scale = g.small_game_scale();
            for (int i = 0; i < n; ++i)
                for (const std::string& w : {halves(i).first, halves(i).second})
                    label_scale = std::min(label_scale, small_scale(w, pitch_x - g.px(6)));
        }
    }
    g.cap_small_game_scale(label_scale);
    const float label_h = label == Font::PixelSmall && g.uses_game_font(label, "WORLD") ? g.letter_height(label) + g.px(4)
                                                                                         : g.line_height(label);
    if (!portrait)
        for (int i = 0; i < n; ++i)
            for (const std::string& w : {halves(i).first, halves(i).second})
                labels_fit = labels_fit && g.text_width(label, w) <= pitch_x;
    g.cap_small_game_scale(0);
    const float names_h = label_h * 2 + pip * 2 + g.px(14);
    const float named_road = portrait ? (lh_p + pip * 2 + g.px(10)) * float(n) : names_h + g.px(16) * 3.2f;
    const float pad = g.px(10), gap = g.px(12);
    const float ring_r = std::min(g.px(15), (W - M * 2 - pad * 2) / 16.0f);
    const float full_words = lh_p + g.px(8) + lh_b + g.px(8) + lh_p + g.px(12) + ring_r * 2;
    const float short_words = lh_p + g.px(4) + lh_p + g.px(6) + ring_r * 2;
    const float space = bottom - y;
    const bool names = labels_fit && short_words + pad * 2 + gap + named_road <= space;
    const bool compact = full_words + pad * 2 + gap + (names ? named_road : g.px(90)) > space;
    const float words_h = compact ? short_words : full_words;
    const float panel_h = words_h + pad * 2;
    const SDL_FRect panel{portrait ? M : std::max(M, W * 0.5f - g.px(400)), bottom - panel_h,
                          portrait ? W - M * 2 : std::min(W - M * 2, g.px(800)), panel_h};
    const SDL_FRect road{M, y, W - M * 2, std::max(g.px(20), panel.y - gap - y)};

    std::vector<SDL_FPoint> at;
    float r;
    const bool column = portrait && names;
    if (column) {
        // Down the screen, swinging from side to side, the names beside.
        const float pitch = road.h / float(n);
        r = std::min(pitch * 0.36f, g.px(26));
        for (int i = 0; i < n; ++i)
            at.push_back({road.x + r * 2.2f + (i % 2 ? r * 1.2f : 0.0f), road.y + pitch * (float(i) + 0.5f)});
    } else {
        // Across it, up and down, the names under.
        const float words = names ? names_h : pip * 2 + g.px(10);
        const float swing = std::min(g.px(34), std::max(0.0f, road.h - words) * 0.2f);
        r = std::min({(road.h - words - swing) * 0.31f, g.px(46), pitch_x * 0.36f});
        r = std::max(r, g.px(6));
        const float need = r * 3.2f + swing + words;
        const float top = road.y + std::max(0.0f, road.h - need) * 0.5f + r * 2.2f;
        for (int i = 0; i < n; ++i) at.push_back({road.x + pitch_x * (float(i) + 0.5f), top + (i % 2 ? 0.0f : swing)});
    }
    const float strip_w = std::min(g.px(5), r * 0.16f), dot = std::min(pip, r * 0.3f);
    for (int i = 0; i + 1 < n; ++i) {
        const SDL_FPoint a = at[size_t(i)], b = at[size_t(i) + 1];
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
        auto strip = [&](float half, ui::Color c) {
            const float nx = -dy / len * half, ny = dx / len * half;
            const SDL_FPoint q[4] = {{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}};
            g.poly(q, 4, c);
        };
        strip(strip_w + edge, col::ink);
        strip(strip_w, i < here ? col::gold : col::locked);
    }
    for (int i = 0; i < n; ++i) {
        const SDL_FPoint c = at[size_t(i)];
        const bool next = i == here;
        const float halo = std::min(edge * 2.5f, r * 0.25f);
        if (next) g.ellipse(c.x, c.y, r + halo, r + halo, col::magenta);
        art::emblem(g, c.x, c.y, r, i == n - 1 ? "boss" : "place", i < here, 0, 0);
        const auto words = halves(i);
        const ui::Color tc = next ? ui::theme::text : i < here ? ui::theme::text_dim : ui::theme::text_faint;
        // A dot for each act, gold once it is cleared.
        int acts = 0, cleared = 0;
        for (int s = 0; s < zone_tour::kStopCount; ++s)
            if (zone_tour::zone_of(s) == i) { ++acts; cleared += s < slot.stop; }
        auto pips = [&](float x, float py) {
            for (int k = 0; k < acts; ++k) {
                const float px = x + (dot * 2 + g.px(6)) * float(k) + dot;
                g.ellipse(px, py, dot + edge * 0.6f, dot + edge * 0.6f, col::ink);
                g.ellipse(px, py, dot, dot, k < cleared ? col::gold : col::locked);
            }
        };
        const float pips_w = (dot * 2 + g.px(6)) * float(acts) - g.px(6);
        if (column) {
            const float tx = road.x + r * 5.0f;
            const std::string name = words.first + " " + words.second;
            const float room = road.x + road.w - tx;
            g.text_fit(Font::Pixel, tx, c.y - lh_p * 0.5f - pip, room, name, tc);
            pips(tx, c.y + lh_p * 0.5f + pip * 0.6f);
            if (next) art::ring(g, road.x + r * 0.6f, c.y, r * 0.55f, anim_ * 0.12f);
        } else {
            float ty = c.y + r + halo + g.px(6);
            if (names) {
                g.cap_small_game_scale(label_scale);
                for (const std::string& w : {words.first, words.second}) {
                    g.text(label, c.x - g.text_width(label, w) * 0.5f, ty, w, tc);
                    ty += label_h;
                }
                g.cap_small_game_scale(0);
            }
            pips(c.x - pips_w * 0.5f, ty + pip + g.px(4));
            if (next) art::ring(g, c.x, c.y - r * 1.75f + std::sin(anim_ * 3.0f) * g.px(2), r * 0.5f, anim_ * 0.12f);
        }
    }

    // What comes next.
    g.rect(panel, ui::theme::background.alpha(190), g.px(6));
    g.outline(panel, accent(), g.px(6), g.px(2));
    float x = panel.x + pad;
    const float pic_h = panel.h - pad * 2, pic_w = pic_h * 320.0f / 224.0f;
    const float words_w = std::max({g.text_width(Font::Pixel, "WORLD ENTRANCE"),
                                    g.text_width(Font::Pixel, "ACT 1/2 - MORNING"),
                                    (ring_r * 2 + g.px(8)) * float(zone_tour::kAllRings)});
    if (pic_w + g.px(16) + words_w <= panel.w - pad * 2) {
        const SDL_FRect pr{x, panel.y + pad, pic_w, pic_h};
        stage_select::Request req;
        shown_stage(&req);
        float tw = 0, th = 0;
        int state = kPictureNone;
        SDL_Texture* tex = hooks_.stage_picture ? hooks_.stage_picture(req, &tw, &th, &state) : nullptr;
        g.rect(pr, ui::theme::surface);
        if (tex && tw > 0 && th > 0) g.image_cover(tex, tw, th, pr);
        g.outline(pr, ui::theme::outline_strong, 0, g.px(2));
        x += pic_w + g.px(16);
    }
    const float room = panel.x + panel.w - pad - x;
    const zone_tour::Stop& stop = zone_tour::kStops[std::clamp(slot.stop, 0, zone_tour::kStopCount - 1)];
    float ty = panel.y + pad;
    const std::string name = done ? "TOUR COMPLETE" : zone_tour::zone_name(stop.place);
    if (compact) {
        g.text_fit(Font::Pixel, x, ty, room, name, ui::theme::text);
        ty += lh_p + g.px(4);
    } else {
        g.text_fit(Font::Pixel, x, ty, room, done ? "SLOT " + std::to_string(tour_slot_ + 1) : std::string("NEXT"),
                   accent());
        ty += lh_p + g.px(8);
        const Font nf = g.text_width(Font::PixelBig, name) <= room ? Font::PixelBig : Font::Pixel;
        g.text_fit(nf, x, ty + (lh_b - g.line_height(nf)) * 0.5f, room, name, ui::theme::text);
        ty += lh_b + g.px(8);
    }
    const std::string line =
        done ? (slot.rings() == zone_tour::kAllRings ? "ALL CHAOS RINGS FOUND" : "CHAOS RINGS FOUND")
        : stop.place == zone_tour::kWorldEntrance ? "THE FINAL BATTLE"
        : stop.acts > 1 ? "ACT " + std::to_string(stop.act) + "/" + std::to_string(stop.acts) + " - " +
                              stage_select::kTimes[(slot.time >> 1) & 3]
                        : std::string("WHERE IT BEGINS");
    g.text_fit(Font::Pixel, x, ty, room, line, ui::theme::text_dim);
    ty += lh_p + (compact ? g.px(6) : g.px(12));
    for (int i = 0; i < zone_tour::kAllRings; ++i)
        art::emblem(g, x + ring_r + float(i) * (ring_r * 2 + g.px(8)), ty + ring_r, ring_r, "chaos", i < slot.rings(), 0,
                    unsigned(i));
}

// AWARDS (issue #3): in the manner of the game's own screens rather than a
// settings list -- a slanted purple title banner edged in black, a ring-gold
// meter, and a card for each award with its emblem (award_art.h). Two columns
// of cards where the window is wide enough, one on a 4:3 or narrow window.
void Menu::draw_achievements(ui::Ui& g, achievements::Tracker& ach) {
    namespace art = award_art;
    namespace col = award_art::color;
    using ui::Font;
    const float W = g.width(), H = g.height();
    const float column = std::min(W - g.px(28), g.px(1180));
    const float x = (W - column) * 0.5f;
    const float edge = std::max(2.0f, std::round(g.px(3)));
    float y = std::max(g.px(12), H * 0.03f);

    fill(g, {0, 0, W, H}, ui::theme::background.alpha(200), 210);
    // A wash of the game's purple from the top, under the title.
    g.rect({0, 0, W, y + g.px(80)}, col::purple.alpha(70));

    // The title: AWARDS on a slanted banner, a magenta stripe under it.
    const float lean = (g.line_height(Font::PixelBig) + g.px(18)) * 0.45f;
    const SDL_FRect title_box = art::heading(g, x - lean * 0.5f, y, Font::PixelBig, "AWARDS", column);
    const float head_h = title_box.h;

    // Right of it: how many, and the points, beside a ring.
    char count[48], points[48];
    std::snprintf(count, sizeof count, "%d OF %zu", ach.unlocked_count(), ach.list().size());
    std::snprintf(points, sizeof points, "%d OF %d PTS", ach.points_earned(), ach.points_total());
    const float lp = g.line_height(Font::Pixel);
    const float info_w = std::max(g.text_width(Font::Pixel, count), g.text_width(Font::Pixel, points));
    const float ring_r = lp * 0.95f;
    const float info_x = x + column - info_w;
    const bool info_fits = info_x - ring_r * 2 - g.px(12) > title_box.x + title_box.w;
    if (info_fits) {
        const float iy = y + (head_h - lp * 2 - g.px(4)) * 0.5f;
        art::emblem(g, info_x - ring_r - g.px(12), y + head_h * 0.5f, ring_r, "ring", true, anim_ * 0.12f);
        g.text(Font::Pixel, info_x, iy, count, ui::theme::text);
        g.text(Font::Pixel, info_x, iy + lp + g.px(4), points, ui::theme::text);
    }
    y += head_h + g.px(14);
    if (!info_fits) {  // a narrow window: the figures go under the title
        g.text_fit(Font::Pixel, x, y, column, std::string(count) + "  " + points, ui::theme::text);
        y += lp + g.px(8);
    }

    // The meter: points earned, in ring gold.
    const float bar_h = std::max(g.px(12), 6.0f);
    const int total = ach.points_total();
    const float done = total > 0 ? float(ach.points_earned()) / float(total) : 0.0f;
    g.rect({x, y, column, bar_h}, col::ink, bar_h * 0.5f);
    const SDL_FRect track{x + edge, y + edge, column - edge * 2, bar_h - edge * 2};
    g.rect(track, col::locked_dark, track.h * 0.5f);
    if (done > 0) {
        const SDL_FRect f{track.x, track.y, std::max(track.h, track.w * done), track.h};
        g.rect(f, col::gold_dark, f.h * 0.5f);
        g.rect({f.x, f.y, f.w, f.h * 0.55f}, col::gold, f.h * 0.27f);
    }
    y += bar_h + g.px(12);

    // The cards.
    const float hint_h = g.line_height(kHintFont) + g.px(18);
    // Two columns only where a card is still wide enough for its line of
    // description: a 16:9 window, not a 4:3 one or a phone at a larger size.
    const int cols = column >= g.px(1120) ? 2 : 1;
    const float gap = g.px(10);
    const float card_w = (column - gap * float(cols - 1)) / float(cols);
    const float pad = g.px(10);
    const float card_h = lp + g.line_height(Font::Body) + pad * 2 + g.px(4);
    const float bottom = H - hint_h;
    const auto& all = ach.list();
    const int lines = (int(all.size()) + cols - 1) / cols;
    rows_ = std::max(1, int((bottom - y + gap) / (card_h + gap)));
    row_h_ = card_h + gap;
    scroll_ = std::clamp(scroll_, 0, std::max(0, lines - rows_));
    for (int line = scroll_; line < std::min(lines, scroll_ + rows_); ++line) {
        for (int c = 0; c < cols; ++c) {
            const size_t i = size_t(line * cols + c);
            if (i >= all.size()) break;
            const auto& a = all[i];
            const float cx0 = x + float(c) * (card_w + gap);
            const SDL_FRect card{cx0, y, card_w, card_h};
            const float cl = g.px(12);  // the cards lean a little, as the title does
            art::banner(g, card, cl, a.unlocked ? col::night : ui::Color{20, 16, 34}, col::ink, edge);
            if (a.unlocked)  // a magenta edge along the top of an earned one
                art::banner(g, {card.x + cl, card.y + edge, card.w - cl * 2.0f, std::max(2.0f, g.px(3))}, 0,
                            col::magenta, col::magenta, 0);
            const float er = card_h * 0.5f - g.px(4);
            unsigned seed = 0;
            for (char ch : a.title) seed = seed * 31u + unsigned(uint8_t(ch));
            art::emblem(g, card.x + cl * 0.5f + pad + er, card.y + card_h * 0.5f, er, a.icon, a.unlocked, 0, seed);

            // The points, at the right: a small ring and the number.
            char pts[16];
            std::snprintf(pts, sizeof pts, "%d", a.points);
            const float pw = g.text_width(Font::Pixel, pts);
            const float rr = lp * 0.4f;
            const float px_r = card.x + card_w - cl * 0.5f - pad - pw;
            art::emblem(g, px_r - rr - g.px(6), card.y + pad + lp * 0.5f, rr, "ring", a.unlocked);
            g.text(Font::Pixel, px_r, card.y + pad, pts, a.unlocked ? ui::theme::text : ui::theme::text_dim);

            const float tx = card.x + cl * 0.5f + pad + er * 2 + g.px(10);
            const float tw = std::max(g.px(40), px_r - rr * 2 - g.px(14) - tx);
            // Not earned: the game's letters greyed (tinted), not just dimmed.
            g.tint_game_font(!a.unlocked);
            g.text_fit(Font::Pixel, tx, card.y + pad, tw, a.title,
                       a.unlocked ? ui::theme::text : ui::Color{150, 140, 175});
            g.tint_game_font(false);
            const float dw = card.x + card_w - cl - pad - tx;
            // A set under way (issue #95) says how far it has got.
            std::string desc = a.description;
            if (!a.unlocked && a.count > 0 && a.collected)
                desc += " (" + std::to_string(achievements::Tracker::seen(a)) + " of " + std::to_string(a.count) + ")";
            g.text_fit(Font::Body, tx, card.y + pad + lp + g.px(4), dw, desc,
                       a.unlocked ? col::text : col::text_dim);
        }
        y += card_h + gap;
    }

    // More above or below: two markers at the bottom right that step the
    // list, since a finger has no Up/Down. A tap anywhere else closes it.
    const float mh = std::min(hint_h - g.px(4), lp + g.px(12)), mw = g.px(64);
    const float my = H - mh - g.px(3);
    auto marker = [&](float mx, bool up, int index, bool live) {
        const SDL_FRect m{mx, my, mw, mh};
        art::banner(g, m, mh * 0.3f, live ? col::magenta : col::locked_dark, col::ink, edge);
        // An arrowhead, edged in black like everything else.
        art::arrowhead(g, m.x + mw * 0.5f, m.y + mh * 0.5f, mh * 0.3f, up, live ? col::gold : col::locked, edge);
        if (live) hits_.push_back({{m.x - g.px(6), m.y - g.px(14), m.w + g.px(12), m.h + g.px(14)}, index});
    };
    const bool more = lines > rows_;
    if (more) {
        marker(x + column - mw, false, kScrollDown, scroll_ + rows_ < lines);
        marker(x + column - mw * 2 - g.px(8), true, kScrollUp, scroll_ > 0);
    }
    const float hint_w = column - (more ? mw * 2 + g.px(16) : 0.0f);
    g.text_fit(kHintFont, x, H - g.line_height(kHintFont) - g.px(10), hint_w,
               "Up/Down scroll  Enter or Esc back", faint());
}

} // namespace chaotix
