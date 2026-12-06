#ifndef __util__inflation_h
#define __util__inflation_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Inflation check (inflation_target_percent). The resting pressure as a percentage of the
 * sensor's full scale, compared with a target, so that the plug can be inflated to about the same
 * level each session: the Arousal Limit means a different squeeze at a different inflation.
 *
 * - Percent: the resting pressure x 100 / 4095, rounded. The resting pressure is the control
 *   loop's averaged reading, smoothed further over INFLATION_TAU_MS, and taken only while the
 *   motor is off and has been off for INFLATION_SETTLE_MS (the motor's vibration raises the
 *   reading by about 1 %: the calibration card, 2026-12-04). That is manual mode with the motor
 *   off, automatic mode before the motor starts, and the cooldown after a stop.
 * - While the motor runs (or settles) the last at-rest percent is kept and the status is MOTOR.
 * - Status, with a target set: OK within INFLATION_TOLERANCE points of it, LOW below ("inflate a
 *   little"), HIGH above. The tolerance is a fixed margin (owner, 2026-12-06), not taken from
 *   anyone's data; with the smoothing it keeps the status from flickering at rest.
 * A clench at rest raises the percent like any pressure: read it relaxed.
 */

#define INFLATION_TOLERANCE 2
#define INFLATION_SETTLE_MS 1000
#define INFLATION_TAU_MS 2000
#define INFLATION_TARGET_MIN 50
#define INFLATION_TARGET_MAX 95

typedef enum {
    INFLATION_OFF = 0, // no target set
    INFLATION_OK,
    INFLATION_LOW,
    INFLATION_HIGH,
    INFLATION_MOTOR, // the motor runs or settles: percent is the last at-rest one (or none)
} inflation_status_t;

typedef struct {
    float level;           // smoothed resting pressure, sensor counts
    bool have;             // level holds an at-rest value
    bool started;          // still_since_ms is set
    bool resting;          // the last update was at rest
    uint32_t still_since_ms; // when the motor was last seen off after running (or the first update)
    uint32_t last_ms;
} inflation_t;

/** Pressure (0-4095) as a percentage of full scale, rounded, 0 to 100. */
uint8_t inflation_percent(uint16_t pressure);

/** The status for a percent against a target (0: off). */
inflation_status_t inflation_status(int percent, int target, bool resting);

/** "ok", "low", "high", "off" or "motor". */
const char* inflation_status_name(inflation_status_t status);

/** One control tick: the averaged pressure and whether the motor runs. */
void inflation_update(inflation_t* s, uint32_t now_ms, uint16_t pressure, bool motor_on);

/** The last at-rest percent; -1 when there is none yet. */
int inflation_get_percent(const inflation_t* s);

/** Status of s against target (0: off). */
inflation_status_t inflation_get_status(const inflation_t* s, int target);

#ifdef __cplusplus
}
#endif

#endif
