#include "util/cpu_use.h"

static uint8_t _percent(uint32_t part, uint32_t whole) {
    // A count that lags behind (a task that has not been switched out yet) catches up in the next
    // interval, which can then hold a little more than its own length.
    if (part >= whole) return 100;
    return (uint8_t)(((uint64_t)part * 100 + whole / 2) / whole);
}

void cpu_use_sample(cpu_use_t* use, uint32_t now_us, const uint32_t counts[CPU_USE_COUNT]) {
    uint32_t whole = now_us - use->last_us;
    if (use->started && whole > 0) {
        for (int i = 0; i < CPU_USE_COUNT; i++) {
            uint8_t percent = _percent(counts[i] - use->last[i], whole);
            if (i == CPU_USE_CORE0 || i == CPU_USE_CORE1) percent = 100 - percent; // from idle
            use->now[i] = percent;
            if (!use->valid || percent > use->most[i]) use->most[i] = percent;
        }
        use->valid = true;
    }
    use->started = true;
    use->last_us = now_us;
    for (int i = 0; i < CPU_USE_COUNT; i++) use->last[i] = counts[i];
}

void cpu_use_reset(cpu_use_t* use) {
    for (int i = 0; i < CPU_USE_COUNT; i++) use->most[i] = use->now[i];
}
