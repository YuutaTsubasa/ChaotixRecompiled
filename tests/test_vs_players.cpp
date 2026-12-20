// VS RACE's players on one screen (issue #203) without the ROM: who plays with
// what (input/device_assign.h), the threads their games run on
// (frontend/vs_crew.h), their sound together, and their settings.
#include "frontend/config.h"
#include "frontend/vs_crew.h"
#include "frontend/vs_race.h"
#include "input/device_assign.h"
#include "test_framework.h"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace chaotix;

namespace {
// "k0" the keyboard and pad 1, "-" nothing, one for each player.
std::string who_has(std::vector<std::string> devices, int pads) {
    std::string s;
    for (const input::Devices& d : input::assign_devices(devices.data(), int(devices.size()), pads)) {
        std::string one = d.keyboard ? "k" : "";
        for (int p : d.pads) one += std::to_string(p);
        s += (s.empty() ? "" : " ") + (one.empty() ? "-" : one);
    }
    return s;
}

std::string text_of(const std::string& path) {
    std::ifstream f(path);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
} // namespace

TEST(vs_players, a_chosen_device_is_that_players) {
    CHECK_STR(who_has({"keyboard", "pad1", "pad3", "none"}, 3), "k 0 2 -");
    CHECK_STR(who_has({"pad1", "pad9"}, 2), "0 -");   // not plugged in
}

TEST(vs_players, one_on_auto_has_the_keyboard_and_every_pad_nobody_chose) {
    // As 0.19.0 had it with two players.
    CHECK_STR(who_has({"auto", "none"}, 2), "k01 -");
    CHECK_STR(who_has({"auto", "pad2"}, 3), "k02 1");
    CHECK_STR(who_has({"pad1", "auto"}, 3), "0 k12");
    CHECK_STR(who_has({"keyboard", "none", "auto"}, 1), "k - k0");
}

TEST(vs_players, several_on_auto_share_the_pads_out) {
    const std::vector<std::string> all(4, "auto");
    CHECK_STR(who_has(all, 4), "k0 k1 2 3");
    CHECK_STR(who_has(all, 5), "k0 k1 2 3");
    // One too few: player 1 has the keyboard, the others a pad each.
    CHECK_STR(who_has(all, 3), "k k0 1 2");
    CHECK_STR(who_has(all, 0), "k k - -");
    // A chosen pad is not shared out.
    CHECK_STR(who_has({"auto", "pad1", "auto", "auto"}, 4), "k1 0 2 3");
    CHECK_STR(who_has({"auto", "auto"}, 1), "k k0");
}

TEST(vs_players, the_crew_does_every_job_and_is_waited_for) {
    vs_race::Crew crew;
    crew.start(3);
    CHECK_EQ(crew.size(), 3);
    int count[3] = {};
    std::atomic<int> all{0};
    for (int round = 0; round < 500; ++round) {
        for (int i = 0; i < 3; ++i) crew.run(i, [&, i] { ++count[i], ++all; });
        crew.wait();
        CHECK_EQ(all.load(), (round + 1) * 3);
    }
    for (int c : count) CHECK_EQ(c, 500);
    // Stopping does what was asked first; without threads the job is done here.
    crew.run(0, [&] { ++all; });
    crew.stop();
    CHECK_EQ(all.load(), 1501);
    crew.run(0, [&] { ++all; });
    CHECK_EQ(all.load(), 1502);
    crew.wait();
}

TEST(vs_players, sounds_together_do_not_wrap_or_clip_hard) {
    CHECK_EQ(int(vs_race::mix(1234, 0)), 1234);
    CHECK_EQ(int(vs_race::mix(32767, 0)), 32767);      // player 1's alone is left as it is
    CHECK_EQ(int(vs_race::mix(10000, 5000)), 15000);
    CHECK_EQ(int(vs_race::mix(-10000, 5000)), -5000);
    int before = 0;
    for (int s = 0; s <= 4 * 32767; s += 97) {
        const int up = vs_race::mix(s / 4, s - s / 4), down = vs_race::mix(-(s / 4), -(s - s / 4));
        CHECK(up >= before && up <= 32767 && down == -up);
        before = up;
    }
    CHECK(before < 32767);   // four at full scale are still not at the edge
}

TEST(vs_players, settings_of_every_player_round_trip) {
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

TEST(vs_players, a_settings_file_of_0_19_0_means_what_it_did) {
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
