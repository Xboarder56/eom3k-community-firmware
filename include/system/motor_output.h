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
 * itself are one step for every task. This module has the last word: while a stop holds, and during
 * a firmware update, nothing but 0 goes out, whoever asks.
 *
 * tools/motor_owner_check.py keeps it so at every build: nobody else writes the motor or reads it
 * from the HAL, and only orgasm_control.c calls the functions in the second half.
 *
 * Not through here: a crash switches the motor off by itself (system/panic_motor_stop.c).
 */

/** The speed the motor is set to, 0 to 255. Any task; a plain read. */
uint8_t motor_output_speed(void);

/** A stop holds: only 0 passes. Any task; a plain read. */
bool motor_output_stopped(void);

/* ---- For the sources (orgasm_control.c) ---- */

/**
 * The motor's lock: a spinlock, held for plain stores and the motor's write only. Nothing may wait
 * under it, and no event may be sent. Taken before the stop latch's lock, never after it.
 */
void motor_output_lock(void);
void motor_output_unlock(void);

/** Lock held. The motor's speed from now on; 0 while a stop holds or a firmware update runs. */
void motor_output_set(uint8_t speed);

/** Lock held. A stop: motor 0 now, and nothing but 0 until motor_output_allow(). */
void motor_output_stop(void);

/** Lock held. A user action has ended the stop. The motor stays at 0 until a source sets it. */
void motor_output_allow(void);

#ifdef __cplusplus
}
#endif

#endif
