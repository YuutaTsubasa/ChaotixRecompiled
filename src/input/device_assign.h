// Who plays with what (issue #203): the players' device settings ("auto",
// "keyboard", "pad1".."padN", "none") and the gamepads plugged in, as the
// devices each player has in a VS RACE on one screen.
//
// A chosen device is that player's. One player on AUTO has the keyboard (their
// own keys) and every gamepad nobody chose, as everywhere else in the program.
// Several on AUTO share those gamepads out, one each in order; when there are
// too few, the first of them goes without one, as they have the keyboard.
// Players 1 and 2 have keys of their own on AUTO; the others' are player 1's
// to begin with, so the keyboard is theirs only when chosen.
#pragma once
#include <string>
#include <vector>

namespace chaotix::input {

struct Devices {
    bool keyboard = false;
    std::vector<int> pads;   // from 0
    bool any() const { return keyboard || !pads.empty(); }
};

std::vector<Devices> assign_devices(const std::string* device, int players, int pads);

} // namespace chaotix::input
