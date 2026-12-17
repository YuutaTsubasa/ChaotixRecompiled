// chaotix_headless's VS RACE modes (issue #203): see vs_race_headless.cpp.
#pragma once

namespace chaotix {

// Whether the command line asks for a VS RACE run (any --vs-* option).
bool is_vs_headless(int argc, char** argv);
int vs_headless_main(int argc, char** argv);

} // namespace chaotix
