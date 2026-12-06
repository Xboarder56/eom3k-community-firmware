#include "config.h"
#include "orgasm_control.h"
#include "vibration_mode_controller.h"
#include <math.h>

/*
 * Pattern: the motor follows a smooth wave between Motor Min Speed and Motor Max Speed, one full
 * wave every PATTERN_PERIOD_S seconds, starting at the minimum. At the Arousal Limit it stops like
 * Ramp/Stop (on_edge returns 0, so the control loop denies and cools down), and after the cooldown
 * the wave starts again at the minimum.
 *
 *   speed = min + (max - min) * (1 - cos(2 pi t / period)) / 2
 *
 * The time t is the sum of the measured control ticks since start(), so the period does not depend
 * on the tick rate. Before 2.1.1-dev.17 this mode left the motor off.
 */
#define PATTERN_PERIOD_S 10.0f
#define PATTERN_TWO_PI 6.28318530718f

static struct {
    float phase_s; // time into the current wave, 0 to PATTERN_PERIOD_S
} state;

static float speed_at(float phase_s) {
    float min = Config.motor_min_speed;
    float max = Config.motor_max_speed;
    // The config check keeps min <= max; a value set before it ran must not invert the wave.
    if (max < min) max = min;
    float wave = (1.0f - cosf(PATTERN_TWO_PI * phase_s / PATTERN_PERIOD_S)) * 0.5f;
    return min + (max - min) * wave;
}

static float start(void) {
    state.phase_s = 0.0f;
    return speed_at(0.0f);
}

static float increment(void) {
    float dt = orgasm_control_get_tick_seconds();
    // A long gap (a busy main loop) moves the wave on by at most one tick's worth of a second.
    if (!(dt > 0.0f)) dt = 0.0f;
    if (dt > 1.0f) dt = 1.0f;
    state.phase_s = fmodf(state.phase_s + dt, PATTERN_PERIOD_S);
    return speed_at(state.phase_s);
}

static void tick(float motor_speed, uint16_t arousal) {
    (void)motor_speed;
    (void)arousal;
}

static float stop(void) {
    state.phase_s = 0.0f;
    return 0.0f;
}

static float on_edge(void) {
    return 0;
}

const vibration_mode_controller_t PatternController = {
    .start = start,
    .increment = increment,
    .stop = stop,
    .on_edge = on_edge,
    .tick = tick,
};
