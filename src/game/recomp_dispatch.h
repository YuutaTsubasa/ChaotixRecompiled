// Glue between the runtime and the statically recompiled game code.
#pragma once
#include "runtime/system.h"
#include <cstdint>
#include <set>
#include <string>
#include <utility>

namespace chaotix {

struct RecompStatus {
    bool active = false;
    std::string description;
};

// Installs generated-code executors on the machine. If no generated code was
// built (or enable == false) the reference interpreters are used.
RecompStatus install_recompiled_code(Machine& m, bool enable);

// Forgets every cached check of `m`'s SH-2 code in RAM (a machine that was
// replaced or copied into is checked again), and gives back the machine this
// was last called for (or installed last; null if none). Not needed to run
// several machines in turn or at the same time, each on one thread: what the
// generated code keeps is each machine's own (RecompState, runtime/system.h).
// Between m's frames only.
Machine* bind_recompiled_code(Machine& m);

void print_recomp_stats(const Machine& m);

// Whether generated code fast-forwards wait loops (on by default; the result
// is the same either way, recomp_api.h). For comparisons and tests.
void set_idle_skip(bool on);

struct DispatchSnapshot {
    bool recompiled = false;
    double m68k_native_pct = 0;
    double sh2_native_pct[2] = {0, 0};
};
DispatchSnapshot dispatch_snapshot(const Machine& m);

// Records executed basic-block entry points. The recompiler consumes this as
// additional entry points ("trace-guided" control-flow recovery), and RAM
// resident code is related back to its ROM source here.
class CoverageRecorder {
public:
    void attach(Machine& m);
    bool save(const std::string& path) const;
    size_t size() const { return entries_.size(); }

private:
    Machine* m_ = nullptr;
    std::set<std::pair<int, uint64_t>> entries_;  // (cpu, pc | bank << 32)
};

} // namespace chaotix
