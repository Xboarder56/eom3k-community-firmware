#ifndef __system__motor_output_h
#define __system__motor_output_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * The motor's one owner: the only code that writes the motor (eom_hal_set_motor_speed). Kept small,
 * because whatever can switch the motor on has to be easy to check.
 *
 * Who may drive the motor, and at what speed, is worked out by the sources in orgasm_control.c: a
 * speed set by hand, the vibration mode, the plugin that has the motor, a mode change, a stop. They
 * do it with this module's lock held, so that "has this caller the motor?", its speed and the motor
 * itself are one step for every task. This module has the last word: while a stop holds, while
 * the main task waits for a connection (motor_output_hold) and during a firmware update, nothing but
 * 0 goes out, whoever asks.
 *
 * Pulses (set_motor_pulse, util/motor_pulse.h) switch the output on and off on the way: on is the
 * speed set, off is 0. They can only interrupt a speed, never make one, so everything that stops or
 * lowers the motor acts on them at once. A timer makes the edges, on time to well under a
 * millisecond whatever the main loop does. Its callback works out the output from the speed set
 * and writes it in one step under the lock: one that comes after a stop finds the speed 0.
 *
 * tools/motor_owner_check.py keeps it so at every build: nobody else writes the motor or reads it
 * from the HAL, and only orgasm_control.c calls the functions in the second half.
 *
 * Not through here: a crash switches the motor off by itself (system/panic_motor_stop.c).
 */

/**
 * The speed the motor is set to, 0 to 255. Any task; a plain read. With pulses it is the speed of
 * their time on, also in their time off: what everything that asks for "the motor's speed" wants
 * (is it on, the readings, a recording). Above 0 means that the motor runs or pulses.
 */
uint8_t motor_output_speed(void);

/**
 * The speed for toys and wired accessories, which cannot follow the pulses: with pulses their
 * average (motor_pulse_average), else motor_output_speed(). Any task; a plain read.
 */
uint8_t motor_output_told_speed(void);

/** The pulses set: beats a minute (0 for none) and the percentage of a beat that is on. */
typedef struct {
    uint16_t bpm;
    uint8_t duty;
} motor_output_pulse_t;

/** Any task; a plain read. */
motor_output_pulse_t motor_output_pulse(void);

/** A stop holds: only 0 passes. Any task; a plain read. */
bool motor_output_stopped(void);

/** The main task waits, so no control step runs: nothing starts the motor. Any task; a plain read. */
bool motor_output_held(void);

/* ---- For the sources (orgasm_control.c) ---- */

/**
 * The motor's lock: a spinlock, held for plain stores and the motor's write only. Nothing may wait
 * under it, and no event may be sent. Taken before the stop latch's lock, never after it.
 */
void motor_output_lock(void);
void motor_output_unlock(void);

/** Lock held. The motor's speed from now on; 0 while a stop or motor_output_hold() holds it, or an update runs. */
void motor_output_set(uint8_t speed);

/** Lock held. A stop: motor 0 now, no pulses, and nothing but 0 until motor_output_allow(). */
void motor_output_stop(void);

/** Lock held. A user action has ended the stop. The motor stays at 0 until a source sets it. */
void motor_output_allow(void);

/** Lock held. From now on nothing but 0 goes out (true), or the end of that. Writes nothing itself. */
void motor_output_hold(bool held);

/** Not under the lock. What pulses need, made for the first one; false: no memory, no pulses. */
bool motor_output_pulse_ready(void);

/** Lock held, after motor_output_pulse_ready(). The rhythm from the next beat on. */
void motor_output_set_pulse(int bpm, int duty);

/** Lock held. No pulses: the speed set goes out steadily. For a motor that is off, set 0 first. */
void motor_output_end_pulse(void);

/** Lock held, at every control step: edges that are due, should the timer not have made them. */
void motor_output_poll(void);

#ifdef __cplusplus
}
#endif

#endif
