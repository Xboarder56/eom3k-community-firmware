#ifndef __util__motor_speed_range_h
#define __util__motor_speed_range_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Motor Min Speed may not be above Motor Max Speed. With the minimum above the maximum the
 * Ramp/Stop vibration mode (the default) ramps the motor down from the maximum instead of up, to
 * 0 and below, and a stop needs a running motor: the motor goes quiet for good and no denial ever
 * comes.
 *
 * The rule keeps the maximum, the value changed during a session (Edging Menu), and lowers the
 * minimum to it. Every way a setting is written applies it: config.json at start-up, configSet,
 * `config set` and plugins through the range check in config_defs.c, the device menus after a save
 * (edging_settings_menu.c).
 *
 * @return true if *min_speed was lowered.
 */
bool motor_speed_range_fix(uint8_t* min_speed, uint8_t max_speed);

#ifdef __cplusplus
}
#endif

#endif
