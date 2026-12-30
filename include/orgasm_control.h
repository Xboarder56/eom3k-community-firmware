#ifndef __orgasm_control_h
#define __orgasm_control_h

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "util/stop_latch.h"
#include "vibration_mode_controller.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// This enum has an associated strings array in orgasm_control.c
typedef enum orgasm_output_mode {
    OC_MANUAL_CONTROL,
    OC_AUTOMAITC_CONTROL,
    // A plugin has taken exclusive control of the motor (via
    // orgasm_control_request_plugin_control()); the built-in auto-edging
    // state machine stands down entirely and motor_speed is driven only by
    // orgasm_control_set_motor_speed_direct().
    OC_PLUGIN_CONTROL,
    _OC_MODE_MAX,
    _OC_MODE_ERROR = -1
} orgasm_output_mode_t;

typedef enum oc_bool {
    ocFALSE,
    ocTRUE,
} oc_bool_t;

void orgasm_control_init(void);
void orgasm_control_tick(void);

// Fetch Data
uint16_t orgasm_control_get_arousal(void);
float orgasm_control_get_arousal_percent(void);
/**
 * Mean length of one control tick, in seconds, as measured on a device running 2.1.0. Up to that
 * release the decay, the motor ramp, the detector baseline and the clench boost advanced by a fixed
 * step per tick. They now advance by (real time / OC_LEGACY_TICK_S) steps, so a saved setting
 * behaves as it did while no longer depending on how often the tick happens to run.
 */
#ifndef OC_LEGACY_TICK_S
#define OC_LEGACY_TICK_S 0.0284f
#endif
/** Seconds the current control tick stands for (0 on the first tick, capped after a stall). */
float orgasm_control_get_tick_seconds(void);
/** The speed the motor is to have: in automatic mode, with a plugin's scale (below) applied. */
uint8_t orgasm_control_get_motor_speed(void);
float orgasm_control_get_motor_speed_percent(void);
uint16_t orgasm_control_get_last_pressure(void);
uint16_t orgasm_control_get_average_pressure(void);
// Inflation check (util/inflation.h): the last at-rest pressure as a percentage of full scale (-1:
// none yet), and its inflation_status_t against inflation_target_percent. Any task.
int orgasm_control_get_inflation_percent(void);
int orgasm_control_get_inflation_status(void);
oc_bool_t orgasm_control_updated(void);
// esp_timer ms of the last control-loop sample; changes once per tick.
unsigned long orgasm_control_get_last_update_ms(void);

/**
 * What the control loop published at the end of its latest sample, for the WebSocket readings
 * frame. All fields belong to the same sample: the control loop stores them together and this
 * copies them together (a short critical section on both sides), so it can be called from any
 * task.
 */
typedef struct {
    // Control samples taken since power-on; 0 before the first. Goes up by one per sample, so a
    // reader that sees it jump by more has missed samples.
    uint32_t seq;
    // Time of that sample: orgasm_control_get_last_update_ms(). Recording rows are timed by it.
    unsigned long sample_ms;
    // The limit arousal was compared with (sensitivity_threshold plus a plugin's offset): the
    // sensitivity_threshold column of a recording.
    int threshold;
    // The low point squeezes are measured from: the lowest pressure since the last squeeze that
    // counted. A squeeze adds its height above this to arousal.
    uint16_t trough;
    // "running" (motor on, watching the limit), "cooldown" (motor stopped after a denial) or
    // "resuming" (motor restarted, hold-off running). Only automatic mode moves it; in manual
    // and plugin mode it keeps its last value.
    const char* ctl;
    // Milliseconds of cooldown left at that sample, the random extra time included. 0 unless
    // in automatic mode and in cooldown. A squeeze during the cooldown starts it again.
    uint32_t ctl_left_ms;
} orgasm_control_sample_info_t;

void orgasm_control_get_sample_info(orgasm_control_sample_info_t* info);

/**
 * Why the control loop is denying, for handlers of EVT_ORGASM_DENIAL: "limit" (arousal went over
 * the limit) or "earlyStop" (arousal_early_stop: only the squeeze still rising would take it
 * over). NULL except while the control loop is dispatching that event.
 */
const char* orgasm_control_get_denial_reason(void);

void orgasm_control_clear_update_flag(void);
// Highest Arousal Limit the settings menu, the main-screen knob and the plugin "adjust" action
// reach. A higher value can still be set in the config file, over the API or by a plugin "set".
#define OC_AROUSAL_LIMIT_MENU_MAX 2048
// Change the Arousal Limit by a step (knob, plugin action). Raising stops at
// OC_AROUSAL_LIMIT_MENU_MAX, or at the current value if that is already higher.
void orgasm_control_increment_arousal_threshold(int threshold);
void orgasm_control_set_arousal_threshold(int threshold);
int orgasm_control_get_arousal_threshold(void);
/**
 * The Arousal Limit in force for plugins and clients (get_arousal_threshold, getState
 * "threshold"): the saved setting times the calibration scale with cal_enabled, without a
 * plugin's offset. Exactly the saved setting at x1 or with cal_enabled off.
 */
int orgasm_control_get_arousal_threshold_in_force(void);
/**
 * Set or change the Arousal Limit in the counts of the limit in force (above), for plugins
 * (set_arousal_threshold, increment_arousal_threshold): the saved setting becomes the value
 * divided by the calibration scale. Exactly the plain calls at x1 or with cal_enabled off.
 */
void orgasm_control_set_arousal_threshold_in_force(int threshold);
void orgasm_control_increment_arousal_threshold_in_force(int amount);
/**
 * Threshold used for edging decisions: the limit in force (above) plus the session offset,
 * held at the floor (arousal_limit_floor_percent). With cal_enabled the offset is in the same
 * scaled counts as the limit in force.
 */
int orgasm_control_get_effective_threshold(void);
/**
 * The limit the orgasm detector's arousal gates (od_arousal_gate_percent) are taken from: the
 * effective threshold (above), except that a session offset that raises the limit is left out.
 * A lowered limit lowers the gates; a raised one does not raise them.
 */
int orgasm_control_get_detector_gate_base(void);
/**
 * The pressure calibration scale in thousandths (cal_clench / cal_ref_clench, 500-2000), or 1000
 * when cal_enabled is off or nothing is calibrated. The limit, a fixed arousal_peak_min_amplitude
 * and the detector's settings in counts are multiplied by it; the plugin's offset is not.
 */
int orgasm_control_get_cal_scale_permille(void);
/**
 * A plugin's offset to the limit for this session (negative: stops sooner). Never saved; 0 again in
 * manual mode and after every stop. The last plugin to set it counts; `owner` is its name, `holder`
 * what stands for it (orgasm_control_request_plugin_control). An offset that raises the limit also
 * ends when that plugin is turned off, gone or keeps failing, and is not taken in manual mode. Any task.
 */
void orgasm_control_set_threshold_offset(const char* owner, const void* holder, int offset);
int orgasm_control_get_threshold_offset(void);
/**
 * Switch to automatic edging (the plugin action). Returns false if refused: a firmware update is
 * in progress, or the user stop is latched.
 */
bool orgasm_control_start_automatic_control(void);

// Set Controls
void orgasm_control_control_motor(orgasm_output_mode_t control);
/**
 * Set the speed by hand: the motor at once, toys and wired accessories at the next control step. 0
 * is always sent to them, also if it was the last speed they were sent.
 */
void orgasm_control_set_motor_speed(uint8_t speed);
/** Send toys and wired accessories the present speed again, 0 included, at the next control step. */
void orgasm_control_report_speed(void);
/**
 * Before a wait that holds up the main task (menus): motor 0, manual mode, and speed 0 sent to
 * wired accessories and Bluetooth driver plugins now, not at the next control step, which comes
 * only after the wait. Not a latched stop. Main task. Menus call menu_stop_before_wait()
 * (menus/common.h), which also waits for the toys' writes to go out.
 */
void orgasm_control_stop_before_wait(void);
/** A stop came that plugins, toys and accessories have not been told of: the next pass does. Main task. */
bool orgasm_control_stop_due(void);
/**
 * While the main task waits for a toy or searches the accessory port, no control step runs: until the
 * hold ends, nothing starts the motor, automatic mode or plugin control, whoever asks (a client, a
 * plugin on its own task). A stop, a speed of 0 and manual mode work as always. It stops nothing
 * itself: what runs must be stopped after it began. Set on the main task only
 * (system/accessory_link.c).
 */
void orgasm_control_hold_starts(bool hold);
/** Any task; a plain read. */
bool orgasm_control_starts_held(void);
/**
 * Speeds set by hand since power-on (orgasm_control_set_motor_speed: the knob, a client's
 * setMotor, a menu), whoever set them. Any task; a plain read.
 */
uint32_t orgasm_control_hand_speed_count(void);

void orgasm_control_pause_control(void);
void orgasm_control_resume_control(void);

orgasm_output_mode_t orgasm_control_get_output_mode(void);
void orgasm_control_set_output_mode(orgasm_output_mode_t mode);
/**
 * A person starts automatic mode: the device's AUTO button, or a client's setMode (the web page, an
 * app, a phone; `client`). As orgasm_control_set_output_mode, and plugins are told that it was a
 * person (EVT_SESSION_START), if automatic mode was off and is on now. Never for a plugin: that is
 * orgasm_control_start_automatic_control(). Any task.
 */
void orgasm_control_start_session(bool client);
/** Set the knob LED to the colour of the current mode again, after something else has used it. */
void orgasm_control_refresh_led(void);
const char* orgasm_control_get_output_mode_str(void);
orgasm_output_mode_t orgasm_control_str_to_output_mode(const char* str);

// Plugin motor control (backs the mt-actions motor:* host functions)
/**
 * False, and nothing changes, while the user stop is latched. `holder` stands for what must stay
 * there for the plugin to run the motor (a toy's connection, or the plugin): only compared, never
 * followed. From then on only a caller with the same holder can set the speed or release the motor;
 * another plugin that asks takes the motor over.
 */
bool orgasm_control_request_plugin_control(const char* owner, const void* holder);
/**
 * `holder` is gone (a driver plugin's toy has disconnected, a plugin was unloaded): if it was the
 * last to take the motor and still has it, or its pulses run, the motor stops
 * (OC_STOP_PLUGIN_GONE). A speed scale it set and a limit it raised end. Any task.
 */
void orgasm_control_plugin_gone(const void* holder);
/**
 * A handler of the plugin that `holder` stands for failed. If it has the motor and no longer runs
 * it (util/plugin_errors.h), the motor stops (OC_STOP_PLUGIN_ERRORS). The same for the plugin that
 * set automatic mode's scale or pulses last in this session. A limit it raised ends, without a stop.
 * Any task.
 */
void orgasm_control_plugin_error(const void* holder);
/**
 * The name of the plugin that took the motor (owner, above), cut to NAME_CUT_PLUGIN_MAX bytes;
 * "" when no plugin has the motor, or when plugin control was set another way (setMode). Any
 * task. Returns the length.
 */
size_t orgasm_control_get_plugin_owner(char* out, size_t out_size);
/**
 * `holder` gives the motor back: manual mode at the speed set last. False, and nothing changes
 * (no event either), if it does not have the motor or a stop holds. Any task.
 */
bool orgasm_control_release_plugin_control(const void* holder);
oc_bool_t orgasm_control_is_plugin_control(void);
typedef enum {
    OC_PLUGIN_SPEED_OK,
    OC_PLUGIN_SPEED_STOPPED,    // refused: the user stop is latched
    OC_PLUGIN_SPEED_NOT_HOLDER, // refused: the caller does not have the motor
    OC_PLUGIN_SPEED_NOT_HOLDER_AGAIN, // the same, and it was told before (util/motor_holders.h)
} oc_plugin_speed_t;
/** `holder` sets the motor speed; nothing changes unless it has the motor. Any task. */
oc_plugin_speed_t orgasm_control_set_motor_speed_direct(const void* holder, uint8_t speed);

/**
 * A plugin's speed scale for automatic mode (set_motor_scale; util/motor_scale.h), 0 to 100 percent,
 * for this session: 100 again in manual mode and after every stop. The last plugin to set it counts;
 * `owner` is its name and `holder` what stands for it (orgasm_control_request_plugin_control).
 * Nothing changes in manual mode, so not after a stop either. Any task.
 */
void orgasm_control_set_motor_scale(const char* owner, const void* holder, int percent);
int orgasm_control_get_motor_scale(void);
/** Plugin `owner` was turned off or removed: a speed scale it set and a limit it raised end. Any task. */
void orgasm_control_plugin_off(const char* owner);

/**
 * A plugin's pulses (set_motor_pulse): the motor output goes on and off at `bpm` beats a minute (20
 * to 1000), `duty` percent of each beat on (20 to 80), whatever it is set to while on. They only
 * interrupt a motor that runs: limit, cooldown, stops and every rule above act as without them.
 * In automatic mode for any plugin, in plugin control for the one that has the motor; the last to
 * set them counts. A change counts from the next beat. False, and nothing changes, in manual mode
 * (so after a stop too), while another plugin has the motor, or without memory. Any task.
 *
 * They end with the motor off: in manual mode, with every stop, and when another plugin takes the
 * motor. When their plugin is gone, turned off or keeps failing, the motor stops as for one that
 * has the motor.
 */
bool orgasm_control_set_motor_pulse(const char* owner, const void* holder, int bpm, int duty);
/** `holder` ends its pulses: the motor runs steadily again. Not if they are another's. Any task. */
void orgasm_control_end_motor_pulse(const void* holder);
/** The name of the plugin whose pulses run, cut as above; "" without pulses. Any task. */
size_t orgasm_control_get_pulse_owner(char* out, size_t out_size);
/** The pulses are those of plugin `owner`: turning it off must stop the motor. Any task. */
bool orgasm_control_pulsed_by(const char* owner);

/**
 * The user stop (WebSocket "stop"; the device's STOP button makes the same one). Any task; never
 * waits on anything. Latches, then sets manual
 * mode and writes motor 0 at once; the control task finishes it at its next pass (vibration mode
 * stopped, accessories and plugins told). While latched, every control step writes motor 0 and
 * plugins cannot take motor control, start automatic mode or set a speed. Not saved: a restart
 * starts unlatched. doc/WebSocket.md, "stop".
 */
void orgasm_control_stop(void);
/** Why the motor was stopped by orgasm_control_stop_for(). All but the first two are the device's own. */
typedef enum {
    OC_STOP_USER,         // orgasm_control_stop(): a client's
    OC_STOP_BUTTON,       // the device's STOP button (ui_stop_button)
    OC_STOP_SENSOR_FAULT, // no pressure readings (util/pressure_fault.h)
    OC_STOP_WATCHDOG,     // no control step for 5 s with the motor on (system/motor_watchdog.h)
    OC_STOP_PLUGIN_GONE,  // the plugin that had the motor is gone (orgasm_control_plugin_gone)
    OC_STOP_PLUGIN_ERRORS, // it keeps failing (orgasm_control_plugin_error)
    // The phone that drove the motor went silent or its link was lost (system/phone_link.h). The
    // main loop reports it as EVT_USER_STOP "link".
    OC_STOP_PHONE_LOST,
} orgasm_stop_cause_t;
/**
 * The same stop for another cause than a client. For a reason of the device's own it is not reported as
 * a user's (EVT_USER_STOP), and orgasm_control_take_stop_cause() gives the reason. Any task, never waits.
 */
void orgasm_control_stop_for(orgasm_stop_cause_t cause);
/**
 * Stops since power-on, and how many of them no client made (the device's own and its STOP button's);
 * both of the same moment.
 */
void orgasm_control_stop_counts(uint32_t* all, uint32_t* own);
/** Stops since power-on. Any task; a plain read. */
uint32_t orgasm_control_stop_count(void);
/** The cause of the last stop of any kind, a user's too. Any task. */
orgasm_stop_cause_t orgasm_control_last_stop_cause(void);
/** The cause of the device's own last stop, once: OC_STOP_USER if there was none since. */
orgasm_stop_cause_t orgasm_control_take_stop_cause(void);
/**
 * A session is running: automatic or plugin control, or the motor on. What a stop has to end
 * for it to be reported as EVT_USER_STOP (arg_ptr "button", "remote" or "link"; doc/WebSocket.md,
 * "user_stop"). Any task; plain reads.
 */
bool orgasm_control_session_running(void);
bool orgasm_control_stop_latched(void);
/**
 * A plugin asks for motor control, automatic mode or a speed (`what` names the call, for the
 * log): false while the stop is latched. Only the first refusal after a stop is logged.
 */
bool orgasm_control_plugin_allowed(const char* what);
/**
 * A user action, which clears the stop latch if stop_latch_input_clears() says so. Call it before
 * carrying the action out. Any task.
 */
void orgasm_control_user_input(stop_input_t input, int value);

/**
 * Pressure sensor fault (2.1.3, util/pressure_fault.h). The sensor has given no reading for about
 * 300 ms and the motor was stopped as by orgasm_control_stop(); true until about 1 s of good
 * readings. Any task; a plain read.
 */
bool orgasm_control_sensor_fault(void);
/** The last control step's reading was a sensor fault (left out). Control task. */
bool orgasm_control_sample_faulted(void);

/// @deprecated Use data_logger_start_recording() from data_logger.h instead.
__attribute__((deprecated("Use data_logger_start_recording() instead"))) void
orgasm_control_start_recording(void);

/// @deprecated Use data_logger_stop_recording() from data_logger.h instead.
__attribute__((deprecated("Use data_logger_stop_recording() instead"))) void
orgasm_control_stop_recording(void);

/// @deprecated Use data_logger_is_recording() from data_logger.h instead.
__attribute__((deprecated("Use data_logger_is_recording() instead"))) oc_bool_t
orgasm_control_is_recording(void);

#ifdef __cplusplus
}
#endif

#endif
