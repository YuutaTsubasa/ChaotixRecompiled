// How many players a VS RACE has at most (issue #203, docs/VS_RACE.md), on one
// screen and online together: one constant, for the settings, the menu, the
// referee, the split screen and the link. Nothing else counts to it (the wire
// format carries the numbers it uses in a byte each).
#pragma once

namespace chaotix {

constexpr int kVsMaxPlayers = 4;

} // namespace chaotix
