#ifndef __system__diagnostics_h
#define __system__diagnostics_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "util/cpu_use.h"

/**
 * Health figures for getState. Every read here is cheap: no card or bus access, no lock held for
 * longer than a few instructions, and nothing the control loop waits for.
 */

/** esp_reset_reason() as a name: "poweron", "panic", "task_wdt", "brownout", "sw", ... */
const char* diagnostics_reset_reason(void);

/**
 * Main control task only, once per pass of its loop: `sample_ms` is the time of the last control
 * step (orgasm_control_get_last_update_ms()). A few instructions; the lock is taken only when a
 * step is new (about 35 times a second).
 */
void diagnostics_control_step(uint32_t sample_ms);

/**
 * The longest gap between two control steps since the first one (or since the last reset), ms,
 * and the millis of the step that ended it (0 if none yet). Any task.
 */
void diagnostics_control_gap(uint32_t* max_gap_ms, uint32_t* max_at_ms);

/** Start measuring the longest gap afresh, and that of the plugin task's passes. Any task. */
void diagnostics_control_gap_reset(void);

/**
 * Plugin task only, at the start of every pass of its loop. With diagnostics_plugin_gap(): the longest
 * time from one pass to the next, which is how long a toy's write that another task queued can have
 * waited for this task (doc/IDF61.md, "Tasks and cores": it runs when the main task sleeps). Measured
 * from the control loop's first step on, as the longest control gap is. A few instructions under the
 * lock of diagnostics_control_step().
 */
void diagnostics_plugin_pass(void);

/** That longest time, ms, and the millis of the pass that ended it (0 if none yet). Any task. */
void diagnostics_plugin_gap(uint32_t* max_gap_ms, uint32_t* max_at_ms);

/** The main control task and the plugin task, once created (app_main). */
void diagnostics_set_tasks(void* main_task, void* plugin_task);

/**
 * The least free stack there has been, in bytes, of the main control task (which also runs the
 * HAL and UI ticks) and the plugin task: -1 for a task not created yet. And of the task calling
 * this (the httpd task, for a WebSocket command). uxTaskGetStackHighWaterMark() on ESP-IDF counts
 * in bytes (StackType_t is uint8_t). It scans the task's unused stack for the fill pattern: a few
 * microseconds, no lock.
 */
void diagnostics_stacks(int32_t* main_bytes, int32_t* plugin_bytes, int32_t* current_bytes);

#define DIAGNOSTICS_CORE_ANY (-1)  // may still run on either core
#define DIAGNOSTICS_CORE_NONE (-2) // not created yet

/**
 * The core each of these tasks is bound to, 0 or 1 (doc/IDF61.md, "Tasks and cores": the main control
 * task and the plugin task belong on core 1, the web server's on core 0), or one of the two values
 * above. `current_core`: of the task calling this, as for diagnostics_stacks(). A read of one word
 * per task, no lock.
 */
void diagnostics_cores(int8_t* main_core, int8_t* plugin_core, int8_t* current_core);

#define DIAGNOSTICS_CPU_SAMPLE_MS 5000

/** Main task, every DIAGNOSTICS_CPU_SAMPLE_MS: how busy the processor was since the last call. */
void diagnostics_cpu_sample(void);

/**
 * How busy the processor is, percent of a core. false: not known yet (the first seconds), or never
 * (a build that does not count, ESP-IDF 4.4). diagnostics_control_gap_reset() forgets the highest
 * values too. Any task.
 */
bool diagnostics_cpu(cpu_use_t* out);

#ifdef __cplusplus
}
#endif

#endif
