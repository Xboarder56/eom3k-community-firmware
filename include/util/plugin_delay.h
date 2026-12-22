#ifndef __util__plugin_delay_h
#define __util__plugin_delay_h

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Longest wait of one delay() call of a plugin, ms (src/actions/system.c). A feature plugin's
 * handlers run on the main task, so its delay holds up the control loop: no limit check, no buttons.
 * A Bluetooth driver's "tick" runs on the plugin task, but its speed_change and other event
 * handlers run on the task that sends the event, the control loop's, and wait for the plugin's lock
 * while its "tick" is in a delay: the same cap.
 */
#define PLUGIN_DELAY_MAX_MS 100

/** The wait for delay(ms). Below 0: none (a negative tick count would wait for months). */
static inline int plugin_delay_ms(int ms) {
    if (ms < 0) return 0;
    return ms > PLUGIN_DELAY_MAX_MS ? PLUGIN_DELAY_MAX_MS : ms;
}

#ifdef __cplusplus
}
#endif

#endif
