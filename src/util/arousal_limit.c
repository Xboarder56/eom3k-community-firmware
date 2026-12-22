#include "util/arousal_limit.h"
#include <limits.h>
#include <stdint.h>

int arousal_limit_floor(int limit, int floor_percent) {
    if (floor_percent <= 0) return AROUSAL_LIMIT_MIN;
    if (floor_percent > AROUSAL_LIMIT_FLOOR_PERCENT_MAX) floor_percent = AROUSAL_LIMIT_FLOOR_PERCENT_MAX;

    // 64-bit: the limit is at most 65535 from the config file, but nothing here relies on that.
    int64_t floor = (int64_t)limit * floor_percent / 100;
    return floor > AROUSAL_LIMIT_MIN ? (int)floor : AROUSAL_LIMIT_MIN;
}

int arousal_scale_permille(int clench, int ref_clench) {
    if (clench <= 0 || ref_clench <= 0) return AROUSAL_SCALE_ONE;
    // 64-bit: the inputs come from the config file, where they could be anything.
    int64_t permille = ((int64_t)clench * AROUSAL_SCALE_ONE + ref_clench / 2) / ref_clench;
    if (permille < AROUSAL_SCALE_MIN) return AROUSAL_SCALE_MIN;
    if (permille > AROUSAL_SCALE_MAX) return AROUSAL_SCALE_MAX;
    return (int)permille;
}

int arousal_scale_apply(int value, int permille) {
    if (permille == AROUSAL_SCALE_ONE) return value;
    if (value <= 0) return 0;
    if (permille < AROUSAL_SCALE_MIN) permille = AROUSAL_SCALE_MIN;
    if (permille > AROUSAL_SCALE_MAX) permille = AROUSAL_SCALE_MAX;
    int64_t scaled = ((int64_t)value * permille + AROUSAL_SCALE_ONE / 2) / AROUSAL_SCALE_ONE;
    if (scaled < 1) return 1;
    if (scaled > AROUSAL_SCALED_MAX) return AROUSAL_SCALED_MAX;
    return (int)scaled;
}

int arousal_scale_saved_for(int in_force, int permille, int current) {
    if (permille == AROUSAL_SCALE_ONE || in_force <= 0) return in_force;
    if (arousal_scale_apply(current, permille) == in_force) return current;
    if (permille < AROUSAL_SCALE_MIN) permille = AROUSAL_SCALE_MIN;
    if (permille > AROUSAL_SCALE_MAX) permille = AROUSAL_SCALE_MAX;
    int64_t saved = ((int64_t)in_force * AROUSAL_SCALE_ONE + permille / 2) / permille;
    if (saved < 1) return 1;
    if (saved > INT_MAX) return INT_MAX;
    return (int)saved;
}

int arousal_limit_effective(int limit, int offset, int floor_percent) {
    // The sum as it has always been taken, in int, written so that an absurd offset wraps round
    // by definition instead of by accident. (A sum that wraps comes out negative and gives the
    // floor: the motor stops sooner, which is the harmless side.)
    int effective = (int)((unsigned)limit + (unsigned)offset);
    int floor = arousal_limit_floor(limit, floor_percent);
    return effective >= floor ? effective : floor;
}

int arousal_limit_gate_base(int limit, int offset, int floor_percent) {
    // Only an offset that lowers the limit counts. With an offset of 0 or less this is exactly
    // arousal_limit_effective(), so nothing changes without a plugin.
    return arousal_limit_effective(limit, offset > 0 ? 0 : offset, floor_percent);
}
