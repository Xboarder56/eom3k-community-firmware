#include "util/motor_watchdog.h"

bool motor_watchdog_check(motor_watchdog_t* wd, uint32_t now_ms, uint32_t step_ms, bool motor_on) {
    if (!motor_on || !wd->watching || step_ms != wd->step_ms) {
        wd->watching = motor_on;
        wd->step_ms = step_ms;
        wd->since_ms = now_ms;
        return false;
    }
    if (now_ms - wd->since_ms < MOTOR_WATCHDOG_MS) return false;
    wd->since_ms = now_ms;
    return true;
}
