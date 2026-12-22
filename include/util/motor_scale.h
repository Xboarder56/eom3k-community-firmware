#ifndef __util__motor_scale_h
#define __util__motor_scale_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/**
 * A plugin's speed scale for automatic mode (set_motor_scale, 2.1.3): the speed written to the motor
 * for the speed the vibration mode has worked out. Header only, no device dependencies, so the
 * native tests and the replay tool use it as it is.
 *
 * It only ever lowers: 100 % and more is the speed itself, 0 % is off. In between, a motor that is
 * to run keeps running: not under Motor Min Speed (at which some motors stall), unless the speed
 * itself is, and never 0.
 */
#define MOTOR_SCALE_NONE 100

static inline uint8_t motor_scale_clamp(int percent) {
    return (uint8_t)(percent < 0 ? 0 : percent > MOTOR_SCALE_NONE ? MOTOR_SCALE_NONE : percent);
}

static inline uint8_t motor_scale_apply(uint8_t speed, uint8_t percent, uint8_t min_speed) {
    if (percent >= MOTOR_SCALE_NONE || speed == 0) return speed;
    if (percent == 0) return 0;
    uint8_t lowest = min_speed > 0 ? min_speed : 1;
    if (speed <= lowest) return speed;
    uint8_t scaled = (uint8_t)(((unsigned)speed * percent + 50) / 100);
    return scaled < lowest ? lowest : scaled;
}

#ifdef __cplusplus
}
#endif

#endif
