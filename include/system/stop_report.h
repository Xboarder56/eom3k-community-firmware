#ifndef __system__stop_report_h
#define __system__stop_report_h

#ifdef __cplusplus
extern "C" {
#endif

#include "orgasm_control.h"

/**
 * After a stop, whoever made it: ends Calibrate's motor check, and says with EVT_USER_STOP ("button",
 * "remote" or "link") that a user ended a running session, once. Main task, on every pass of its loop.
 * Not from inside a plugin's handler.
 *
 * `show` puts the reason of a stop of the device's own on the screen. NULL: later, with the next call
 * that has one. (A wait has a message of its own.)
 */
void stop_report(void (*show)(orgasm_stop_cause_t cause));
/**
 * Before the main task waits: the motor off, manual mode, and plugins, toys and accessories told, of a
 * stop too that came since the last pass, or comes while this runs. Afterwards nothing runs, so a stop
 * during the wait ends no session. Menus call menu_stop_before_wait() (menus/common.h).
 */
void stop_report_before_wait(void);
/** The main loop begins: stops from before it are not reported. */
void stop_report_init(void);

#ifdef __cplusplus
}
#endif

#endif
