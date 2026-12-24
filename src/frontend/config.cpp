#include "config.h"
#include "frontend/backdrop.h"
#include "game/cheats.h"
#include "frontend/ghost.h"
#include "frontend/rumble.h"
#include "frontend/speedrun.h"
#include "frontend/vs_race.h"
#include "runtime/lobby.h"
#include "runtime/stage_select.h"
#include "runtime/physics.h"
#include "runtime/tether.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace chaotix {

namespace {
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool parse_bool(const std::string& v, bool def) {
    if (v == "1" || v == "true" || v == "True" || v == "on" || v == "yes") return true;
    if (v == "0" || v == "false" || v == "False" || v == "off" || v == "no") return false;
    return def;
}
} // namespace

const char* window_mode_name(WindowMode m) {
    switch (m) {
    case WindowMode::Windowed: return "Windowed";
    case WindowMode::Borderless: return "Borderless";
    case WindowMode::Fullscreen: return "Fullscreen";
    }
    return "Windowed";
}

std::string parse_menu_background(const std::string& v) {
    std::string low;
    for (char ch : v) low += char(std::tolower(static_cast<unsigned char>(ch)));
    if (low == "plain") return "Plain";
    const int zone = backdrop_find_zone(v);
    if (zone >= 0) return backdrop_specs()[size_t(zone)].zone;
    return "Cycle";  // Cycle, the earlier Zone, or anything unknown
}

int Config::menu_backdrop_zone() const { return backdrop_find_zone(menu_background); }

bool rewind_default() {
#if defined(__ANDROID__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    return false;
#else
    return true;
#endif
}

int ghost_default() { return int(ghost::default_mode()); }

int menu_size_default() {
#if defined(__ANDROID__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    return 1;
#else
    return 0;
#endif
}

const char* menu_size_name(int size) {
    switch (size) {
    case 0: return "Normal";
    case 1: return "Large";
    case 2: return "ExtraLarge";
    default: return "Auto";
    }
}

int parse_menu_size(const std::string& v) {
    std::string low;
    for (char ch : v)
        if (ch != ' ' && ch != '_' && ch != '-') low += char(std::tolower(static_cast<unsigned char>(ch)));
    if (low == "normal") return 0;
    if (low == "large") return 1;
    if (low == "extralarge") return 2;
    return -1;
}

void Config::set_defaults() {
    *this = Config{};
    keys = {
        {"up", "Up"}, {"down", "Down"}, {"left", "Left"}, {"right", "Right"},
        {"a", "Z"}, {"b", "X"}, {"c", "C"}, {"start", "Return"},
        {"x", "A"}, {"y", "S"}, {"z", "D"}, {"mode", "Right Shift"},
    };
    // The Mega Drive's six-button layout on a modern pad: bottom row A B C
    // across the face buttons, top row X Y Z on shoulder-north-shoulder.
    // Both players start here; assign them different controllers to split.
    pads = {
        {"up", "dpup"}, {"down", "dpdown"}, {"left", "dpleft"}, {"right", "dpright"},
        {"a", "x"}, {"b", "a"}, {"c", "b"}, {"start", "start"},
        {"x", "leftshoulder"}, {"y", "y"}, {"z", "rightshoulder"}, {"mode", "back"},
    };
    pads2 = pads;
    // Player 2 on the keypad: far enough from player 1 that two people can
    // share one keyboard, and nothing clashes with the set above.
    keys2 = {
        {"up", "Keypad 8"}, {"down", "Keypad 2"}, {"left", "Keypad 4"}, {"right", "Keypad 6"},
        {"a", "Keypad 1"}, {"b", "Keypad 3"}, {"c", "Keypad 0"}, {"start", "Keypad Enter"},
        {"x", "Keypad 7"}, {"y", "Keypad 9"}, {"z", "Keypad 5"}, {"mode", "Keypad +"},
    };
    static const int kRunner[] = {2, 0, 4, 7}, kPartner[] = {7, 3, 0, 2};
    for (int p = 0; p < kVsMaxPlayers; ++p) {
        device[p] = p == 1 ? "none" : "auto";
        if (p >= 2) {
            more_keys[p] = keys;
            more_pads[p] = pads;
        }
        vs_player[p] = kRunner[p % 4];
        vs_combi[p] = kPartner[p % 4];
        vs_name[p].clear();
    }
}

namespace {
// "Device3" for "Device" is player 3's: 2; -1 for anything else.
int player_key(const std::string& key, const char* what) {
    const size_t n = std::strlen(what);
    if (key.compare(0, n, what) != 0 || key.size() == n || key.size() > n + 2) return -1;
    for (size_t i = n; i < key.size(); ++i)
        if (key[i] < '0' || key[i] > '9') return -1;
    const int p = std::atoi(key.c_str() + n);
    return p >= 1 && p <= kVsMaxPlayers ? p - 1 : -1;
}

// A character by the game's number; one there is not leaves it as it was.
int character_of(const std::string& v, int was) {
    const int c = std::atoi(v.c_str());
    return c >= 0 && c < stage_select::kCharacterCount ? c : was;
}
} // namespace

bool Config::load(const std::string& path) {
    set_defaults();
    std::ifstream f(path);
    if (!f) return false;
    std::string line, section;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') { section = line.substr(1, line.size() - 2); continue; }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        raw[section + "." + k] = v;
        if (section == "Game" && k == "RomPath") rom_path = v;
        else if (section == "Game" && k == "Installed") installed = parse_bool(v, installed);
        else if (section == "Game" && k == "RomSha1") rom_sha1 = v;
        else if (section == "Game" && k == "CheckForUpdates") check_updates = parse_bool(v, check_updates);
        else if (section == "Video") {
            if (k == "AspectRatio") parse_aspect(v, viewport.aspect, viewport.custom_aspect);
            else if (k == "Scaling") parse_scale(v, viewport.scale);
            else if (k == "Filter") linear_filter = (v == "Linear" || v == "linear");
            else if (k == "WindowMode") {
                if (v == "Borderless") window_mode = WindowMode::Borderless;
                else if (v == "Fullscreen") window_mode = WindowMode::Fullscreen;
                else window_mode = WindowMode::Windowed;
            } else if (k == "WindowScale") window_scale = std::max(1, std::atoi(v.c_str()));
            else if (k == "VSync") vsync = parse_bool(v, vsync);
            else if (k == "ShowFps") show_fps = parse_bool(v, show_fps);
            else if (k == "Widescreen") widescreen = parse_bool(v, widescreen);
            else if (k == "WidescreenEverywhere") wide_everywhere = parse_bool(v, wide_everywhere);
            else if (k == "WidescreenHud") wide_hud = parse_bool(v, wide_hud);
            else if (k == "SmoothStart") smooth_start = parse_bool(v, smooth_start);
            else if (k == "MenuFont") menu_game_font = !(v == "Pixel" || v == "pixel");
            else if (k == "MenuBackground") menu_background = parse_menu_background(v);
            else if (k == "MenuSize") menu_size = parse_menu_size(v);
        } else if (section == "Cheats") {
            if (k == "Enabled") {
                cheats.clear();
                std::string key;
                for (char ch : v + ",") {
                    if (ch == ',' || ch == ' ') { if (!key.empty()) cheats.insert(key); key.clear(); }
                    else key += char(std::tolower(static_cast<unsigned char>(ch)));
                }
            } else if (k == "Codes" || k == "CodesOff") {
                // Issue #181: one key for the codes on, one for those off.
                const bool on = k == "Codes";
                cheat_codes.erase(std::remove_if(cheat_codes.begin(), cheat_codes.end(),
                                                 [on](const CheatCode& c) { return c.on == on; }),
                                  cheat_codes.end());
                for (const std::string& code : cheats::split_code_list(v)) {
                    const bool known = std::any_of(cheat_codes.begin(), cheat_codes.end(),
                                                   [&](const CheatCode& c) { return c.code == code; });
                    if (!known) cheat_codes.push_back({code, on});
                }
            }
        } else if (section == "Achievements") {
            if (k == "Enabled") achievements = parse_bool(v, achievements);
        } else if (section == "Mods") {
            // DumpTiles is its name from before the 32X sprites were dumped too.
            if (k == "DumpGraphics" || k == "DumpTiles") dump_graphics = parse_bool(v, dump_graphics);
            else if (k == "DumpLevels") dump_levels = parse_bool(v, dump_levels);
            else if (k == "Order") mod_order.order = mod_packs::split_list(v);
            else if (k == "Disabled") {
                const std::vector<std::string> off = mod_packs::split_list(v);
                mod_order.disabled = std::set<std::string>(off.begin(), off.end());
            } else if (k == "LooseFiles") mod_order.loose = parse_bool(v, mod_order.loose);
            else if (k == "BuiltIn") {
                const std::vector<std::string> on = mod_packs::split_list(v);
                mod_order.builtin_on = std::set<std::string>(on.begin(), on.end());
            }
        } else if (section == "Audio") {
            if (k == "Enabled") audio = parse_bool(v, audio);
            else if (k == "Volume") volume = std::clamp(std::atoi(v.c_str()), 0, 100);
            else if (k == "ModMusicVolume") mod_music_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
            else if (k == "MusicVolume") music_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
            else if (k == "EffectsVolume") effects_volume = std::clamp(std::atoi(v.c_str()), 0, 100);
        } else if (section == "Input") {
            if (k == "TouchControls") touch = v == "On" ? TouchMode::On : v == "Off" ? TouchMode::Off : TouchMode::Auto;
            else if (k == "SixButtonPad") six_button = parse_bool(v, six_button);
            else if (k == "TouchStick") touch_stick = parse_bool(v, touch_stick);
            else if (k == "Rumble") rumble = int(rumble::parse_level(v.c_str()));
            else if (k == "TouchLayout") touch_sonic_cd = v == "SonicCD";
            else if (k == "TouchOpacity") touch_opacity = std::clamp(std::atoi(v.c_str()), 0, 100);
            else if (k == "TouchPressedOpacity") touch_pressed_opacity = std::clamp(std::atoi(v.c_str()), 0, 100);
            else if (const int p = player_key(k, "Device"); p >= 0) device[p] = v;
            else if (k == "MenuButton") menu_button = v;
            else if (k == "FastForwardKey") ff_key = v;
            else if (k == "FastForwardButton") ff_button = v;
            else if (k == "TouchFastForward") touch_ff = parse_bool(v, touch_ff);
            else if (k == "SaveStateKey") state_save_key = v;
            else if (k == "LoadStateKey") state_load_key = v;
            else if (k == "StateSlotKey") state_slot_key = v;
            else if (k == "RewindKey") rewind_key = v;
            else if (k == "SaveStateButton") state_save_button = v;
            else if (k == "LoadStateButton") state_load_button = v;
            else if (k == "RewindButton") rewind_button = v;
            else if (k == "TouchRewind") touch_rewind = parse_bool(v, touch_rewind);
            else if (k == "FastForwardMode") ff_mode = (v == "Toggle" || v == "toggle") ? FastForwardMode::Toggle : FastForwardMode::Hold;
            else if (k == "FastForwardSpeed")
                ff_speed = (v == "2x" || v == "2X" || v == "2") ? FastForwardSpeed::X2
                         : (v == "4x" || v == "4X" || v == "4") ? FastForwardSpeed::X4 : FastForwardSpeed::Max;
            else if (k.rfind("Key.", 0) == 0) keys[k.substr(4)] = v;
            else if (const size_t dot = k.find('.'); dot != std::string::npos && player_key(k.substr(0, dot), "Key") > 0)
                keys_of(player_key(k.substr(0, dot), "Key"))[k.substr(dot + 1)] = v;
            else if (dot != std::string::npos && player_key(k.substr(0, dot), "Pad") > 0)
                pads_of(player_key(k.substr(0, dot), "Pad"))[k.substr(dot + 1)] = v;
            else if (k.rfind("Pad.", 0) == 0) pads[k.substr(4)] = v;
        } else if (section == "RetroAchievements") {
            if (k == "Enabled") ra_enabled = parse_bool(v, ra_enabled);
            else if (k == "PopupSize") {
                if (v == "Small" || v == "small" || v == "SMALL") ra_popup_small = true;
                else if (v == "Normal" || v == "normal" || v == "NORMAL") ra_popup_small = false;
            } else if (k == "PopupCorner") {
                // Anything but BottomLeft is the default, the top right.
                ra_popup_top_right = !(v == "BottomLeft" || v == "bottomleft" || v == "BOTTOMLEFT");
            }
        } else if (section == "Extras") {
            if (k == "Rewind") rewind = parse_bool(v, rewind);
            else if (k == "StateSlot") state_slot = std::clamp(std::atoi(v.c_str()), 1, kStateSlots);
        } else if (section == "Lobby") {
            if (k == "Shortcuts") lobby_shortcuts = parse_bool(v, lobby_shortcuts);
            else if (k == "Partner") lobby_partner = std::clamp(std::atoi(v.c_str()), lobby::kPartnerNone, 7);
            else if (k == "Time") lobby_time = std::clamp(std::atoi(v.c_str()), -1, 3);
        } else if (section == "Tether") {
            // A name from the menu (NORMAL, WEAK, ...), any case, or its number.
            auto pick = [&](const char* const* names, int count, int was) {
                std::string low;
                for (char ch : v) low += char(std::tolower(static_cast<unsigned char>(ch)));
                for (int i = 0; i < count; ++i) {
                    std::string n = names[i];
                    for (char& ch : n) ch = char(std::tolower(static_cast<unsigned char>(ch)));
                    if (low == n) return i;
                }
                if (!low.empty() && std::isdigit(static_cast<unsigned char>(low[0]))) {
                    const int i = std::atoi(low.c_str());
                    if (i >= 0 && i < count) return i;
                }
                return was;
            };
            if (k == "Strength") tether_strength = pick(tether::kStrengthNames, tether::kStrengthCount, tether_strength);
            else if (k == "Partner") tether_partner = pick(tether::kPartnerNames, tether::kPartnerCount, tether_partner);
        } else if (section == "Physics") {
            if (k == "Mode") {
                const int p = physics::parse_mode(v.c_str());
                if (p >= 0) physics = p;
            }
        } else if (section == "MusicPlayer") {
            if (k == "Repeat") music_repeat = std::clamp(std::atoi(v.c_str()), 0, 2);
            else if (k == "FadeAfter") music_fade_after = std::clamp(std::atoi(v.c_str()), 0, 3600);
        } else if (section == "Speedrun") {
            if (k == "Timer") sr_timer = parse_bool(v, sr_timer);
            else if (k == "Splits") sr_splits = parse_bool(v, sr_splits);
            else if (k == "Compare") sr_compare_game = v == "Game" || v == "game" || v == "GAME";
            else if (k == "InputDisplay") sr_input = parse_bool(v, sr_input);
            else if (k == "TimerCorner") sr_timer_corner = speedrun::corner_name(speedrun::parse_corner(v, speedrun::Corner::TopRight));
            else if (k == "InputCorner") sr_input_corner = speedrun::corner_name(speedrun::parse_corner(v, speedrun::Corner::BottomLeft));
            else if (k == "Opacity") sr_opacity = std::clamp(std::atoi(v.c_str()), 10, 100);
            else if (k == "StartKey") sr_start_key = v;
            else if (k == "ResetKey") sr_reset_key = v;
        } else if (section == "Netplay") {
            if (k == "Port") netplay_port = std::clamp(std::atoi(v.c_str()), 1, 65535);
            else if (k == "Address") netplay_address = v;
            else if (k == "InputDelay") netplay_delay = std::clamp(std::atoi(v.c_str()), 0, 4);
        } else if (section == "VsRace") {
            if (k == "Online") vs_online = parse_bool(v, vs_online);
            else if (k == "Place") vs_place = std::atoi(v.c_str());
            else if (k == "Level") vs_level = std::atoi(v.c_str());
            else if (k == "Time") vs_time = std::atoi(v.c_str());
            else if (const int p = player_key(k, "Player"); p >= 0) vs_player[p] = character_of(v, vs_player[p]);
            else if (const int q = player_key(k, "Partner"); q >= 0) vs_combi[q] = character_of(v, vs_combi[q]);
            else if (const int n = player_key(k, "Name"); n >= 0) vs_name[n] = vs_race::clean_name(v);
            else if (k == "PlayersOnOneScreen") vs_players = std::clamp(std::atoi(v.c_str()), 2, kVsMaxPlayers);
            else if (k == "PlayersHereOnline") vs_here = std::clamp(std::atoi(v.c_str()), 1, kVsMaxPlayers);
            else if (k == "HostForUpTo") vs_up_to = std::clamp(std::atoi(v.c_str()), 2, kVsMaxPlayers);
            else if (k == "Layout") vs_layout = int(vs_race::parse_layout(v, vs_race::Layout(vs_layout)));
            else if (k == "Pausing") vs_pause = parse_bool(v, vs_pause);
            else if (k == "EndsWhen") vs_end = int(vs_race::parse_end_rule(v, vs_race::EndRule(vs_end)));
            else if (k == "Bosses") vs_bosses = parse_bool(v, vs_bosses);
            else if (k == "HitWithNoRingsLoses") vs_ringless = parse_bool(v, vs_ringless);
            else if (k == "ShowNames") vs_show_names = parse_bool(v, vs_show_names);
        } else if (section == "TimeAttack") {
            if (k == "Place") ta_place = std::atoi(v.c_str());
            else if (k == "Level") ta_level = std::atoi(v.c_str());
            else if (k == "Time") ta_time = std::atoi(v.c_str());
            else if (k == "Player") ta_player = std::atoi(v.c_str());
            else if (k == "Combi") ta_combi = std::atoi(v.c_str());
            else if (k == "TwoPlayers") ta_two_players = parse_bool(v, ta_two_players);
            else if (k == "Ghost") ta_ghost = int(ghost::parse_mode(v, ghost::Mode(ta_ghost)));
            else if (k.rfind("Best.", 0) == 0) ta_best[k.substr(5)] = std::atoi(v.c_str());
        } else if (section == "LevelSelect") {
            if (k == "Place") ls_place = std::atoi(v.c_str());
            else if (k == "Level") ls_level = std::atoi(v.c_str());
            else if (k == "Time") ls_time = std::atoi(v.c_str());
            else if (k == "Player") ls_player = std::atoi(v.c_str());
            else if (k == "Combi") ls_combi = std::atoi(v.c_str());
            else if (k == "TwoPlayers") ls_two_players = parse_bool(v, ls_two_players);
            else if (k == "NoPartner") ls_no_partner = parse_bool(v, ls_no_partner);
        } else if (section == "Debug") {
            if (k == "Overlay") debug_overlay = parse_bool(v, debug_overlay);
            else if (k == "UseRecompiledCode") use_recompiled = parse_bool(v, use_recompiled);
        }
    }
    return true;
}

bool Config::any_cheat_on() const {
    if (!cheats.empty()) return true;
    std::vector<cheats::Write> w;
    for (const auto& c : cheat_codes)
        if (c.on && cheats::parse_codes(c.code, w)) return true;
    return false;
}

bool Config::save(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    std::fprintf(f, "# Knuckles' Chaotix Recompiled settings\n\n[Game]\n");
    std::fprintf(f, "# Path to your own legally obtained ROM (never distributed with this project)\n");
    std::fprintf(f, "RomPath = %s\n", rom_path.c_str());
    std::fprintf(f, "# Set by the first-run setup once the ROM has been copied into this folder.\n");
    std::fprintf(f, "Installed = %s\nRomSha1 = %s\n", installed ? "true" : "false", rom_sha1.c_str());
    std::fprintf(f, "# Ask GitHub at start whether a newer release is out, and offer it on the title menu\n");
    std::fprintf(f, "CheckForUpdates = %s\n\n", check_updates ? "true" : "false");
    std::fprintf(f, "[Video]\n");
    std::fprintf(f, "# Auto (match window) | 4:3 | 16:9 | 16:10 | 21:9 | W:H\n");
    if (viewport.aspect == AspectMode::Custom) std::fprintf(f, "AspectRatio = %.4f\n", viewport.custom_aspect);
    else std::fprintf(f, "AspectRatio = %s\n", aspect_name(viewport.aspect));
    std::fprintf(f, "# true: levels render extra columns (or rows, for frames taller than 4:3) to fill\n");
    std::fprintf(f, "# the aspect ratio, from 1.24:1 (320x240) to 2:1 (480x224); false: original 4:3\n");
    std::fprintf(f, "Widescreen = %s\n", widescreen ? "true" : "false");
    std::fprintf(f, "# true: in widescreen levels, the HUD keeps to the left edge of the picture\n");
    std::fprintf(f, "WidescreenHud = %s\n", wide_hud ? "true" : "false");
    std::fprintf(f, "# true: as a level starts, the characters glide to their start point (the picture\n");
    std::fprintf(f, "# only); false: they jump there, as in the original\n");
    std::fprintf(f, "SmoothStart = %s\n", smooth_start ? "true" : "false");
    std::fprintf(f, "# The menu's font: Game (read from your ROM) | Pixel (the bundled pixel face)\n");
    std::fprintf(f, "MenuFont = %s\n", menu_game_font ? "Game" : "Pixel");
    std::fprintf(f, "# Behind the menu, pictures of the game's zones made from your ROM: Cycle (each in\n");
    std::fprintf(f, "# turn) | WorldEntrance | IsolatedIsland | BotanicBase | MarinaMadness | SpeedSlider |\n");
    std::fprintf(f, "# AmazingArena | TechnoTower (that one only) | Plain (no picture)\n");
    std::fprintf(f, "MenuBackground = %s\n", parse_menu_background(menu_background).c_str());
    std::fprintf(f, "# The menu's rows, letters and touch targets: Auto (Large on phones and tablets,\n");
    std::fprintf(f, "# Normal elsewhere) | Normal | Large | ExtraLarge\n");
    std::fprintf(f, "MenuSize = %s\n", menu_size_name(menu_size));
    std::fprintf(f, "# Integer | Fit | Stretch\nScaling = %s\n", scale_name(viewport.scale));
    std::fprintf(f, "# Nearest | Linear\nFilter = %s\n", linear_filter ? "Linear" : "Nearest");
    std::fprintf(f, "# Windowed | Borderless | Fullscreen\nWindowMode = %s\n", window_mode_name(window_mode));
    std::fprintf(f, "WindowScale = %d\nVSync = %s\n", window_scale, vsync ? "true" : "false");
    std::fprintf(f, "# A small counter in the top right corner: frames shown and emulated per second,\n");
    std::fprintf(f, "# and the emulation time per frame in ms (average and worst over the last second)\n");
    std::fprintf(f, "ShowFps = %s\n\n", show_fps ? "true" : "false");
    std::fprintf(f, "[Audio]\nEnabled = %s\nVolume = %d\n", audio ? "true" : "false", volume);
    std::fprintf(f, "# Music from files in Mods/Music (e.g. 05.wav), in percent of Volume\n");
    std::fprintf(f, "ModMusicVolume = %d\n", mod_music_volume);
    std::fprintf(f, "# The game's music and its sound effects, in percent of Volume\n");
    std::fprintf(f, "MusicVolume = %d\nEffectsVolume = %d\n\n", music_volume, effects_volume);
    std::fprintf(f, "[Cheats]\n# Built-in: rings, speed, chaosrings. Codes: Action Replay codes switched on, separated by\n");
    std::fprintf(f, "# commas, e.g. FFE009:63, FFE008:00+FFE009:63; CodesOff: those switched off. All of them are\n");
    std::fprintf(f, "# also in OPTIONS > EXTRAS > CHEATS (codes: CODES). Awards and time attack records are not\n");
    std::fprintf(f, "# earned with any cheat on.\n");
    std::string enabled, on_codes, off_codes;
    for (const auto& k : cheats) enabled += (enabled.empty() ? "" : ", ") + k;
    for (const auto& c : cheat_codes) {
        std::string& list = c.on ? on_codes : off_codes;
        list += (list.empty() ? "" : ", ") + c.code;
    }
    std::fprintf(f, "Enabled = %s\nCodes = %s\nCodesOff = %s\n\n", enabled.c_str(), on_codes.c_str(),
                 off_codes.c_str());
    std::fprintf(f, "[Achievements]\n# Local achievements from assets/achievements.ini (nothing leaves this machine)\n");
    std::fprintf(f, "Enabled = %s\n\n", achievements ? "true" : "false");
    std::fprintf(f, "[RetroAchievements]\n# Casual mode with your RetroAchievements account (OPTIONS > EXTRAS > RETROACHIEVEMENTS).\n");
    std::fprintf(f, "# The account's name and token are kept in a file of their own, not here.\n");
    std::fprintf(f, "Enabled = %s\n", ra_enabled ? "true" : "false");
    std::fprintf(f, "# Its pop-ups: Small or Normal, in the TopRight or BottomLeft corner\n");
    std::fprintf(f, "PopupSize = %s\n", ra_popup_small ? "Small" : "Normal");
    std::fprintf(f, "PopupCorner = %s\n\n", ra_popup_top_right ? "TopRight" : "BottomLeft");
    std::fprintf(f, "[Mods]\n# Write each graphic the game draws (Mega Drive tiles, 32X sprites) to Mods/Textures/Dump, for replacements\n");
    std::fprintf(f, "DumpGraphics = %s\n", dump_graphics ? "true" : "false");
    std::fprintf(f, "DumpLevels = %s\n", dump_levels ? "true" : "false");
    std::fprintf(f, "# Mod packs (folders in Mods with a mod.ini, docs/MOD_PACKS.md), by folder name: their order,\n");
    std::fprintf(f, "# highest priority first, and the ones turned off (also OPTIONS > EXTRAS > MODS). LooseFiles:\n");
    std::fprintf(f, "# whether Mods/Textures, Mods/Music, ... are used; they always come before every pack.\n");
    std::fprintf(f, "Order = %s\n", mod_packs::join_list(mod_order.order).c_str());
    std::fprintf(f, "Disabled = %s\n",
                 mod_packs::join_list(std::vector<std::string>(mod_order.disabled.begin(), mod_order.disabled.end())).c_str());
    std::fprintf(f, "LooseFiles = %s\n", mod_order.loose ? "true" : "false");
    std::fprintf(f, "# Built-in mods turned on, all off by default (docs/MOD_PACKS.md): %s\n", mod_packs::kChaosForms);
    std::fprintf(f, "BuiltIn = %s\n\n",
                 mod_packs::join_list(std::vector<std::string>(mod_order.builtin_on.begin(), mod_order.builtin_on.end())).c_str());
    std::fprintf(f, "[Input]\n# Auto | On | Off\nTouchControls = %s\n", touch == TouchMode::On ? "On" : touch == TouchMode::Off ? "Off" : "Auto");
    std::fprintf(f, "SixButtonPad = %s\n", six_button ? "true" : "false");
    std::fprintf(f, "# Controller rumble when an enemy is defeated, you are hurt or lose rings, or the ring\n");
    std::fprintf(f, "# tether is pulled hard (not in the original game): Off | Light | Strong\n");
    std::fprintf(f, "Rumble = %s\n", rumble::level_name(rumble::Level(std::clamp(rumble, 0, rumble::kLevelCount - 1))));
    std::fprintf(f, "# The touch directions as a joystick instead of a d-pad\nTouchStick = %s\n", touch_stick ? "true" : "false");
    std::fprintf(f, "# Classic (every button) | SonicCD (one big jump button, as in Sonic CD's mobile version)\nTouchLayout = %s\n",
                 touch_sonic_cd ? "SonicCD" : "Classic");
    std::fprintf(f, "# How opaque the touch controls are, percent: at rest, and held\nTouchOpacity = %d\nTouchPressedOpacity = %d\n",
                 touch_opacity, touch_pressed_opacity);
    std::fprintf(f, "# Who drives each player: keyboard | pad1..padN | none\n");
    std::fprintf(f, "# (players 3 and on: VS RACE on one screen only)\n");
    for (int p = 0; p < kVsMaxPlayers; ++p) std::fprintf(f, "Device%d = %s\n", p + 1, device[p].c_str());
    std::fprintf(f, "# Gamepad button that opens this menu (the emulated pad uses every other one):\n");
    std::fprintf(f, "# leftstick | rightstick | guide | touchpad | misc1 | back (SELECT, the pad's unused MODE)\n");
    std::fprintf(f, "# | back+start (SELECT and START together; START alone still pauses)\n");
    std::fprintf(f, "MenuButton = %s\n", menu_button.c_str());
    std::fprintf(f, "# Fast-forward: a key, a gamepad button (leftstick | rightstick | guide | touchpad | misc1 |\n");
    std::fprintf(f, "# lefttrigger | righttrigger | none),\n");
    std::fprintf(f, "# an on-screen button, Hold | Toggle, and 2x | 4x | Max. Never during a time attack run.\n");
    std::fprintf(f, "FastForwardKey = %s\nFastForwardButton = %s\nTouchFastForward = %s\n", ff_key.c_str(),
                 ff_button.c_str(), touch_ff ? "true" : "false");
    std::fprintf(f, "FastForwardMode = %s\nFastForwardSpeed = %s\n", fast_forward_mode_name(ff_mode),
                 fast_forward_speed_name(ff_speed));
    std::fprintf(f, "# Save states and rewind: keys for quick save, quick load, the next slot and rewind\n");
    std::fprintf(f, "# (held), gamepad buttons (as FastForwardButton), an on-screen rewind button. None of\n");
    std::fprintf(f, "# them work during a time attack run or with the menu open.\n");
    std::fprintf(f, "SaveStateKey = %s\nLoadStateKey = %s\nStateSlotKey = %s\nRewindKey = %s\n", state_save_key.c_str(),
                 state_load_key.c_str(), state_slot_key.c_str(), rewind_key.c_str());
    std::fprintf(f, "SaveStateButton = %s\nLoadStateButton = %s\nRewindButton = %s\nTouchRewind = %s\n",
                 state_save_button.c_str(), state_load_button.c_str(), rewind_button.c_str(),
                 touch_rewind ? "true" : "false");
    for (const auto& [b, k] : keys) std::fprintf(f, "Key.%s = %s\n", b.c_str(), k.c_str());
    for (const auto& [b, k] : keys2) std::fprintf(f, "Key2.%s = %s\n", b.c_str(), k.c_str());
    for (const auto& [b, k] : pads) std::fprintf(f, "Pad.%s = %s\n", b.c_str(), k.c_str());
    for (const auto& [b, k] : pads2) std::fprintf(f, "Pad2.%s = %s\n", b.c_str(), k.c_str());
    // Player 3's and on only where they were changed.
    Config fresh;
    fresh.set_defaults();
    for (int p = 2; p < kVsMaxPlayers; ++p) {
        for (const auto& [b, k] : keys_of(p))
            if (const auto it = fresh.keys_of(p).find(b); it == fresh.keys_of(p).end() || it->second != k)
                std::fprintf(f, "Key%d.%s = %s\n", p + 1, b.c_str(), k.c_str());
        for (const auto& [b, k] : pads_of(p))
            if (const auto it = fresh.pads_of(p).find(b); it == fresh.pads_of(p).end() || it->second != k)
                std::fprintf(f, "Pad%d.%s = %s\n", p + 1, b.c_str(), k.c_str());
    }
    std::fprintf(f, "\n[Extras]\n# Rewind: keep the last minute of play to step back through (the rewind key)\n");
    std::fprintf(f, "Rewind = %s\n# The save state slot quick save and quick load use, 1-%d (States/ in this folder)\n",
                 rewind ? "true" : "false", kStateSlots);
    std::fprintf(f, "StateSlot = %d\n", state_slot);
    std::fprintf(f, "\n[Lobby]\n# Story mode: choose the partner and the time of day instead of the Combi Catcher and the clock.\n");
    std::fprintf(f, "# Partner: -1 the catcher's, else 0 Mighty 2 Knuckles 3 Charmy 4 Vector 5 Bomb 6 Heavy 7 Espio;\n");
    std::fprintf(f, "# -2 none (the attractions played as with [Tether] Partner = Solo, whatever that says).\n");
    std::fprintf(f, "# Time: -1 the game's own, else 0 morning 1 day 2 sunset 3 night.\n");
    std::fprintf(f, "Shortcuts = %s\nPartner = %d\nTime = %d\n", lobby_shortcuts ? "true" : "false", lobby_partner,
                 lobby_time);
    std::fprintf(f, "\n[Tether]\n# The Combi Ring, in the five attractions' levels (not TIME ATTACK).\n");
    std::fprintf(f, "# Strength: Normal, Weak or Strong (the pull halved, or half as strong again).\n");
    std::fprintf(f, "# Partner (one player): Normal; Follow (the tether pulls only the partner, unless you hold it);\n");
    std::fprintf(f, "# Solo (no partner; hold CALL for half a second to bring it back for the rest of that life).\n");
    std::fprintf(f, "Strength = %s\nPartner = %s\n",
                 tether::kStrengthNames[std::clamp(tether_strength, 0, tether::kStrengthCount - 1)],
                 tether::kPartnerNames[std::clamp(tether_partner, 0, tether::kPartnerCount - 1)]);
    std::fprintf(f, "\n[Physics]\n# How the characters run, jump and roll, in the five attractions' levels\n");
    std::fprintf(f, "# (not TIME ATTACK or VS RACE): Original, or S3K (Sonic 3 & Knuckles' rules).\n");
    std::fprintf(f, "Mode = %s\n", physics == int(physics::Mode::S3K) ? "S3K" : "Original");
    std::fprintf(f, "\n[MusicPlayer]\n# When a track ends: 0 play it again, 1 stop, 2 the next track.\n");
    std::fprintf(f, "# FadeAfter: seconds a track plays before it fades out when Repeat is 1 or 2 (0: never).\n");
    std::fprintf(f, "Repeat = %d\nFadeAfter = %d\n", music_repeat, music_fade_after);
    std::fprintf(f, "\n[Speedrun]\n# Overlays drawn over the picture (docs/SPEEDRUN.md): the run's timer, its splits\n");
    std::fprintf(f, "# (best kept in Splits/ in this folder) and the pads' buttons. Corners: TopLeft TopRight\n");
    std::fprintf(f, "# BottomLeft BottomRight. Compare: Real or Game (time). Keys: SDL key names.\n");
    std::fprintf(f, "Timer = %s\nSplits = %s\nCompare = %s\nInputDisplay = %s\n", sr_timer ? "true" : "false",
                 sr_splits ? "true" : "false", sr_compare_game ? "Game" : "Real", sr_input ? "true" : "false");
    std::fprintf(f, "TimerCorner = %s\nInputCorner = %s\nOpacity = %d\nStartKey = %s\nResetKey = %s\n",
                 sr_timer_corner.c_str(), sr_input_corner.c_str(), sr_opacity, sr_start_key.c_str(),
                 sr_reset_key.c_str());
    std::fprintf(f, "\n[Netplay]\n# Online two-player (docs/NETPLAY.md): the UDP port to host on, the address last joined\n");
    std::fprintf(f, "# (host:port), and frames of input delay, 0-4 (more: fewer rollbacks, slower controls).\n");
    std::fprintf(f, "Port = %d\nAddress = %s\nInputDelay = %d\n", netplay_port, netplay_address.c_str(), netplay_delay);
    std::fprintf(f, "\n[VsRace]\n# The last VS RACE set up (docs/VS_RACE.md): LOCAL (split screen) or online, the stage and\n");
    std::fprintf(f, "# each player's team (the game's own values), the split screen: Auto, Stacked or SideBySide.\n");
    std::fprintf(f, "Online = %s\nPlace = %d\nLevel = %d\nTime = %d\n", vs_online ? "true" : "false", vs_place, vs_level,
                 vs_time);
    for (int p = 0; p < kVsMaxPlayers; ++p)
        std::fprintf(f, "Player%d = %d\nPartner%d = %d\n", p + 1, vs_player[p], p + 1, vs_combi[p]);
    std::fprintf(f, "# How many play: LOCAL 2-%d; online, how many on this device, and for how many the host opens it.\n",
                 kVsMaxPlayers);
    std::fprintf(f, "PlayersOnOneScreen = %d\nPlayersHereOnline = %d\nHostForUpTo = %d\n", vs_players, vs_here, vs_up_to);
    std::fprintf(f, "Layout = %s\n", vs_race::layout_key(vs_race::Layout(vs_layout)));
    std::fprintf(f, "# The rules (online, the host's count): EndsWhen is AfterFirst (ten seconds after it is decided),\n");
    std::fprintf(f, "# FirstFinishes or BothFinish. Names: up to 12 letters, digits and - . ! ? (online, the first ones are this device's).\n");
    std::fprintf(f, "Pausing = %s\nEndsWhen = %s\nBosses = %s\nHitWithNoRingsLoses = %s\n", vs_pause ? "true" : "false",
                 vs_race::end_rule_key(vs_race::EndRule(vs_end)), vs_bosses ? "true" : "false",
                 vs_ringless ? "true" : "false");
    for (int p = 0; p < kVsMaxPlayers; ++p) std::fprintf(f, "Name%d = %s\n", p + 1, vs_name[p].c_str());
    std::fprintf(f, "ShowNames = %s\n", vs_show_names ? "true" : "false");
    std::fprintf(f, "\n[TimeAttack]\n# The last run set up in the front end. Values are the game's own.\n");
    std::fprintf(f, "Place = %d\nLevel = %d\nTime = %d\nPlayer = %d\nCombi = %d\nTwoPlayers = %s\n",
                 ta_place, ta_level, ta_time, ta_player, ta_combi, ta_two_players ? "true" : "false");
    std::fprintf(f, "# The ghost a run races: OFF, BEST (the stage's fastest kept) or LAST (Ghosts/ in this folder)\n");
    std::fprintf(f, "Ghost = %s\n", ghost::mode_name(ghost::Mode(ta_ghost)));
    std::fprintf(f, "# Best times, in level-clock frames at 60 Hz (Best.<place>.<level>)\n");
    for (const auto& [k, v] : ta_best) std::fprintf(f, "Best.%s = %d\n", k.c_str(), v);
    std::fprintf(f, "\n[LevelSelect]\n# The last level started from LEVEL SELECT (no clock, no records, no saving).\n");
    std::fprintf(f, "# Values are the game's own, as [TimeAttack]; Place 9 is the bonus stage, 10 a special stage.\n");
    std::fprintf(f, "Place = %d\nLevel = %d\nTime = %d\nPlayer = %d\nCombi = %d\nTwoPlayers = %s\n",
                 ls_place, ls_level, ls_time, ls_player, ls_combi, ls_two_players ? "true" : "false");
    std::fprintf(f, "# NoPartner: play alone, as [Tether] Partner = Solo (one player, the five attractions only).\n");
    std::fprintf(f, "NoPartner = %s\n", ls_no_partner ? "true" : "false");
    std::fprintf(f, "\n[Debug]\nOverlay = %s\nUseRecompiledCode = %s\n", debug_overlay ? "true" : "false", use_recompiled ? "true" : "false");
    std::fclose(f);
    return true;
}

std::string best_key(int place, int level) {
    return std::to_string(place) + "." + std::to_string(level);
}

int best_time(const Config& c, int place, int level) {
    auto it = c.ta_best.find(best_key(place, level));
    return it == c.ta_best.end() ? 0 : it->second;
}

bool record_best(Config& c, int place, int level, int frames) {
    if (frames <= 0) return false;
    const int had = best_time(c, place, level);
    if (had && had <= frames) return false;
    c.ta_best[best_key(place, level)] = frames;
    return true;
}

} // namespace chaotix
