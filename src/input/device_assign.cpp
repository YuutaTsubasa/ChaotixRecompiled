// See device_assign.h.
#include "input/device_assign.h"

#include <cstdlib>

namespace chaotix::input {

std::vector<Devices> assign_devices(const std::string* device, int players, int pads) {
    std::vector<Devices> out(size_t(players > 0 ? players : 0));
    std::vector<bool> chosen(size_t(pads > 0 ? pads : 0), false);
    std::vector<size_t> autos;
    for (size_t p = 0; p < out.size(); ++p) {
        const std::string& d = device[p];
        if (d == "auto") autos.push_back(p);
        else if (d == "keyboard") out[p].keyboard = true;
        else if (d.rfind("pad", 0) == 0) {
            const int i = std::atoi(d.c_str() + 3) - 1;
            if (i < 0 || i >= pads) continue;
            out[p].pads.push_back(i);
            chosen[size_t(i)] = true;
        }
    }
    std::vector<int> free;
    for (int i = 0; i < pads; ++i)
        if (!chosen[size_t(i)]) free.push_back(i);
    for (size_t p : autos) out[p].keyboard = p < 2 || autos.size() == 1;
    if (autos.size() == 1) {
        out[autos[0]].pads = free;
        return out;
    }
    // Too few: the first with the keyboard does without.
    size_t next = free.size() < autos.size() && !autos.empty() && out[autos[0]].keyboard ? 1 : 0;
    for (size_t i = 0; i < free.size() && next < autos.size(); ++i, ++next) out[autos[next]].pads.push_back(free[i]);
    return out;
}

} // namespace chaotix::input
