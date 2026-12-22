#ifndef __util__motor_watchdog_h
#define __util__motor_watchdog_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * The motor watchdog's decision (2.1.3): has the motor been on for MOTOR_WATCHDOG_MS without a
 * control step? No device dependencies, for the native tests; src/system/motor_watchdog.c holds
 * the timer that asks and the stop.
 *
 * The time counts from the last control step, or from when the motor was last seen off if that is
 * later: a motor switched on while the control loop is held up, or in the pass that ends a long
 * wait with the motor off, gets the whole time and is not stopped for the wait before it.
 */
#define MOTOR_WATCHDOG_MS 5000UL

typedef struct {
    bool watching;     // the motor was on at the last check
    uint32_t step_ms;  // the control step seen last
    uint32_t since_ms; // counts from here
} motor_watchdog_t;

#define MOTOR_WATCHDOG_INIT { false, 0, 0 }

/**
 * Ask at a steady pace, well under MOTOR_WATCHDOG_MS.
 * @param now_ms   the time now; wraps of the 32-bit time are taken
 * @param step_ms  the time of the last control step (orgasm_control_get_last_update_ms())
 * @param motor_on the device's own motor is on
 * @return true if the motor must be stopped. The time then starts again.
 */
bool motor_watchdog_check(motor_watchdog_t* wd, uint32_t now_ms, uint32_t step_ms, bool motor_on);

#ifdef __cplusplus
}
#endif

#endif
