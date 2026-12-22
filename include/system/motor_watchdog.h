#ifndef __system__motor_watchdog_h
#define __system__motor_watchdog_h

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Stops the device's motor when the control loop has not run for 5 s while it is on
 * (util/motor_watchdog.h): a menu action, a plugin or a card that holds up the main task leaves
 * the motor at its speed, with no limit check and dead buttons. Runs on the esp_timer task, which
 * the main task cannot hold up, and stops as the WebSocket "stop" does (orgasm_control_stop_for),
 * without being reported as a user's stop. Toys and wired accessories are told by the main task,
 * so only once it runs again. Nothing restarts by itself.
 *
 * Call once, at the end of the start-up.
 */
void motor_watchdog_start(void);

#ifdef __cplusplus
}
#endif

#endif
