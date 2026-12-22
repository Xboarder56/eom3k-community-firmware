#ifndef __util__waveform_modes_h
#define __util__waveform_modes_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * The waveforms of the vibration modes Tide, Staircase, Heartbeat and Surge
 * (src/vibration_modes/waveform_controller.c), without the device: every step is given the tick
 * length, the ramp time and the speeds, so the shapes can be tested on a computer.
 *
 * All four ride on the Ramp/Stop ramp: a share that rises from 0 to 1 in the time Ramp/Stop takes
 * from Motor Min Speed to Motor Max Speed (motor_ramp_time_s x 50 ticks of the releases up to
 * 2.1.0, see calculate_increment()). Ramp time 0 means no ramp: full height at once. Each step
 * returns a share of the speed range, 0 to 1; waveform_speed() turns it into a speed between Motor
 * Min Speed and Motor Max Speed.
 *
 *   Tide       ramp x (0.4 + 0.6 x (0.6 x wave(11 s) + 0.4 x wave(29 s))), never under 40 % of
 *              the ramp; wave(p) = (1 - cos(2 pi t / p)) / 2
 *   Staircase  a step every 8 s through 12 levels, four up and one back: 1 2 3 4 5 4 5 6 7 8 7 ...
 *              up to 12, which it then keeps. Not on the ramp: the steps are the ramp.
 *   Heartbeat  two 0.13 s pulses at ramp height 0.13 s apart, then a rest at 35 % of the ramp;
 *              the beat takes 1.2 s at the start of the ramp and 0.6 s at its top
 *   Surge      30 % of the ramp, and every 6 to 18 s a burst to the ramp's full height for 1.5 to
 *              3 s; the times are drawn at random
 */

typedef enum {
    WAVEFORM_TIDE,
    WAVEFORM_STAIRCASE,
    WAVEFORM_HEARTBEAT,
    WAVEFORM_SURGE,
} waveform_kind_t;

#define WAVEFORM_TIDE_PERIOD_A_S 11.0f
#define WAVEFORM_TIDE_PERIOD_B_S 29.0f
#define WAVEFORM_TIDE_FLOOR 0.4f

#define WAVEFORM_STAIR_STEP_S 8.0f
#define WAVEFORM_STAIR_LEVELS 12

#define WAVEFORM_BEAT_PULSE_S 0.13f
#define WAVEFORM_BEAT_REST 0.35f
#define WAVEFORM_BEAT_SLOW_S 1.2f
#define WAVEFORM_BEAT_FAST_S 0.6f

#define WAVEFORM_SURGE_HUM 0.3f
#define WAVEFORM_SURGE_GAP_MIN_MS 6000u
#define WAVEFORM_SURGE_GAP_MAX_MS 18000u
#define WAVEFORM_SURGE_BURST_MIN_MS 1500u
#define WAVEFORM_SURGE_BURST_MAX_MS 3000u

// The longest tick a step counts, as the Pattern mode: a busy main loop moves a wave on by at most
// a second.
#define WAVEFORM_MAX_TICK_S 1.0f

/**
 * Everything a waveform keeps between ticks. Every field is bounded: the times are kept within
 * their period, so a session of any length keeps full float precision.
 */
typedef struct {
    float ramp;         // the Ramp/Stop ramp, 0 to 1
    float tide_a_s;     // Tide: time into the 11 s wave
    float tide_b_s;     // Tide: time into the 29 s wave
    float stair_s;      // Staircase: time into the present step, 0 to 8 s
    int stair_step;     // Staircase: steps taken since the start (kept once the top is reached)
    float beat;         // Heartbeat: share of the present beat that has passed, 0 to 1
    bool surge_drawn;   // Surge: the first gap has been drawn
    bool surge_burst;   // Surge: a burst is running
    float surge_left_s; // Surge: time left of the present gap or burst
} waveform_state_t;

// A random draw for Surge: any value from 0 to at least 32767, as random() gives.
typedef uint32_t (*waveform_draw_t)(void);

// Back to the start: the ramp at 0, every wave at its beginning, Surge's first gap not drawn.
void waveform_reset(waveform_state_t* state);

// A tick length as a step counts it: 0 for 0, negative or NaN, at most WAVEFORM_MAX_TICK_S.
float waveform_tick_s(float tick_s);

// The ramp's length in seconds for a motor_ramp_time_s; 0 for 0 or less.
float waveform_ramp_s(int ramp_time_s);

/**
 * Moves the waveform on by one tick of tick_s seconds and returns its share of the speed range,
 * 0 to 1. A tick of 0 moves nothing: the share at the start is the first step after
 * waveform_reset() with tick 0. draw is used by Surge only; without one (NULL) Surge takes the
 * shortest gap and burst every time.
 */
float waveform_step(
    waveform_state_t* state,
    waveform_kind_t kind,
    float tick_s,
    int ramp_time_s,
    waveform_draw_t draw
);

/**
 * A share of the speed range as a speed: min + (max - min) x share, the share kept within 0 to 1.
 * With min above max (past the config check) it never leaves max, as Ramp/Stop.
 */
float waveform_speed(uint8_t min_speed, uint8_t max_speed, float share);

#ifdef __cplusplus
}
#endif

#endif
