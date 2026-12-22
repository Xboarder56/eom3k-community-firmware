#ifndef __util__plugin_errors_h
#define __util__plugin_errors_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Does the plugin that has the motor still run it? (2.1.3) Header only, no device dependencies, so
 * the native tests and the replay tool use it as it is.
 *
 * A handler ends at its first error, so a plugin whose handler fails on every "tick" may never get
 * to set_motor_speed again, and the motor keeps its last speed. The rule: its errors have kept
 * coming, never more than PLUGIN_ERRORS_GAP_MS apart, for PLUGIN_ERRORS_MS, and no motor speed was
 * set in that time. One error, errors now and then, or errors in a plugin that goes on setting the
 * speed, never count.
 */
#define PLUGIN_ERRORS_MS 5000UL
#define PLUGIN_ERRORS_GAP_MS 1000UL

typedef struct {
    bool failing;
    uint32_t first_ms; // the first error of the run
    uint32_t last_ms;
} plugin_errors_t;

/** The plugin raised an error. @return true if it no longer runs the motor. The run ends then. */
static inline bool plugin_errors_add(plugin_errors_t* e, uint32_t now_ms) {
    if (!e->failing || now_ms - e->last_ms > PLUGIN_ERRORS_GAP_MS) e->first_ms = now_ms;
    e->failing = true;
    e->last_ms = now_ms;
    if (now_ms - e->first_ms < PLUGIN_ERRORS_MS) return false;
    e->failing = false;
    return true;
}

/** A motor speed was set, or the plugin that has the motor changed. */
static inline void plugin_errors_clear(plugin_errors_t* e) {
    e->failing = false;
}

#ifdef __cplusplus
}
#endif

#endif
