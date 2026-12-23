#ifndef __util__cpu_use_h
#define __util__cpu_use_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * How busy the processor is (getState `cpu`), from the kernel's own count of the microseconds each
 * task has run. No device dependencies, for the native tests; src/system/diagnostics.c holds the
 * device's one, feeds it every few seconds and has the lock.
 */
enum {
    CPU_USE_CORE0 = 0, // the network side (doc/IDF61.md, "Tasks and cores")
    CPU_USE_CORE1,     // the control loop and the plugins
    CPU_USE_MAIN,      // of core 1: the control loop's task
    CPU_USE_PLUGIN,    // of core 1: the plugin task
    CPU_USE_COUNT,
};

typedef struct {
    bool started;
    bool valid; // `now` and `most` hold something
    uint32_t last_us;
    uint32_t last[CPU_USE_COUNT];
    uint8_t now[CPU_USE_COUNT];  // percent of one core, over the last interval
    uint8_t most[CPU_USE_COUNT]; // the highest of these since the start or the last reset
} cpu_use_t;

#define CPU_USE_INIT { 0 }

/**
 * `counts`: for the two cores the microseconds their idle task has run, for the two tasks those they
 * have run themselves. All counts and the time may wrap. The kernel counts a task when it is
 * switched out, so an interval should be much longer than a task runs in one go: seconds.
 */
void cpu_use_sample(cpu_use_t* use, uint32_t now_us, const uint32_t counts[CPU_USE_COUNT]);

/** Forget the highest values; they start again from the last interval's. */
void cpu_use_reset(cpu_use_t* use);

#ifdef __cplusplus
}
#endif

#endif
