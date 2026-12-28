#ifndef __actions__index_h
#define __actions__index_h

#ifdef __cplusplus
extern "C" {
#endif

#include "actions/arousal.h"
#include "actions/http.h"
#include "actions/motor.h"
#include "actions/ui.h"
#include "mt_actions.h"

void actions_register_system(void);
void action_config_init(void);
void action_ble_init(void);
void action_bytes_init(void);

static inline void actions_register_all(void) {
    actions_register_system();
    action_config_init();
    action_ble_init();
    action_http_init();
    action_bytes_init();
    action_motor_init();
    action_arousal_init();
    action_ui_init();

    // Event registration: Our event handler mapps ALL events to mta, but we should be a bit more
    // explicit. For now, let's just register all known events.

    // System events (dispatched via action_manager_dispatch_event / EVT_*)

    /**
     * Fires when the active operating mode is set: also when it was the same already, as by STOP in
     * manual mode. BLE drivers get it since 2.1.3, at their next tick.
     * @event mode_set
     * @module system
     * @payload mode:int Active operating mode (0=manual, 1=automatic, 2=plugin)
     */
    mta_register_event("mode_set", NULL);

    /**
     * Fires when a user has stopped a running session (automatic or plugin control, or the motor
     * on): the device's STOP button, a client's stop, or setMotor 0 in automatic or plugin control.
     * It comes with mode_set 0, before or after it. A stop that found nothing running sends mode_set 0 only. BLE drivers
     * get it since 2.1.3, at their next tick.
     * @event user_stop
     * @module system
     * @payload value:int Always 0
     */
    mta_register_event("user_stop", NULL);

    /**
     * Fires when the motor speed changes, and with 0 on every stop, also if it was 0 already
     * (since 2.1.3). A BLE driver also gets the present speed once after "connect". While a plugin
     * pulses the motor (set_motor_pulse, since 2.1.3) it carries the average, speed times the
     * percentage on, and comes when that changes, not with the beats.
     * @event speed_change
     * @module system
     * @payload speed:int New speed value (0-255)
     */
    mta_register_event("speed_change", NULL);

    /**
     * Fires when the arousal level changes, and at every control step while the main page is not
     * on the screen, also if the level is the same.
     * @event arousal_change
     * @module arousal
     * @payload level:int Current arousal in the counts of the Arousal Limit, as get_arousal() (not a percentage)
     */
    mta_register_event("arousal_change", "arousal:read");

    /**
     * Fires when an orgasm is denied (edge detected).
     * @event orgasm_denial
     * @module arousal
     * @payload level:int Arousal level at denial
     */
    mta_register_event("orgasm_denial", "arousal:read");

    /**
     * Fires when arousal breaches the threshold but the vibration mode
     * controller permits continued stimulation instead of denying.
     * @event orgasm_permit
     * @module arousal
     * @payload level:int Arousal level at the threshold breach
     */
    mta_register_event("orgasm_permit", "arousal:read");

    /**
     * Fires when a person starts automatic mode: with the device's AUTO button (0), or from the web
     * page, an app or a phone (1). It comes after mode_set 1. Not when a plugin starts it
     * (start_automatic_control), which sends mode_set 1 only, nor when it was on already. BLE drivers get
     * it too. Since 2.1.3 (rc.4).
     * @event session_start
     * @module system
     * @payload client:int 0 the device's button, 1 the web page, an app or a phone
     */
    mta_register_event("session_start", NULL);

    /**
     * Fires when automatic mode has started the motor: the first round after it was switched on (0), and
     * each time the pause after a denial is over (1). BLE drivers get it too. Not in manual mode or
     * while a plugin has the motor. Since 2.1.3 (rc.4).
     * @event round_start
     * @module motor
     * @payload after_pause:int 0 automatic mode was switched on, 1 the motor starts again after a pause
     */
    mta_register_event("round_start", NULL);

    /**
     * Fires when orgasm detection starts tracking a sustained clench (detection goes from idle
     * to sustained). Only while orgasm detection is armed.
     * @event edge_start
     * @module arousal
     * @payload level:int Arousal level when tracking began
     */
    mta_register_event("edge_start", "arousal:read");

    /**
     * Fires when an orgasm begins.
     * @event orgasm_start
     * @module arousal
     * @payload level:int Arousal level at detection
     */
    mta_register_event("orgasm_start", "arousal:read");

    /**
     * Fires when the device controls are locked or unlocked (by a plugin, a WebSocket client
     * or the BACK+OK escape hatch).
     * @event lock_changed
     * @module system
     * @payload locked:int 1 when locked, 0 when unlocked
     */
    mta_register_event("lock_changed", NULL);

    /**
     * Fires after the device settings are saved (changed on the device, by a WebSocket client
     * or by a plugin).
     * @event config_changed
     * @module system
     */
    mta_register_event("config_changed", NULL);

    /**
     * Fires when the pressure sensor has given no reading for about 0.3 s and the motor was stopped
     * for it (1), and when the readings are back (0). Nothing restarts by itself. Not sent to BLE
     * drivers, which get mode_set 0 and speed_change 0. Since 2.1.3.
     * @event sensor_fault
     * @module system
     * @payload fault:int 1 stopped, 0 readings are back
     */
    mta_register_event("sensor_fault", NULL);

    /**
     * Fires when the knob is turned on the main screen while a plugin has the motor (plugin mode).
     * Every plugin gets it: one that does not have the motor leaves it alone. Not in manual or
     * automatic mode, where the knob sets the speed or the limit, nor while the controls are locked
     * or a menu or message is open. Not sent to BLE drivers. Since 2.1.3 (rc.4).
     * @event knob_turn
     * @module system
     * @payload steps:int How far, clockwise above 0, counter-clockwise below 0
     */
    mta_register_event("knob_turn", NULL);

    // BLE driver events (emitted directly by plugin_driver.c)

    /**
     * Fires when a BLE peripheral connects. A tick can come before it.
     * @event connect
     * @module ble
     */
    mta_register_event("connect", NULL);

    /**
     * Fires when a BLE peripheral disconnects.
     * @event disconnect
     * @module ble
     */
    mta_register_event("disconnect", NULL);

    // TODO: This should become a built-in event in mt-actions core so that any
    // host embedding mt-actions gets it for free.

    /**
     * Fires on each main loop tick (periodic heartbeat).
     * @event tick
     * @module system
     * @payload now:int Milliseconds since boot
     */
    mta_register_event("tick", NULL);
}

#ifdef __cplusplus
}
#endif

#endif
