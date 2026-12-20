// VS RACE's players in the settings file (issue #203). The settings are part
// of the frontend, so these only exist where that is built.
#include "frontend/config.h"
#include "test_framework.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace chaotix;

namespace {
std::string text_of(const std::string& path) {
    std::ifstream f(path);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
} // namespace

TEST(vs_settings, settings_of_every_player_round_trip) {
    const std::string path = "test_vs_players.ini";
    Config c;
    c.set_defaults();
    c.device[2] = "pad2";
    c.device[3] = "keyboard";
    c.keys_of(3)["a"] = "Q";
    c.pads_of(2)["b"] = "leftshoulder";
    c.vs_players = 4;
    c.vs_here = 2;
    c.vs_up_to = 3;
    c.vs_player[3] = 4;
    c.vs_combi[2] = 3;
    c.vs_name[3] = "MAC";
    CHECK(c.save(path));
    // Only what was changed of players 3 and on is written.
    const std::string text = text_of(path);
    CHECK(text.find("Key4.a = Q") != std::string::npos);
    CHECK(text.find("Key4.b") == std::string::npos && text.find("Key3.") == std::string::npos);
    Config back;
    back.set_defaults();
    back.load(path);
    for (int p = 0; p < kVsMaxPlayers; ++p) {
        CHECK_STR(back.device[p], c.device[p]);
        CHECK(back.keys_of(p) == c.keys_of(p) && back.pads_of(p) == c.pads_of(p));
        CHECK_EQ(back.vs_player[p], c.vs_player[p]);
        CHECK_EQ(back.vs_combi[p], c.vs_combi[p]);
        CHECK_STR(back.vs_name[p], c.vs_name[p]);
    }
    CHECK_EQ(back.vs_players, 4);
    CHECK_EQ(back.vs_here, 2);
    CHECK_EQ(back.vs_up_to, 3);
    std::remove(path.c_str());
}

// A settings file naming a character there is not: the one there was stays.
TEST(vs_settings, settings_take_only_characters_there_are) {
    const std::string path = "test_vs_players_bad.ini";
    {
        std::ofstream f(path);
        f << "[VsRace]\nPlayer1 = 99\nPartner2 = -3\nPlayer3 = 1\n";
    }
    Config fresh, c;
    fresh.set_defaults();
    c.load(path);
    CHECK_EQ(c.vs_player[0], fresh.vs_player[0]);
    CHECK_EQ(c.vs_combi[1], fresh.vs_combi[1]);
    CHECK_EQ(c.vs_player[2], 1);
    std::remove(path.c_str());
}

TEST(vs_settings, a_settings_file_of_0_19_0_means_what_it_did) {
    const std::string path = "test_vs_players_old.ini";
    {
        std::ofstream f(path);
        f << "[Input]\nDevice1 = keyboard\nDevice2 = pad1\nKey.a = Q\nKey2.a = W\nPad.a = x\nPad2.a = y\n"
             "[VsRace]\nOnline = true\nPlace = 2\nLevel = 3\nTime = 4\nPlayer1 = 4\nPartner1 = 0\nPlayer2 = 7\nPartner2 = 2\n"
             "EndsWhen = BothFinish\nName1 = KNUX\nName2 = RGX-203\n";
    }
    Config c;
    c.set_defaults();
    c.load(path);
    CHECK_STR(c.device[0], "keyboard");
    CHECK_STR(c.device[1], "pad1");
    CHECK_STR(c.keys["a"], "Q");
    CHECK_STR(c.keys2["a"], "W");
    CHECK_STR(c.pads["a"], "x");
    CHECK_STR(c.pads2["a"], "y");
    CHECK(c.vs_online && c.vs_place == 2 && c.vs_level == 3 && c.vs_time == 4 && c.vs_end == 2);
    CHECK_EQ(c.vs_player[0], 4);
    CHECK_EQ(c.vs_combi[0], 0);
    CHECK_EQ(c.vs_player[1], 7);
    CHECK_EQ(c.vs_combi[1], 2);
    CHECK_STR(c.vs_name[0], "KNUX");
    CHECK_STR(c.vs_name[1], "RGX-203");
    // And what it does not have is a race of two, one on each device.
    CHECK_EQ(c.vs_players, 2);
    CHECK_EQ(c.vs_here, 1);
    CHECK_STR(c.device[2], "auto");
    // Out of range or no player's at all: nothing is written past the end.
    {
        std::ofstream f(path);
        f << "[Input]\nDevice0 = pad1\nDevice9 = pad1\nDevice99999999999 = pad1\nKey9.a = Q\nKeyX.a = Q\n"
             "[VsRace]\nPlayer0 = 1\nPlayer5 = 1\nName12345 = A\nPlayersOnOneScreen = 99\nPlayersHereOnline = -3\nHostForUpTo = 0\n";
    }
    Config odd;
    odd.set_defaults();
    odd.load(path);
    CHECK_EQ(odd.vs_players, kVsMaxPlayers);
    CHECK_EQ(odd.vs_here, 1);
    CHECK_EQ(odd.vs_up_to, 2);
    std::remove(path.c_str());
}
