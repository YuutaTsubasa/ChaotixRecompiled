// See time_attack.h.
#include "frontend/time_attack.h"
#include "runtime/system.h"

namespace chaotix::time_attack {

namespace {

unsigned rd16(const Machine& m, uint32_t off) {
    return unsigned(m.wram[off] << 8 | m.wram[off + 1]);
}
uint32_t rd32(const Machine& m, uint32_t off) {
    return uint32_t(m.wram[off] << 24 | m.wram[off + 1] << 16 | m.wram[off + 2] << 8 |
                    m.wram[off + 3]);
}

} // namespace

int hud_frames(unsigned hud) {
    return int((hud >> 12) * 3600u + ((hud >> 6) & 0x3Fu) * 60u + (hud & 0x3Fu));
}

void Run::begin(const stage_select::Request& r, bool through) {
    running = true;
    through_bonus = through;
    away = false;
    request = r;
    time = 0;
    started = false;
    finished = false;
    settling = 0;
    goal_was_set = false;
    have_start = false;
    climbing = 0;
    last_since = 0;
}

bool Run::update(const Machine& m) {
    // Not yet: the request is applied at the game's mode dispatcher, and until
    // it is, the zone and level are still whatever came before.
    if (!running || m.stage_pending) return false;
    if (through_bonus && started && have_start) {
        // In the bonus stage (the WORLD ENTRANCE 3 of its load included):
        // nothing to follow until the player is back in the level.
        away = (rd32(m, kSceneRoutine) & 0xFFFFFF) == kBonusRoutine;
        if (away) return false;
    }
    if (rd16(m, 0xDFF2) == request.place && rd16(m, 0xDFF4) == request.level) {
        // Whether this level has a clock: FFE052 climbing steadily says that
        // play has begun (a single reading can be left over, see
        // stage_select.h).
        const unsigned since = rd16(m, stage_select::kSinceStart);
        climbing = (since && since == last_since + 1) ? climbing + 1 : 0;
        last_since = since;
        if (climbing >= stage_select::kCalibrationFrames) have_start = true;

        if (!started) {
            started = true;
            goal_was_set = m.wram[stage_select::kReachedGoal] != 0;
        }

        if (finished && settling <= 0) return false;   // the time is settled

        const bool goal = m.wram[stage_select::kReachedGoal] != 0;
        if (!goal) goal_was_set = false;   // cleared: an arrival can count again
        if (!finished && goal && !goal_was_set) {
            finished = true;
            settling = stage_select::kGoalSettle;
        }
        if (finished) --settling;

        if (!have_start) return false;   // the level has not begun counting
        // The game's own clock. It stands still in a pause and at the goal.
        time = hud_frames(rd16(m, kHudClock)) + stage_select::kHudLag;
        return false;
    }
    if (!started) return false;   // still on its way in
    running = false;
    return true;
}

} // namespace chaotix::time_attack
