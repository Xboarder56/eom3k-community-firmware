#ifndef __util__motor_pulse_h
#define __util__motor_pulse_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * The beats of a pulsed motor output (set_motor_pulse): when it goes on and when off. Only the
 * rules, no clock and no device, for the native tests; system/motor_output.c has the one instance,
 * its timer and the motor.
 *
 * - Every beat is one time on and one time off after it, both of the rhythm that was set when the
 *   beat began. A new rhythm counts from the next beat, so a change never makes a double beat or
 *   half a break.
 * - The time on counts from when the output really went on. The beats themselves are due on a
 *   schedule, so being a little late does not add up. A beat that is more than
 *   MOTOR_PULSE_SLACK_US late moves the schedule by that much: after a hold-up comes a whole break,
 *   never a beat to catch up.
 * - When the motor may not run (speed 0) the output goes off at once. When it may again, a new beat
 *   begins at once, but not before the output has been off for MOTOR_PULSE_SHORTEST_US.
 * - Pulses set while the motor runs begin with the time off.
 */
#define MOTOR_PULSE_BPM_MIN 20
#define MOTOR_PULSE_BPM_MAX 1000
#define MOTOR_PULSE_DUTY_MIN 20 // percent of the beat that the output is on
#define MOTOR_PULSE_DUTY_MAX 80

// No time on or off is shorter than this. A rhythm asks for 12 ms at least (1000 BPM at 20 or
// 80 %); the difference is what a beat may be late without moving the schedule.
#define MOTOR_PULSE_SHORTEST_US 10000
#define MOTOR_PULSE_SLACK_US 2000
_Static_assert(
    60000000 / MOTOR_PULSE_BPM_MAX * MOTOR_PULSE_DUTY_MIN / 100 >=
            MOTOR_PULSE_SHORTEST_US + MOTOR_PULSE_SLACK_US &&
        MOTOR_PULSE_DUTY_MAX == 100 - MOTOR_PULSE_DUTY_MIN,
    "the fastest rhythm leaves room for the slack"
);

typedef enum {
    MOTOR_PULSE_STILL,  // the motor may not run
    MOTOR_PULSE_STEADY, // it runs, without pulses
    MOTOR_PULSE_BEAT,   // on
    MOTOR_PULSE_BREAK,  // off, until the next beat
} motor_pulse_phase_t;

typedef struct {
    uint16_t bpm; // the rhythm set, 0 for none
    uint8_t duty;
    uint8_t phase; // motor_pulse_phase_t
    // The beat under way: its times, and when it was due.
    uint32_t on_us, off_us;
    int64_t beat_us;
    int64_t edge_us; // when the output last went on or off
} motor_pulse_t;

#define MOTOR_PULSE_INIT { 0 }

/** The rhythm from the next beat on. Values outside the limits are held at the nearer one. */
void motor_pulse_set(motor_pulse_t* p, int bpm, int duty);

/** No pulses any more. A motor that runs then runs steadily: whoever wants it off says so first. */
void motor_pulse_end(motor_pulse_t* p);

static inline bool motor_pulse_is_set(const motor_pulse_t* p) {
    return p->bpm != 0;
}

/**
 * Moves the beat on to now_us. Call it at motor_pulse_due(), and at every change of the rhythm or
 * of `runs`; a call in between does no harm.
 * @param runs the motor may run: its speed is above 0
 * @return the output is on
 */
bool motor_pulse_update(motor_pulse_t* p, int64_t now_us, bool runs);

/** When the output is to change next, or INT64_MAX. As the last motor_pulse_update() left it. */
int64_t motor_pulse_due(const motor_pulse_t* p);

/**
 * What a toy or accessory gets for `speed` with the output on `duty` percent of the time: the
 * average, at least 1 for a motor that runs.
 */
uint8_t motor_pulse_average(uint8_t speed, uint8_t duty);

#ifdef __cplusplus
}
#endif

#endif
