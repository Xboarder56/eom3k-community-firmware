#ifndef __util__pressure_fault_h
#define __util__pressure_fault_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Pressure sensor fault filter (2.1.3). Header only, no device dependencies, so the native tests
 * and the replay tool use it as it is.
 *
 * The ESP-IDF 6.1 HAL returns EOM_HAL_PRESSURE_FAULT (above EOM_HAL_PRESSURE_MAX) when the ADC
 * could not take a single sample. Before it did, it returned 0, which reads as "far below the
 * baseline": arousal never rose and the motor kept running. The IDF 4.4 HAL never returns it.
 *
 * A faulted reading is never used as a pressure: the control step keeps the last good one and
 * leaves the reading out of arousal, the average, detection, calibration and the recording's
 * pressure columns. One faulted reading on its own changes nothing else. When the readings have
 * been faulted for PRESSURE_FAULT_TRIP_MS (and at least PRESSURE_FAULT_TRIP_MIN_READINGS of them
 * in a row), the fault is active: the control code stops the motor. It clears after
 * PRESSURE_FAULT_RECOVER_MS of good readings in a row; nothing restarts by itself then.
 *
 * Only faulted readings IN A ROW trip it: any good reading starts the count again. A sensor that
 * fails intermittently, with a good reading every second or third step, never trips it, however
 * long that lasts. Its faulted readings are still left out (the last good one is used), so arousal
 * runs on the good readings, a third to a half of the usual rate; the recording marks each faulted
 * step sensor_fault. Deliberate: a good reading is a real pressure, and the stop is for the case
 * where there is none at all.
 *
 * Time, not a count of control steps: update_frequency_hz is a setting (default 50, a step about
 * every 21-28 ms; at 100 Hz about 11 ms), so a fixed count would mean 2-3 times as long on one
 * device as on another. The minimum count keeps one long step (the main loop blocked by a menu or
 * the card) from tripping it with only two readings.
 */

// The firmware also builds against Maus-Tec's IDF 4.4 HAL header, which has neither the fault
// value nor (in the replay tool's stand-in) the range. Same values as the HAL's eom-hal.h.
#ifndef EOM_HAL_PRESSURE_MAX
#define EOM_HAL_PRESSURE_MAX 0x0FFF
#endif
#ifndef EOM_HAL_PRESSURE_FAULT
#define EOM_HAL_PRESSURE_FAULT 0xFFFF
#endif

#define PRESSURE_FAULT_TRIP_MS 300UL
#define PRESSURE_FAULT_TRIP_MIN_READINGS 3U
#define PRESSURE_FAULT_RECOVER_MS 1000UL

typedef struct {
    // Faulted readings in a row, and the time of the first of them.
    uint32_t fault_run;
    unsigned long fault_since_ms;
    // Good readings in a row, and the time of the first of them.
    uint32_t good_run;
    unsigned long good_since_ms;
    // The fault is active (the motor was stopped for it), until it has recovered.
    bool active;
} pressure_fault_t;

#define PRESSURE_FAULT_INIT { 0, 0, 0, 0, false }

typedef enum {
    PRESSURE_FAULT_GOOD,      // a good reading: use it
    PRESSURE_FAULT_SKIP,      // a faulted reading: leave it out
    PRESSURE_FAULT_TRIPPED,   // a faulted reading, and the fault is now active: stop the motor
    PRESSURE_FAULT_RECOVERED, // a good reading (use it), and the fault is no longer active
} pressure_fault_result_t;

/** True if `reading` is not a pressure (the HAL's fault value, or anything out of range). */
static inline bool pressure_fault_is_fault(uint16_t reading) {
    return reading > EOM_HAL_PRESSURE_MAX;
}

/** One reading, taken at now_ms. Wrap-safe. */
static inline pressure_fault_result_t pressure_fault_update(
    pressure_fault_t* f, uint16_t reading, unsigned long now_ms
) {
    if (pressure_fault_is_fault(reading)) {
        f->good_run = 0;
        if (f->fault_run == 0) f->fault_since_ms = now_ms;
        if (f->fault_run < UINT32_MAX) f->fault_run++;
        if (!f->active && f->fault_run >= PRESSURE_FAULT_TRIP_MIN_READINGS &&
            now_ms - f->fault_since_ms >= PRESSURE_FAULT_TRIP_MS) {
            f->active = true;
            return PRESSURE_FAULT_TRIPPED;
        }
        return PRESSURE_FAULT_SKIP;
    }

    f->fault_run = 0;
    if (f->good_run == 0) f->good_since_ms = now_ms;
    if (f->good_run < UINT32_MAX) f->good_run++;
    if (f->active && now_ms - f->good_since_ms >= PRESSURE_FAULT_RECOVER_MS) {
        f->active = false;
        return PRESSURE_FAULT_RECOVERED;
    }
    return PRESSURE_FAULT_GOOD;
}

#ifdef __cplusplus
}
#endif

#endif
