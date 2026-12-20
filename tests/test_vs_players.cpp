// VS RACE's players on one screen (issue #203) without the ROM: who plays with
// what (input/device_assign.h), the threads their games run on
// (frontend/vs_crew.h), and their sound together. Their settings:
// test_vs_settings.cpp.
#include "frontend/vs_crew.h"
#include "frontend/vs_race.h"
#include "input/device_assign.h"
#include "test_framework.h"

#include <atomic>
#include <string>
#include <vector>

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
