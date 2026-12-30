#include "orgasm_control.h"
#include "accessory_driver.h"
#include "config.h"
#include "data_logger.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "orgasm_detection.h"
#include "system/event_manager.h"
#include "system/motor_output.h"
#include "system/websocket_handler.h"
#include "ui/control_lock.h"
#include "ui/knob_light.h"
#include "ui/ui.h"
#include "update_mode.h"
#include "util/arousal_limit.h"
#include "util/control_report.h"
#include "util/i18n.h"
#include "util/inflation.h"
#include "util/motor_holders.h"
#include "util/motor_scale.h"
#include "util/name_cut.h"
#include "util/plugin_errors.h"
#include "util/pressure_fault.h"
#include "util/running_average.h"
#include "util/stop_latch.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char* TAG = "orgasm_control";

static const char* orgasm_output_mode_str[] = {
    "MANUAL_CONTROL",
    "AUTOMAITC_CONTROL",
    "PLUGIN_CONTROL",
};

// Highest arousal value. Additions stop here instead of wrapping around to zero.
#define OC_AROUSAL_MAX 65535.0f

// Longest time a single control tick may stand for. A tick normally covers 20 to 30 ms. When the
// main loop was blocked (menu, toast, SD card write), the tick after it counts as this long at
// most, so arousal is held and the motor ramp does not jump, as it always has been. With a low
// update_frequency_hz every tick is long, so the limit is never less than two update periods.
#define OC_TICK_MAX_S 0.100f

// arousal_decay_rate is the percentage of arousal retained over this many control ticks of the
// releases up to 2.1.0 (see OC_LEGACY_TICK_S). It is the constant the decay has always used; the
// setting's meaning is unchanged.
#define OC_DECAY_RATE_STEPS 50.0f

static struct {
    unsigned long last_update_ms;
    int64_t last_update_us;
    // Seconds the current control tick stands for (0 on the very first tick).
    float tick_s;
    // The pressure averaging window. Only the control task (orgasm_control_updateArousal) reads,
    // replaces or frees it; other tasks read pressure_average instead.
    running_average_t* average;
    // The pressure_smoothing value the window was last sized for (or tried and failed).
    uint8_t average_size;
    // The latest average, set once per tick. A 16-bit aligned store: other tasks (httpd, plugins,
    // UI) read it at any time without seeing half an update.
    volatile uint16_t pressure_average;
    uint16_t last_value;
    uint16_t pressure_value;
    uint16_t peak_start;
    // The accumulator. A float, so a tick of any length can be applied to it.
    float arousal_exact;
    // arousal_exact rounded: the value the display, plugins, accessories and logs see, and the
    // one compared against the threshold.
    uint16_t arousal;
    uint8_t update_flag;
    // False until the first pressure reading has been taken.
    bool primed;
    // peak_start with its fraction, for the optional slow creep (arousal_drift_follow_s).
    float trough_exact;
    // This step's reading was a sensor fault (util/pressure_fault.h): pressure_value and the
    // average are the last good ones, and nothing pressure-based was worked out from it. Written
    // by the control task once per step, read by the logger on the same task.
    bool sample_faulted;
    // What the fault filter made of this step's reading.
    pressure_fault_result_t fault_result;
} arousal_state;

// The pressure sensor fault filter (util/pressure_fault.h). Control task only; other tasks read
// sensor_fault_active.
static pressure_fault_t pressure_fault = PRESSURE_FAULT_INIT;
static volatile bool sensor_fault_active;

// Inflation check: written by the control task, read by the UI and the WebSocket (single words).
static inflation_t inflation_state;

typedef enum {
    OC_STATE_RUNNING,
    OC_STATE_COOLDOWN,
    OC_STATE_RESUMING,
} oc_control_state_t;

static struct {
    orgasm_output_mode_t output_mode;
    const vibration_mode_controller_t* controller; // the vibration mode started last
    uint8_t control_motor;
    uint8_t prev_control_motor;
    float motor_speed;
    oc_control_state_t control_state;
    unsigned long cooldown_start_ms;
    unsigned long resume_start_ms;
    unsigned long cooldown_jitter_ms;
} output_state;

// The latest sample as published for readers on other tasks, see orgasm_control_get_sample_info().
static portMUX_TYPE sample_lock = portMUX_INITIALIZER_UNLOCKED;
static orgasm_control_sample_info_t sample_info = { .ctl = "resuming" };

// See orgasm_control_get_denial_reason(). Written and read on the control task; a read from
// another task sees one pointer or the other.
static const char* volatile denial_reason;

/*
 * The user stop (WebSocket "stop", doc/WebSocket.md, and the device's STOP button). It can run on any task
 * and never waits: it latches, then stops the motor at once with plain stores and one motor write.
 * The control task finishes the job at its next step (_apply_stop): the vibration mode is
 * stopped, the accessories and plugins are told, and from then on every step checks the latch.
 *
 * stop_lock guards stop_latch only, for a few instructions; nothing else is done under it. It is
 * taken inside the motor's lock where both are. motor_output_stopped() says what stop_latch.latched
 * says: the two change together, under the motor's lock.
 */
static portMUX_TYPE stop_lock = portMUX_INITIALIZER_UNLOCKED;
static stop_latch_t stop_latch = STOP_LATCH_INIT;
// The last stop (stop_latch.seq) the control task has applied. Control task only.
static uint32_t stop_applied_seq;
// Under stop_lock: how many stops no client made (the device's own and its STOP button's), and the cause
// of the device's own last one until the main loop has taken it.
static uint32_t own_stops;
static orgasm_stop_cause_t stop_cause;
// Under stop_lock: the last stop's cause, whoever made it.
static orgasm_stop_cause_t last_stop_cause;

/*
 * The plugin that took the motor with request_motor_control (getState pluginControlBy). A copy of
 * its name, never a pointer: a plugin replaced while it runs leaves nothing dangling. Cleared by
 * every change of output mode except plugin control to plugin control, so a plugin mode set
 * another way (setMode from manual or automatic) has no name.
 *
 * The motor's lock (system/motor_output.h) guards who has the motor: this, the holder, and the
 * changes of output_mode with it, so that "has this caller the motor?" and what follows from it
 * (its speed, its release) are one step for every task.
 */
static char plugin_owner[NAME_CUT_PLUGIN_MAX + 1];
// What stands for that plugin, only compared: its toy's connection for a driver plugin, else the
// plugin (src/actions/motor.c). NULL: no plugin has the motor.
static const void* plugin_holder;
// Its run of errors, and who had the motor before.
static plugin_errors_t plugin_errors;
static motor_holders_t motor_holders;
// Speeds set by hand (orgasm_control_set_motor_speed), counted: orgasm_control_hand_speed_count().
static volatile uint32_t hand_speeds;
/*
 * Counts how often the motor changed hands: another mode, another plugin, a stop. Under the motor's
 * lock. A speed that automatic mode has worked out counts only if the motor is still in the same
 * hands (_set_automatic_speed). Otherwise a plugin on another task that takes the motor and sets 0
 * in the middle of a control step loses its 0: the motor goes on at automatic mode's speed with no
 * limit on it, even in manual mode once the plugin has given it back.
 */
static uint32_t handovers;

/*
 * A plugin's speed scale for automatic mode, percent (util/motor_scale.h). Only the speed written to
 * the motor is scaled, never output_state.motor_speed: the vibration mode works out its next step
 * from that. With who set it: scale_holder and scale_owner are to it what plugin_holder and
 * plugin_owner are to the motor. Written under the motor's lock; a single byte, so it can be read
 * without.
 */
static volatile uint8_t motor_scale = MOTOR_SCALE_NONE;
static const void* scale_holder;
static char scale_owner[NAME_CUT_PLUGIN_MAX + 1];
// The plugin that set a scale last in this session, 100 included, and its run of errors: one that
// switches the motor with the scale (0, 100, 0, ...) leaves it on when its handlers keep failing.
static const void* scaler;
static plugin_errors_t scaler_errors;
// The scale automatic mode had when a plugin took the motor: it stays on the speed left from there
// until the plugin sets its own. Without it the motor would go up to the speed behind the scale.
static volatile uint8_t carried_scale = MOTOR_SCALE_NONE;

/*
 * The plugin that set pulses last in this session (set_motor_pulse), as scale_holder and
 * scale_owner for the scale, and its run of errors. NULL: no pulses. The pulses are motor_output's.
 * They end with the session, and when that plugin is turned off, gone or fails: then with the motor
 * off, never steadily on. For a valve, steadily on is suction without end. Under the motor's lock.
 */
static const void* pulse_holder;
static char pulse_owner[NAME_CUT_PLUGIN_MAX + 1];
static plugin_errors_t pulse_errors;

/*
 * A plugin's offset to the Arousal Limit for this session (set_arousal_threshold_offset), and the
 * plugin that set it: raiser and raiser_owner are to it what scale_holder and scale_owner are to the
 * scale, but only while it raises the limit. A raised limit needs its plugin: when that one is turned
 * off, gone or keeps failing, the limit is the user's own again. A lowered one stays until the session
 * ends: without it the motor would run longer than before. Written under the motor's lock; an aligned
 * int, so it can be read without.
 */
static volatile int threshold_offset;
static const void* raiser;
static char raiser_owner[NAME_CUT_PLUGIN_MAX + 1];
static plugin_errors_t raiser_errors;

// Under the motor's lock.
static void forget_offset(void) {
    threshold_offset = 0;
    raiser = NULL;
    raiser_owner[0] = '\0';
    plugin_errors_clear(&raiser_errors);
}

// A session ends: its offset with it.
static void end_offset(void) {
    motor_output_lock();
    forget_offset();
    motor_output_unlock();
}

// Under the motor's lock.
static void forget_scale(void) {
    motor_scale = MOTOR_SCALE_NONE;
    scale_holder = NULL;
    scale_owner[0] = '\0';
    scaler = NULL;
    plugin_errors_clear(&scaler_errors);
}

// Under the motor's lock.
static bool has_motor(const void* holder) {
    return holder != NULL && plugin_holder == holder &&
           output_state.output_mode == OC_PLUGIN_CONTROL;
}

// Under the motor's lock.
static bool scales_motor(const void* holder) {
    return holder != NULL && scaler == holder && output_state.output_mode == OC_AUTOMAITC_CONTROL;
}

// Under the motor's lock.
static bool pulses_motor(const void* holder) {
    return holder != NULL && pulse_holder == holder;
}

// Under the motor's lock. With the speed at 0, except when the plugin itself ends its pulses: what
// is set goes out steadily from here on.
static void forget_pulse(void) {
    pulse_holder = NULL;
    pulse_owner[0] = '\0';
    plugin_errors_clear(&pulse_errors);
    motor_output_end_pulse();
}

// Under the motor's lock.
static void forget_owner(void) {
    plugin_owner[0] = '\0';
    plugin_holder = NULL;
    plugin_errors_clear(&plugin_errors);
}

#define update_check(variable, value)                                                              \
    {                                                                                              \
        if (variable != (value)) {                                                                 \
            ESP_LOGD(TAG, "updated: %s = %s", #variable, #value);                                  \
            variable = value;                                                                      \
            arousal_state.update_flag = ocTRUE;                                                    \
        }                                                                                          \
    }

// The speed toys and wired accessories were told last (EVT_SPEED_CHANGE). Control task only.
static uint8_t last_speed;

/**
 * @brief Store a new arousal value, limited to 0..OC_AROUSAL_MAX, and flag a change of the
 *        rounded value.
 */
static void _set_arousal(float value) {
    // Also catches NaN. Values this small are a decay that has finished.
    if (!(value >= 0.01f)) value = 0.0f;
    if (value > OC_AROUSAL_MAX) value = OC_AROUSAL_MAX;

    arousal_state.arousal_exact = value;

    uint16_t rounded = (uint16_t)(value + 0.5f);
    if (rounded != arousal_state.arousal) {
        arousal_state.arousal = rounded;
        arousal_state.update_flag = ocTRUE;
    }
}

float orgasm_control_get_tick_seconds(void) {
    return arousal_state.tick_s;
}

// Speed 0 was set by hand or by a stop: the next control step sends it to toys and accessories even
// if 0 was the last speed they were sent. One that missed it (a write given up, an error reply) can
// so be stopped by pressing STOP again.
static volatile bool speed_report_due;

// Tell toys and wired accessories the speed. Only from the control task, outside any plugin's
// handler: raised inside one, the event is kept for later, and one too many is dropped
// (mta_defer_dispatch), so a toy could miss a 0.
static void _report_speed(uint8_t speed) {
    last_speed = speed;
    // update_flag makes the stats page redraw. Don't force a full UI redraw here: in automatic
    // mode the speed changes nearly every tick, and that would repaint menus at the tick rate.
    arousal_state.update_flag = ocTRUE;
    event_manager_dispatch(EVT_SPEED_CHANGE, NULL, speed);
}

// The control step's report: the speed if it is new, or if a 0 is due.
static void _report_speed_if_due(uint8_t speed) {
    bool due = speed_report_due;
    // Cleared before the report: a stop from here on asks again.
    if (due) speed_report_due = false;
    // Due only after a stop, a 0 set by hand or a new accessory. Not in automatic mode or plugin
    // control: the motor comes on again there by itself.
    if (due && output_state.output_mode == OC_MANUAL_CONTROL) accessory_driver_release();
    if (due || speed != last_speed) _report_speed(speed);
}

/**
 * End of the control step's motor part: the motor gets the speed worked out (automatic mode, plugin
 * control), and toys and accessories are told. Read and written in one step: a stop, a release or a
 * speed set by hand on another task comes either before it, and is what is read, or after it, and
 * stands. In manual mode the motor has its speed already and is not written.
 */
static void _drive_motor(void) {
    motor_output_lock();
    if (output_state.control_motor) {
        uint8_t speed = orgasm_control_get_motor_speed();
        if (speed != motor_output_speed()) motor_output_set(speed);
    }
    motor_output_poll();
    uint8_t told = motor_output_told_speed();
    motor_output_unlock();
    // Before the speed: the watch is on when the motor starts.
    accessory_driver_alive(told, (uint32_t)(arousal_state.last_update_us / 1000));
    _report_speed_if_due(told);
}

void orgasm_control_init(void) {
    output_state.output_mode = OC_MANUAL_CONTROL;
    output_state.control_state = OC_STATE_RESUMING;
    output_state.resume_start_ms = esp_timer_get_time() / 1000UL;
    output_state.cooldown_start_ms = 0;
    output_state.cooldown_jitter_ms = 0;

    arousal_state.average_size = Config.pressure_smoothing;
    running_average_init(&arousal_state.average, arousal_state.average_size);
    arousal_state.pressure_average = 0;
    arousal_state.primed = false;
    arousal_state.last_update_us = 0;
    arousal_state.tick_s = 0.0f;

    orgasm_detection_init();
}

// Rename to get_vibration_mode_controller();
static const vibration_mode_controller_t* orgasm_control_getVibrationMode() {
    switch (Config.vibration_mode) {
    case Enhancement: return &EnhancementController;

    default:
    case Depletion: return &DepletionController;

    case Pattern: return &PatternController;

    case RampStop: return &RampStopController;

    case Tide: return &TideController;

    case Staircase: return &StaircaseController;

    case Heartbeat: return &HeartbeatController;

    case Surge: return &SurgeController;
    }
}

// Smallest rise that counts: a tenth of the limit unless a fixed gate is configured.
static long _peak_min_amplitude(void) {
    int fixed_gate = Config.arousal_peak_min_amplitude;
    // With cal_enabled the fixed gate scales as the limit does; limit / 10 already has the scale
    // in it.
    if (fixed_gate > 0 && Config.cal_enabled) {
        return arousal_scale_apply(fixed_gate, orgasm_control_get_cal_scale_permille());
    }
    return fixed_gate > 0 ? fixed_gate : orgasm_control_get_effective_threshold() / 10;
}

/**
 * arousal_early_stop: a squeeze adds its height to arousal only when the pressure turns down
 * again, so a squeeze that takes arousal over the limit stops the motor at its peak. This says
 * the same thing while the squeeze is still rising: its rise so far, added now, would take
 * arousal over the limit. The rise is measured exactly as the peak logic in
 * orgasm_control_updateArousal() will measure it (last_value - peak_start, counted only from the
 * gate upward), so it never counts a rise that the peak logic would ignore if the pressure turned
 * down at this step.
 *
 * Read-only: the stored arousal, the display and the event arguments do not change.
 */
static bool _rising_squeeze_over_limit(void) {
    long rise = (long)arousal_state.last_value - (long)arousal_state.peak_start;
    if (rise <= 0 || rise < _peak_min_amplitude()) return false;
    return (long)arousal_state.arousal + rise > (long)orgasm_control_get_effective_threshold();
}

/**
 * The test that stops the motor (RUNNING) and keeps it stopped (COOLDOWN).
 *
 * arousal_early_stop only ever adds a reason: this is the test of every release so far, OR the
 * rising squeeze. With the setting off it is the old test. With it on, and the same state, the
 * motor is stopped at every step at which the old test stops it.
 *
 * The same test must serve both states. With the rising squeeze counted only for the stop, a
 * slow squeeze stopped the motor, the cooldown ran out while the squeeze was still rising (stored
 * arousal still below the limit), the motor restarted, and the squeeze then peaked inside the
 * hold-off: several denials for one squeeze, and the motor on at the peak, where the old test
 * has it off.
 */
static control_over_t _over_limit_reason(void) {
    if (arousal_state.arousal > orgasm_control_get_effective_threshold()) return CONTROL_OVER_LIMIT;
    if (Config.arousal_early_stop && _rising_squeeze_over_limit()) return CONTROL_OVER_EARLY_STOP;
    return CONTROL_OVER_NONE;
}

static bool _over_limit(void) {
    return _over_limit_reason() != CONTROL_OVER_NONE;
}

/**
 * Resize the pressure averaging window when pressure_smoothing has changed, so a change from
 * the console, WebSocket configSet or a plugin applies on the next tick instead of after a restart.
 *
 * Runs on the control task only, which is the only code that touches arousal_state.average:
 * other tasks read arousal_state.pressure_average, so freeing the old window here cannot leave
 * anyone reading freed memory. Not called from an ISR.
 *
 * The new window is filled with the current average, so the average carries on from where it
 * was instead of dropping to 0 or jumping to the latest reading (with "Use average values" on, a
 * jump would look like a peak). If the new window cannot be allocated the old one stays in use;
 * this is logged once per value and tried again when the value next changes.
 */
static void _apply_pressure_smoothing(void) {
    // Read once: another task can change it at any moment. configSet stores a value before it is
    // range-checked, so 0 can arrive; it keeps the current window until the checked value lands.
    uint8_t size = Config.pressure_smoothing;
    if (size == arousal_state.average_size || size < 1) return;
    arousal_state.average_size = size;

    running_average_t* next = NULL;
    running_average_init(&next, size);
    if (next == NULL) {
        ESP_LOGW(
            TAG,
            "pressure_smoothing %u: not enough memory, keeping %u",
            (unsigned)size,
            arousal_state.average != NULL ? (unsigned)arousal_state.average->window : 0U
        );
        return;
    }

    if (arousal_state.primed) {
        uint16_t avg = arousal_state.average != NULL
                           ? running_avergae_get_average(arousal_state.average)
                           : arousal_state.pressure_value;
        for (size_t i = 0; i < next->window; i++) {
            running_average_add_value(next, avg);
        }
    }

    running_average_t* old = arousal_state.average;
    arousal_state.average = next;
    running_average_dispose(old);
    ESP_LOGI(TAG, "pressure_smoothing now %u", (unsigned)size);
}

static void _take_pressure(uint16_t reading);

/**
 * Main orgasm detection / edging algorithm happens here.
 * This runs once per control tick. Everything that is a rate (decay, ramps, filters) uses the
 * measured tick length, so the result does not depend on how often the tick runs.
 */
static void orgasm_control_updateArousal() {
    // Decay stale arousal value.
    //
    // Up to 2.1.0 this ran once per control tick on a whole-number arousal: multiply by
    // (rate/100)^(1/50) and round down. Rounding down removes a whole number of points per tick,
    // never less than one, so the tail of every decay is a straight line of about 35 points per
    // second whatever the rate. Tuned devices depend on that shape. It is reproduced here: work
    // out what one such tick would remove from the whole-number part, exactly as before, then
    // remove that in proportion to the time that really passed (OC_LEGACY_TICK_S per old tick).
    float decay_rate = Config.arousal_decay_rate;
    if (decay_rate < 1) decay_rate = 1;
    if (decay_rate > 99) decay_rate = 99;
    if (Config.arousal_decay_mode == 1) {
        // Optional: plain exponential, the setting is the percentage retained per second.
        _set_arousal(
            arousal_state.arousal_exact * powf(decay_rate / 100.0f, arousal_state.tick_s)
        );
    } else {
        float step_factor = expf(logf(decay_rate / 100.0f) / OC_DECAY_RATE_STEPS);
        float whole = floorf(arousal_state.arousal_exact);
        float step_loss = whole - floorf(whole * step_factor);
        if (step_loss < 1.0f) step_loss = 1.0f; // a remainder below one point still drains away
        _set_arousal(
            arousal_state.arousal_exact - step_loss * (arousal_state.tick_s / OC_LEGACY_TICK_S)
        );
    }

    // Acquire new pressure and take average. A sensor fault is left out: the last good reading
    // stands, and nothing below is worked out from it (util/pressure_fault.h).
    uint16_t reading = eom_hal_get_pressure_reading();
#ifdef EOM_ADC_FAULT_TEST
#pragma message "EOM_ADC_FAULT_TEST: pressure sensor faults are simulated (bench test, never a release)"
    // Bench test of the sensor fault stop: from EOM_ADC_FAULT_TEST seconds after power-on, the
    // reading is the fault value for 10 s of every 30 s (trip, hold, recovery).
    {
        int64_t s = esp_timer_get_time() / 1000000 - (EOM_ADC_FAULT_TEST);
        if (s >= 0 && s % 30 < 10) reading = EOM_HAL_PRESSURE_FAULT;
    }
#endif
    arousal_state.fault_result =
        pressure_fault_update(&pressure_fault, reading, (unsigned long)(esp_timer_get_time() / 1000));
    arousal_state.sample_faulted = pressure_fault_is_fault(reading);
    if (!arousal_state.sample_faulted) _take_pressure(reading);

    // Update accessories:
    if (arousal_state.update_flag) {
        event_manager_dispatch(EVT_AROUSAL_CHANGE, NULL, arousal_state.arousal);
        // websocket_driver_broadcast_arousal(arousal_state.arousal);

        // Update LED for Arousal Color
        if (output_state.output_mode == OC_AUTOMAITC_CONTROL) {
            float arousal_perc = orgasm_control_get_arousal_percent() * 255.0f;
            if (arousal_perc > 255.0f) arousal_perc = 255.0f;
            knob_light_set(arousal_perc, 255 - arousal_perc, 0);
        }
    }
}

/**
 * A good pressure reading: the averaging window, the inflation check and the peak logic that
 * raises arousal. Not called for a sensor fault.
 */
static void _take_pressure(uint16_t reading) {
    arousal_state.pressure_value = reading;
    _apply_pressure_smoothing();
    if (!arousal_state.primed && arousal_state.average != NULL) {
        // Fill the averaging window with the first reading so the average does not climb from zero.
        for (size_t i = 1; i < arousal_state.average->window; i++) {
            running_average_add_value(arousal_state.average, arousal_state.pressure_value);
        }
    }
    running_average_add_value(arousal_state.average, arousal_state.pressure_value);
    arousal_state.pressure_average = running_avergae_get_average(arousal_state.average);
    // Inflation check: shown only, changes nothing here (util/inflation.h).
    inflation_update(
        &inflation_state, (uint32_t)(esp_timer_get_time() / 1000), arousal_state.pressure_average,
        motor_output_speed() > 0
    );
    long p_avg = arousal_state.pressure_average;
    long p_check = Config.use_average_values ? p_avg : arousal_state.pressure_value;

    if (!arousal_state.primed) {
        // Start the peak tracker at the first reading. Starting it at zero counted power-on as
        // one peak as tall as the resting pressure.
        arousal_state.last_value = p_check;
        arousal_state.peak_start = p_check;
        arousal_state.primed = true;
    }

    // Optional: let the low point creep up toward the current pressure, so that a slow upward
    // drift of the resting pressure is not counted as a series of peaks. Each setting is read
    // once: another task can change it between two reads.
    int drift_follow_s = Config.arousal_drift_follow_s;
    if (drift_follow_s > 0) {
        if (fabsf((float)arousal_state.peak_start - arousal_state.trough_exact) > 1.0f) {
            arousal_state.trough_exact = (float)arousal_state.peak_start; // the peak logic moved it
        }
        if ((float)p_check > arousal_state.trough_exact) {
            arousal_state.trough_exact +=
                ((float)p_check - arousal_state.trough_exact) *
                (1.0f - expf(-arousal_state.tick_s / (float)drift_follow_s));
            arousal_state.peak_start = (uint16_t)arousal_state.trough_exact;
        }
    }

    long peak_min_amplitude = _peak_min_amplitude();

    // Increment arousal
    if (p_check < arousal_state.last_value) {                      // falling edge of peak
        if (arousal_state.last_value > arousal_state.peak_start) { // first tick past peak?
            if (arousal_state.last_value - arousal_state.peak_start >= peak_min_amplitude) { // big peak

                _set_arousal(
                    arousal_state.arousal_exact +
                    (float)(arousal_state.last_value - arousal_state.peak_start)
                );

                arousal_state.peak_start = p_check;
            }
        }

        if (p_check < arousal_state.peak_start) {
            // run this value down to a new minimum after a peak detected.
            arousal_state.peak_start = p_check;
        }
    }

    arousal_state.last_value = p_check;
}

/**
 * EVT_ROUND_START is due: automatic mode has started the motor. Set by whatever starts it (any task),
 * sent by the control step once the motor runs, so that a slow handler does not hold up the start and
 * no event comes from inside a plugin's handler. Every other change of the mode takes it back.
 */
typedef enum { ROUND_NONE, ROUND_FIRST, ROUND_AFTER_PAUSE } round_due_t;
static uint8_t round_due;

static void _set_round_due(round_due_t due) {
    __atomic_store_n(&round_due, (uint8_t)due, __ATOMIC_RELAXED);
}

static void _report_round_if_due(void) {
    uint8_t due = __atomic_exchange_n(&round_due, ROUND_NONE, __ATOMIC_RELAXED);
    // A stop or another mode since: no round.
    if (due == ROUND_NONE || motor_output_stopped() ||
        output_state.output_mode != OC_AUTOMAITC_CONTROL) {
        return;
    }
    event_manager_dispatch(EVT_ROUND_START, NULL, due == ROUND_AFTER_PAUSE ? 1 : 0);
}

// A speed that automatic mode has worked out, unless the motor has changed hands since `seen` was
// read from handovers.
static void _set_automatic_speed(uint32_t seen, float speed) {
    motor_output_lock();
    if (handovers == seen) output_state.motor_speed = speed;
    motor_output_unlock();
}

static void orgasm_control_updateMotorSpeed() {
    motor_output_lock();
    bool manual = !output_state.control_motor;
    bool plugin = output_state.output_mode == OC_PLUGIN_CONTROL;
    uint32_t seen = handovers;
    float speed = output_state.motor_speed; // this step's, until _set_automatic_speed
    motor_output_unlock();

    if (manual) {
        _drive_motor();
        return;
    }

    if (plugin) {
        // A plugin owns motor_speed directly via set_motor_speed(); the
        // automatic edging state machine stands down entirely.
        _drive_motor();
        return;
    }

    const vibration_mode_controller_t* controller = orgasm_control_getVibrationMode();
    if (controller != output_state.controller) {
        // Vibration Mode changed in a session: the new mode starts at its start speed, not at the
        // speed it was left with the last time it ran.
        output_state.controller = controller;
        float first = controller->start();
        if (output_state.control_state != OC_STATE_COOLDOWN) speed = first;
    }
    controller->tick(speed, arousal_state.arousal);

    unsigned long now_ms = esp_timer_get_time() / 1000UL;

    switch (output_state.control_state) {
    case OC_STATE_RUNNING: {
        // Motor is on, arousal detection active.
        float next_speed = controller->increment();
        update_check(speed, next_speed);

        if (speed > Config.motor_max_speed) {
            speed = Config.motor_max_speed;
        }

        // Detect arousal threshold breach (guard: hold-off must have elapsed). The reason is
        // kept for the denial event; the test is _over_limit().
        control_over_t over = _over_limit_reason();
        if (over != CONTROL_OVER_NONE &&
            Config.motor_max_speed > 0 && // not the speed: Depletion eases to 0 at the limit
            (now_ms - output_state.resume_start_ms) >= (unsigned long)Config.arousal_holdoff_ms) {
            float edge_response = controller->on_edge();

            if (edge_response <= 0) {
                // Denial: transition RUNNING -> COOLDOWN
                output_state.control_state = OC_STATE_COOLDOWN;
                output_state.cooldown_start_ms = now_ms;
                // Read once: a client can set it to 0 in between. esp_random(), not random(): that
                // one is never seeded, so the pauses were the same after every power-on.
                int jitter_max = Config.cooldown_random_ms;
                output_state.cooldown_jitter_ms =
                    jitter_max > 0 ? esp_random() % (unsigned long)jitter_max : 0;
                controller->stop();
                // Before the event: its handlers (plugins) run first and can take their time. The
                // toys are told at the end of this step (_drive_motor).
                speed = 0;
                motor_output_lock();
                output_state.motor_speed = 0;
                motor_output_set(0);
                motor_output_unlock();
                arousal_state.update_flag = ocTRUE;
                // Handlers get the arguments they always got; one that wants the reason asks.
                denial_reason = control_over_name(over);
                event_manager_dispatch(EVT_ORGASM_DENIAL, NULL, arousal_state.arousal);
                denial_reason = NULL;
                ESP_LOGD(
                    TAG, "RUNNING -> COOLDOWN (jitter: %lu ms)", output_state.cooldown_jitter_ms
                );
            } else {
                // Permit: stay running at the returned speed
                speed = edge_response;
                _set_automatic_speed(seen, speed);
                arousal_state.update_flag = ocTRUE;
                event_manager_dispatch(EVT_ORGASM_PERMIT, NULL, arousal_state.arousal);
            }
        }
        break;
    }

    case OC_STATE_COOLDOWN: {
        // Motor is off, waiting for cooldown to expire.
        speed = 0;

        // Anti-twitch: reset cooldown timer on arousal spike. The motor stays off while over the
        // limit, also with no cooldown at all (delay and jitter 0), whose time is up at once.
        if (_over_limit()) {
            output_state.cooldown_start_ms = now_ms;
            break;
        }

        // Check if cooldown period has elapsed
        unsigned long cooldown_total =
            (unsigned long)Config.cooldown_delay_ms + output_state.cooldown_jitter_ms;
        if ((now_ms - output_state.cooldown_start_ms) >= cooldown_total) {
            // Transition COOLDOWN -> RESUMING
            output_state.control_state = OC_STATE_RESUMING;
            output_state.resume_start_ms = now_ms;
            speed = controller->start();
            _set_round_due(ROUND_AFTER_PAUSE);
            ESP_LOGD(TAG, "COOLDOWN -> RESUMING");
        }
        break;
    }

    case OC_STATE_RESUMING: {
        // Motor restarting, hold-off timer active.
        float next_speed = controller->increment();
        update_check(speed, next_speed);

        if (speed > Config.motor_max_speed) {
            speed = Config.motor_max_speed;
        }

        // Check if hold-off period has elapsed
        if ((now_ms - output_state.resume_start_ms) >= (unsigned long)Config.arousal_holdoff_ms) {
            output_state.control_state = OC_STATE_RUNNING;
            ESP_LOGD(TAG, "RESUMING -> RUNNING");
        }
        break;
    }

    default:
        // recover from corrupted state
        output_state.control_state = OC_STATE_RESUMING;
        output_state.resume_start_ms = now_ms;
        break;
    }

    _set_automatic_speed(seen, speed);
    _drive_motor();
    _report_round_if_due();
}

orgasm_output_mode_t orgasm_control_get_output_mode(void) {
    return output_state.output_mode;
}

const char* orgasm_control_get_output_mode_str(void) {
    if (output_state.output_mode < _OC_MODE_MAX) {
        return orgasm_output_mode_str[output_state.output_mode];
    } else {
        return "";
    }
}

orgasm_output_mode_t orgasm_control_str_to_output_mode(const char* str) {
    for (int i = 0; i < _OC_MODE_MAX; i++) {
        if (!strcasecmp(str, orgasm_output_mode_str[i])) {
            return (orgasm_output_mode_t)i;
        }
    }

    return -1;
}

/**
 * @deprecated Recording functions now delegate to data_logger module.
 * Use data_logger_start_recording(), data_logger_stop_recording(),
 * and data_logger_is_recording() directly.
 */

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

void orgasm_control_start_recording() {
    data_logger_start_recording();
}

void orgasm_control_stop_recording() {
    data_logger_stop_recording();
}

oc_bool_t orgasm_control_is_recording() {
    return (oc_bool_t)data_logger_is_recording();
}

#pragma GCC diagnostic pop

/**
 * End of a control sample: set its time and publish what readers on other tasks may ask for,
 * as one step.
 */
static void _publish_sample(unsigned long sample_ms) {
    // Read once each: the WebSocket and plugin tasks can change the mode at any moment.
    oc_control_state_t state = output_state.control_state;
    bool automatic = output_state.output_mode == OC_AUTOMAITC_CONTROL;
    int threshold = orgasm_control_get_effective_threshold();
    const char* ctl = control_state_name((int)state);
    uint32_t left_ms = 0;

    if (automatic && state == OC_STATE_COOLDOWN) {
        left_ms = control_cooldown_left_ms(
            output_state.cooldown_start_ms, Config.cooldown_delay_ms,
            output_state.cooldown_jitter_ms, sample_ms
        );
    }

    portENTER_CRITICAL(&sample_lock);
    arousal_state.last_update_ms = sample_ms;
    sample_info.seq++;
    sample_info.sample_ms = sample_ms;
    sample_info.threshold = threshold;
    sample_info.trough = arousal_state.peak_start;
    sample_info.ctl = ctl;
    sample_info.ctl_left_ms = left_ms;
    portEXIT_CRITICAL(&sample_lock);
}

void orgasm_control_get_sample_info(orgasm_control_sample_info_t* info) {
    portENTER_CRITICAL(&sample_lock);
    *info = sample_info;
    portEXIT_CRITICAL(&sample_lock);
}

const char* orgasm_control_get_denial_reason(void) {
    return denial_reason;
}

static void _apply_stop(void);
static void _sensor_fault_step(void);

void orgasm_control_tick() {
    // First, and on every pass of the main loop (not only when a step is due): a stop that
    // arrived since the last pass, or anything that moved away from it while it is latched.
    _apply_stop();

    // Read the setting once. Another task can change it at any moment (configSet stores a value
    // before it is range-checked), and a 0 arriving between a check and the division below
    // would crash the device.
    int update_hz = Config.update_frequency_hz;
    if (update_hz <= 0) return;

    int64_t now_us = esp_timer_get_time();
    unsigned long millis = now_us / 1000UL;
    unsigned long update_frequency_ms = 1000UL / (unsigned long)update_hz;

    if (millis - arousal_state.last_update_ms > update_frequency_ms) {
        // Time since the previous tick, in seconds. The first tick has no previous tick and
        // counts as zero. See OC_TICK_MAX_S for the upper limit.
        float tick_s = 0.0f;
        if (arousal_state.last_update_us != 0) {
            tick_s = (float)(now_us - arousal_state.last_update_us) / 1000000.0f;
            if (tick_s < 0.0f) tick_s = 0.0f;
            float tick_max_s = 2.0f / (float)update_hz;
            if (tick_max_s < OC_TICK_MAX_S) tick_max_s = OC_TICK_MAX_S;
            if (tick_s > tick_max_s) tick_s = tick_max_s;
        }
        arousal_state.tick_s = tick_s;
        arousal_state.last_update_us = now_us;

        // Before the step reads any setting: one changed from here on counts for the next row.
        data_logger_step_begins();
        orgasm_control_updateArousal();
        _sensor_fault_step();
        orgasm_control_updateMotorSpeed();

        // Orgasm detection — runs after arousal and motor updates. Not for a sensor fault: the
        // detector would see the last good reading held, as if the pressure stood still.
        if (!arousal_state.sample_faulted) {
            long p_check_for_det = Config.use_average_values
                                       ? orgasm_control_get_average_pressure()
                                       : arousal_state.pressure_value;
            orgasm_detection_tick((uint16_t)p_check_for_det, arousal_state.arousal);
        }

        // Clench arousal boost: add to arousal while in sustained/rhythmic phase (from a reading,
        // so not for a sensor fault)
        if (Config.od_clench_arousal_boost && !arousal_state.sample_faulted) {
            if (orgasm_detection_boost_active()) {
                // The setting is points per tick of the length the loop has always run at.
                _set_arousal(
                    arousal_state.arousal_exact + (float)Config.od_clench_arousal_boost_amount *
                                                      (arousal_state.tick_s / OC_LEGACY_TICK_S)
                );
                arousal_state.update_flag = ocTRUE;
            }
        }

        _publish_sample(millis);

        // Data logging (CSV + serial) handled by data_logger module
        data_logger_tick(arousal_state.last_update_ms);
    }
}

unsigned long orgasm_control_get_last_update_ms(void) {
    return arousal_state.last_update_ms;
}

oc_bool_t orgasm_control_updated() {
    return arousal_state.update_flag;
}

void orgasm_control_clear_update_flag(void) {
    arousal_state.update_flag = ocFALSE;
}

/**
 * Returns a normalized motor speed from 0..255: the speed the motor is to have, so in automatic mode
 * with a plugin's scale applied.
 * @return normalized motor speed byte
 */
uint8_t orgasm_control_get_motor_speed() {
    float stored = output_state.motor_speed; // read once: another task may set it
    uint8_t speed = stored < 0 ? 0 : stored > 255 ? 255 : (uint8_t)floor(stored);
    orgasm_output_mode_t mode = output_state.output_mode;
    if (mode == OC_MANUAL_CONTROL) return speed;
    uint8_t scale = mode == OC_AUTOMAITC_CONTROL ? motor_scale : carried_scale;
    return motor_scale_apply(speed, scale, Config.motor_min_speed);
}

void orgasm_control_set_motor_scale(const char* owner, const void* holder, int percent) {
    char name[sizeof(scale_owner)];
    name_cut(name, sizeof(name), owner);
    uint8_t scale = motor_scale_clamp(percent);
    motor_output_lock();
    // Not in manual mode (a stop has set it before anything else): the scale belongs to a session, and
    // one set late by a plugin that has not heard of the stop yet would be there in the next.
    if (output_state.output_mode != OC_MANUAL_CONTROL) {
        forget_scale();
        if (scale != MOTOR_SCALE_NONE) {
            motor_scale = scale;
            scale_holder = holder;
            memcpy(scale_owner, name, sizeof(scale_owner));
        }
        scaler = holder;
    }
    motor_output_unlock();
    // The control step writes the new speed.
}

int orgasm_control_get_motor_scale(void) {
    return motor_scale;
}

void orgasm_control_plugin_off(const char* owner) {
    char name[NAME_CUT_PLUGIN_MAX + 1];
    name_cut(name, sizeof(name), owner);
    if (name[0] == '\0') return;
    motor_output_lock();
    if (strcasecmp(name, scale_owner) == 0) forget_scale();
    if (strcasecmp(name, raiser_owner) == 0) forget_offset();
    motor_output_unlock();
    arousal_state.update_flag = ocTRUE;
}

bool orgasm_control_set_motor_pulse(const char* owner, const void* holder, int bpm, int duty) {
    if (holder == NULL || !motor_output_pulse_ready()) return false;
    char name[sizeof(pulse_owner)];
    name_cut(name, sizeof(name), owner);
    motor_output_lock();
    // Not in manual mode, so not after a stop either: as for the scale.
    bool taken = !motor_output_stopped() &&
                 (output_state.output_mode == OC_AUTOMAITC_CONTROL || has_motor(holder));
    if (taken) {
        pulse_holder = holder;
        memcpy(pulse_owner, name, sizeof(pulse_owner));
        plugin_errors_clear(&pulse_errors);
        motor_output_set_pulse(bpm, duty);
    }
    motor_output_unlock();
    return taken;
}

void orgasm_control_end_motor_pulse(const void* holder) {
    motor_output_lock();
    if (pulses_motor(holder)) forget_pulse();
    motor_output_unlock();
}

size_t orgasm_control_get_pulse_owner(char* out, size_t out_size) {
    if (out == NULL || out_size == 0) return 0;
    char copy[sizeof(pulse_owner)];
    motor_output_lock();
    memcpy(copy, pulse_owner, sizeof(copy));
    motor_output_unlock();
    return name_cut(out, out_size, copy);
}

bool orgasm_control_pulsed_by(const char* owner) {
    char name[sizeof(pulse_owner)], by[sizeof(pulse_owner)];
    name_cut(name, sizeof(name), owner);
    return orgasm_control_get_pulse_owner(by, sizeof(by)) > 0 && strcasecmp(name, by) == 0;
}

float orgasm_control_get_motor_speed_percent() {
    return (float)orgasm_control_get_motor_speed() / 255.0f;
}

uint16_t orgasm_control_get_arousal() {
    return arousal_state.arousal;
}

float orgasm_control_get_arousal_percent() {
    return (float)arousal_state.arousal / orgasm_control_get_effective_threshold();
}

void orgasm_control_increment_arousal_threshold(int threshold) {
    int current = Config.sensitivity_threshold;
    // 64-bit: long is 32 bits on this target, and a plugin can pass any int.
    int64_t next = (int64_t)current + threshold;
    if (threshold > 0) {
        // The knob had no upper end: a long turn could set a limit arousal never reaches, so the
        // motor never stopped. Stop where the menu stops, without lowering a higher value that was
        // set on purpose in the config file or over the API.
        int cap = current > OC_AROUSAL_LIMIT_MENU_MAX ? current : OC_AROUSAL_LIMIT_MENU_MAX;
        if (next > cap) next = cap;
    }
    if (next < 10) next = 10;
    orgasm_control_set_arousal_threshold((int)next);
}

void orgasm_control_set_arousal_threshold(int threshold) {
    // Sensitivity threshold of 0 prevents horrible issues from happening.
    // It also prevents confusing the customers, which is a big win I'd say.
    // The top matches the config file limit (arousal is a 16-bit value).
    if (threshold > 65535) threshold = 65535;
    Config.sensitivity_threshold = threshold >= 10 ? threshold : 10;
    config_enqueue_save(300);
}

int orgasm_control_get_arousal_threshold(void) {
    return Config.sensitivity_threshold;
}

int orgasm_control_get_arousal_threshold_in_force(void) {
    return arousal_scale_apply(Config.sensitivity_threshold, orgasm_control_get_cal_scale_permille());
}

// A plugin sets the limit in the counts it reads (get_arousal_threshold): with Limit Scaling on,
// those are the saved limit times the scale, so the value is converted back before it is saved.
// A plugin that writes back what it read then changes nothing, instead of multiplying the saved
// limit by the scale each time. At x1 (or cal_enabled off) these are the plain calls.
void orgasm_control_set_arousal_threshold_in_force(int threshold) {
    int permille = orgasm_control_get_cal_scale_permille();
    orgasm_control_set_arousal_threshold(
        arousal_scale_saved_for(threshold, permille, Config.sensitivity_threshold)
    );
}

void orgasm_control_increment_arousal_threshold_in_force(int amount) {
    int permille = orgasm_control_get_cal_scale_permille();
    if (permille == AROUSAL_SCALE_ONE) {
        orgasm_control_increment_arousal_threshold(amount);
        return;
    }
    int current = Config.sensitivity_threshold;
    int64_t target = (int64_t)arousal_scale_apply(current, permille) + amount;
    if (target < 1) target = 1; // saved as 1 at least, then held at 10 as any limit
    if (target > INT32_MAX) target = INT32_MAX;
    int64_t saved = arousal_scale_saved_for((int)target, permille, current);
    // The difference in saved counts, through the plain call for its lower and upper ends.
    int64_t delta = saved - current;
    if (delta < INT32_MIN) delta = INT32_MIN;
    orgasm_control_increment_arousal_threshold((int)delta);
}

// Arousal Limit + the plugin's offset, held at arousal_limit_floor_percent of the Arousal Limit
// (off by default) and never below 10.
int orgasm_control_get_effective_threshold(void) {
    // Pressure calibration: the saved limit is in the units of the reference calibration, and
    // today's clench size converts it to today's counts. A plugin reads that limit in force
    // (get_arousal_threshold) and sets its offset in the same counts, so the offset and the floor
    // apply to the converted limit. With cal_enabled off the limit in force is the saved one.
    return arousal_limit_effective(
        orgasm_control_get_arousal_threshold_in_force(), threshold_offset,
        Config.arousal_limit_floor_percent
    );
}

// The base of the orgasm detector's arousal gates: the limit in use, but an offset that raises it
// is left out (arousal_limit_gate_base). The offset is read once.
int orgasm_control_get_detector_gate_base(void) {
    int offset = threshold_offset;
    return arousal_limit_gate_base(
        orgasm_control_get_arousal_threshold_in_force(), offset, Config.arousal_limit_floor_percent
    );
}

int orgasm_control_get_cal_scale_permille(void) {
    if (!Config.cal_enabled) return AROUSAL_SCALE_ONE;
    return arousal_scale_permille(Config.cal_clench, Config.cal_ref_clench);
}

void orgasm_control_set_threshold_offset(const char* owner, const void* holder, int offset) {
    char name[sizeof(raiser_owner)];
    name_cut(name, sizeof(name), owner);
    motor_output_lock();
    forget_offset();
    // A raise not in manual mode, as for the scale: one set late by a plugin that has not heard of a
    // stop yet would be there in the next session. (No holder: the replay tool, which follows the
    // limit of a recording.)
    if (offset <= 0 || holder == NULL) {
        threshold_offset = offset;
    } else if (output_state.output_mode != OC_MANUAL_CONTROL) {
        threshold_offset = offset;
        raiser = holder;
        memcpy(raiser_owner, name, sizeof(raiser_owner));
    }
    motor_output_unlock();
    arousal_state.update_flag = ocTRUE;
}

int orgasm_control_get_threshold_offset(void) {
    return threshold_offset;
}

/**
 * A plugin asks for motor control, automatic mode or a speed: false while the user stop is
 * latched. The first refusal after a stop is logged; the others are not, so a plugin that keeps
 * asking (smart-lock on every tick) fills neither the log nor the screen.
 */
bool orgasm_control_plugin_allowed(const char* what) {
    portENTER_CRITICAL(&stop_lock);
    stop_plugin_t verdict = stop_latch_plugin(&stop_latch);
    portEXIT_CRITICAL(&stop_lock);

    if (verdict == STOP_PLUGIN_ALLOWED) return true;
    if (verdict == STOP_PLUGIN_REFUSED_LOG) {
        ESP_LOGW(TAG, "Stopped by the user: plugin %s refused until a user action", what);
    }
    return false;
}

bool orgasm_control_start_automatic_control(void) {
    if (!orgasm_control_plugin_allowed("start_automatic_control")) return false;
    if (motor_output_held()) return false; // before the pause is touched
    // A plugin that starts automatic mode has made its own rest: at once, without what is left of a
    // pause (_pause_left()).
    if (output_state.output_mode != OC_AUTOMAITC_CONTROL) {
        output_state.control_state = OC_STATE_RESUMING;
    }
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    return output_state.output_mode == OC_AUTOMAITC_CONTROL;
}

uint16_t orgasm_control_get_last_pressure() {
    return arousal_state.pressure_value;
}

int orgasm_control_get_inflation_percent(void) {
    return inflation_get_percent(&inflation_state);
}

int orgasm_control_get_inflation_status(void) {
    return (int)inflation_get_status(&inflation_state, Config.inflation_target_percent);
}

uint16_t orgasm_control_get_average_pressure() {
    // Never the window itself: the control task can replace and free it at any time.
    return arousal_state.pressure_average;
}

void orgasm_control_control_motor(orgasm_output_mode_t control) {
    orgasm_control_set_output_mode(control);
}

// The one place that changes the output mode; false if it was refused. `caller`, if not NULL, is a
// plugin's holder: for manual mode it gives the motor back, which only the plugin that has it can;
// for plugin control it takes the motor, named `owner`. Neither while a stop holds.
static bool _change_mode(orgasm_output_mode_t mode, const char* owner, const void* caller);
// The stop. `only_for`: only if this plugin (its holder) has the motor or its pulses run.
static void _stop(orgasm_stop_cause_t cause, const void* only_for);

bool orgasm_control_request_plugin_control(const char* owner, const void* holder) {
    if (!orgasm_control_plugin_allowed("request_motor_control")) return false;
    // Not during a firmware update: the mode and the name stay as they were.
    if (update_mode_active()) return true;
    return _change_mode(OC_PLUGIN_CONTROL, owner, holder);
}

void orgasm_control_plugin_gone(const void* holder) {
    if (holder == NULL) return;
    _stop(OC_STOP_PLUGIN_GONE, holder);
    motor_output_lock();
    if (plugin_holder == holder) forget_owner();
    if (scale_holder == holder || scaler == holder) forget_scale();
    if (raiser == holder) forget_offset();
    motor_holders_gone(&motor_holders, holder);
    motor_output_unlock();
}

void orgasm_control_plugin_error(const void* holder) {
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    motor_output_lock();
    bool failed = (has_motor(holder) && plugin_errors_add(&plugin_errors, now_ms)) ||
                  (scales_motor(holder) && plugin_errors_add(&scaler_errors, now_ms)) ||
                  (pulses_motor(holder) && plugin_errors_add(&pulse_errors, now_ms));
    // Not a stop: automatic mode goes on with the user's own limit, and stops at once if it is over.
    bool lowered = holder != NULL && raiser == holder && plugin_errors_add(&raiser_errors, now_ms);
    if (lowered) forget_offset();
    motor_output_unlock();
    if (lowered) {
        ESP_LOGW(TAG, "The plugin that raised the limit keeps failing: back to the Arousal Limit");
        arousal_state.update_flag = ocTRUE;
    }
    if (failed) _stop(OC_STOP_PLUGIN_ERRORS, holder);
}

size_t orgasm_control_get_plugin_owner(char* out, size_t out_size) {
    if (out == NULL || out_size == 0) return 0;
    char copy[sizeof(plugin_owner)];
    motor_output_lock();
    memcpy(copy, plugin_owner, sizeof(copy));
    motor_output_unlock();
    // Only while a plugin has the motor: a stop sets manual mode without set_output_mode.
    if (output_state.output_mode != OC_PLUGIN_CONTROL) copy[0] = '\0';
    return name_cut(out, out_size, copy);
}

bool orgasm_control_release_plugin_control(const void* holder) {
    return holder != NULL && _change_mode(OC_MANUAL_CONTROL, NULL, holder);
}

oc_bool_t orgasm_control_is_plugin_control(void) {
    return output_state.output_mode == OC_PLUGIN_CONTROL ? ocTRUE : ocFALSE;
}

void orgasm_control_set_motor_speed(uint8_t speed) {
    if (update_mode_active()) {
        if (speed) return;
    }
    motor_output_lock();
    if (speed > 0 && motor_output_held()) {
        // Not kept for later either: the motor would start by itself once the wait is over.
        motor_output_unlock();
        return;
    }
    hand_speeds++;
    output_state.motor_speed = speed;
    motor_output_set(speed);
    if (speed == 0) speed_report_due = true;
    motor_output_unlock();
    arousal_state.update_flag = ocTRUE;
    ui_redraw_all();
}

uint32_t orgasm_control_hand_speed_count(void) {
    return hand_speeds;
}

void orgasm_control_report_speed(void) {
    speed_report_due = true;
}

void orgasm_control_hold_starts(bool hold) {
    motor_output_lock();
    motor_output_hold(hold);
    motor_output_unlock();
}

bool orgasm_control_starts_held(void) {
    return motor_output_held();
}

bool orgasm_control_stop_due(void) {
    portENTER_CRITICAL(&stop_lock);
    bool due = stop_latch.seq != stop_applied_seq;
    portEXIT_CRITICAL(&stop_lock);
    return due;
}

void orgasm_control_stop_before_wait(void) {
    // A stop since the last pass has set manual mode already: the lines below find nothing to change,
    // and plugins would hear of the mode only at the next control step, after the wait.
    _apply_stop();
    orgasm_control_set_motor_speed(0);
    if (output_state.output_mode != OC_MANUAL_CONTROL) {
        orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    }
    // The lines above write the device's own motor; the others are told at the next control step,
    // which comes only after the wait. A menu calls this, so not from inside a plugin's handler.
    speed_report_due = false;
    accessory_driver_release();
    _report_speed(0);
}

oc_plugin_speed_t orgasm_control_set_motor_speed_direct(const void* holder, uint8_t speed) {
    if (!orgasm_control_plugin_allowed("set_motor_speed")) return OC_PLUGIN_SPEED_STOPPED;
    bool updating = speed && update_mode_active();
    oc_plugin_speed_t result = OC_PLUGIN_SPEED_OK;
    motor_output_lock();
    if (motor_output_stopped()) {
        // A stop since the check above. One from here on zeroes the speed after this (under this
        // lock too).
        result = OC_PLUGIN_SPEED_STOPPED;
    } else if (!has_motor(holder)) {
        result = motor_holders_refuse(&motor_holders, holder) ? OC_PLUGIN_SPEED_NOT_HOLDER
                                                              : OC_PLUGIN_SPEED_NOT_HOLDER_AGAIN;
    } else if (!updating) {
        output_state.motor_speed = speed;
        carried_scale = MOTOR_SCALE_NONE;
        plugin_errors_clear(&plugin_errors);
        motor_holders_drove(&motor_holders, holder);
    }
    motor_output_unlock();
    return result;
}

void orgasm_control_set_output_mode(orgasm_output_mode_t mode) {
    if (mode != OC_MANUAL_CONTROL && update_mode_active()) return;
    _change_mode(mode, NULL, NULL);
}

void orgasm_control_start_session(bool client) {
    bool was_on = output_state.output_mode == OC_AUTOMAITC_CONTROL;
    orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
    // Not started: a firmware update runs. After EVT_MODE_SET, which the line above sends.
    if (was_on || output_state.output_mode != OC_AUTOMAITC_CONTROL) return;
    event_manager_dispatch(EVT_SESSION_START, NULL, client ? 1 : 0);
}

/**
 * The pause after a denial goes on in manual mode, by the clock: whether some of it is left when
 * automatic mode starts again (MANUAL or STOP, then AUTO). As up to 1.2.0, but with the motor off.
 * control_state stays OC_STATE_COOLDOWN in manual mode for this; a plugin that takes the motor or
 * starts automatic mode itself ends the pause.
 */
static bool _pause_left(void) {
    return output_state.control_state == OC_STATE_COOLDOWN &&
           control_cooldown_left_ms(
               output_state.cooldown_start_ms, Config.cooldown_delay_ms,
               output_state.cooldown_jitter_ms, (unsigned long)(esp_timer_get_time() / 1000UL)
           ) > 0;
}

static bool _change_mode(orgasm_output_mode_t mode, const char* owner, const void* caller) {
    char name[sizeof(plugin_owner)];
    name_cut(name, sizeof(name), owner);
    // Who has the motor is checked and changed in one step with the mode.
    motor_output_lock();
    if (mode != OC_MANUAL_CONTROL && motor_output_held()) {
        motor_output_unlock();
        return false;
    }
    if (caller != NULL &&
        (motor_output_stopped() || (mode == OC_MANUAL_CONTROL && !has_motor(caller)))) {
        motor_output_unlock();
        return false;
    }
    orgasm_output_mode_t old = output_state.output_mode;
    if (mode != old || (caller != NULL && plugin_holder != caller)) handovers++;
    uint32_t seen = handovers;
    // Manual mode starts from the speed that was commanded last (see below).
    uint8_t commanded = orgasm_control_get_motor_speed();
    if (mode == OC_PLUGIN_CONTROL && caller != NULL) {
        if (plugin_holder != caller) plugin_errors_clear(&plugin_errors);
        memcpy(plugin_owner, name, sizeof(plugin_owner));
        plugin_holder = caller;
        motor_holders_took(&motor_holders, caller);
    } else if (mode != OC_PLUGIN_CONTROL || old != OC_PLUGIN_CONTROL) {
        // No plugin has the motor any more. (A client's setMode plugin leaves the one that has it.)
        forget_owner();
    }
    bool ends_pulse = mode == OC_MANUAL_CONTROL ||
                      (mode == OC_PLUGIN_CONTROL && plugin_holder != pulse_holder);
    if (pulse_holder != NULL && ends_pulse) {
        // Pulses end with the session, and when another plugin takes the motor. The motor is off
        // then, not at the speed of their time on: that would be steadily on from here.
        output_state.motor_speed = 0;
        motor_output_set(0);
        forget_pulse();
        commanded = 0;
    }
    if (mode == OC_PLUGIN_CONTROL && plugin_holder == NULL) {
        // A client's setMode with no plugin to run the motor: nothing would ever stop it.
        hand_speeds++;
        output_state.motor_speed = 0;
        motor_output_set(0);
        speed_report_due = true;
    } else if (mode == OC_PLUGIN_CONTROL && old == OC_MANUAL_CONTROL) {
        // A plugin starts from the speed the motor has.
        output_state.motor_speed = motor_output_speed();
    } else if (mode == OC_MANUAL_CONTROL && old != OC_MANUAL_CONTROL) {
        // Manual mode starts from the speed that was commanded last, written to the motor now.
        // Not from the motor's last written value: a plugin's set_motor_speed() and the control
        // step's own speed are only written at the next control step, so a plugin that sets 0
        // and releases the motor in one handler would leave it running at its old speed.
        motor_output_set(commanded);
        output_state.motor_speed = motor_output_speed(); // 0 while a stop holds or an update runs
        // Without the speed event: this can run inside a plugin's handler (_report_speed). The next
        // control step sees the new speed and tells the toys.
    }
    if (mode != OC_PLUGIN_CONTROL || old != OC_PLUGIN_CONTROL) {
        carried_scale = mode == OC_PLUGIN_CONTROL && old == OC_AUTOMAITC_CONTROL ? motor_scale
                                                                                 : MOTOR_SCALE_NONE;
    }
    output_state.output_mode = mode;
    output_state.control_motor = mode != OC_MANUAL_CONTROL;
    // A session ends when control returns to manual.
    if (mode == OC_MANUAL_CONTROL) forget_scale();
    motor_output_unlock();

    // A plugin that takes the motor ends the pause after a denial.
    if (mode == OC_PLUGIN_CONTROL) output_state.control_state = OC_STATE_RESUMING;

    if (mode != old) _set_round_due(ROUND_NONE);
    // Entering automatic (from manual or plugin control) restarts the vibration mode, so edging
    // never resumes with a stale cooldown or ramp left over from before a plugin took control.
    // From manual, a pause that is not over yet goes on: the control step starts the vibration mode
    // when it is.
    if (old == OC_MANUAL_CONTROL && mode == OC_AUTOMAITC_CONTROL && _pause_left()) {
        output_state.controller = orgasm_control_getVibrationMode();
        _set_automatic_speed(seen, 0);
    } else if ((old == OC_MANUAL_CONTROL && mode != OC_MANUAL_CONTROL) ||
        (old == OC_PLUGIN_CONTROL && mode == OC_AUTOMAITC_CONTROL)) {
        const vibration_mode_controller_t* controller = orgasm_control_getVibrationMode();
        output_state.controller = controller;
        if (mode != OC_PLUGIN_CONTROL) _set_automatic_speed(seen, controller->start());
        output_state.control_state = OC_STATE_RESUMING;
        output_state.resume_start_ms = esp_timer_get_time() / 1000UL;
        if (mode == OC_AUTOMAITC_CONTROL) _set_round_due(ROUND_FIRST);
    } else if (old != OC_MANUAL_CONTROL && mode == OC_MANUAL_CONTROL) {
        const vibration_mode_controller_t* controller = orgasm_control_getVibrationMode();
        controller->stop();
    }
    // A session ends when control returns to manual.
    if (mode == OC_MANUAL_CONTROL) end_offset();

    knob_light_set(
        (mode + 1) & 0x04 ? 0xFF : 0x00,
        (mode + 1) & 0x02 ? 0xFF : 0x00,
        (mode + 1) & 0x01 ? 0xFF : 0x00
    );

    arousal_state.update_flag = ocTRUE;
    ui_redraw_all();
    event_manager_dispatch(EVT_MODE_SET, NULL, mode);
    return true;
}

void orgasm_control_refresh_led(void) {
    orgasm_output_mode_t mode = output_state.output_mode;

    if (mode == OC_AUTOMAITC_CONTROL) {
        // The arousal colour, as updateArousal sets it on every change of arousal.
        float arousal_perc = orgasm_control_get_arousal_percent() * 255.0f;
        if (arousal_perc > 255.0f) arousal_perc = 255.0f;
        knob_light_set(arousal_perc, 255 - arousal_perc, 0);
    } else {
        // The mode colour, as set_output_mode sets it.
        knob_light_set(
            (mode + 1) & 0x04 ? 0xFF : 0x00,
            (mode + 1) & 0x02 ? 0xFF : 0x00,
            (mode + 1) & 0x01 ? 0xFF : 0x00
        );
    }
}

void orgasm_control_pause_control() {
    output_state.prev_control_motor = output_state.control_motor;
    output_state.control_motor = OC_MANUAL_CONTROL;
}

void orgasm_control_resume_control() {
    output_state.control_motor = output_state.prev_control_motor;
}

/*
 * ---- User stop (WebSocket "stop") ----
 */

static void _stop(orgasm_stop_cause_t cause, const void* only_for) {
    motor_output_lock();
    if (only_for != NULL && !has_motor(only_for) && !pulses_motor(only_for) &&
        !(cause == OC_STOP_PLUGIN_ERRORS && scales_motor(only_for))) {
        motor_output_unlock();
        return;
    }
    // The motor first: 0 now, and nothing but 0 from here on. Then the latch: plugins are refused.
    motor_output_stop();
    portENTER_CRITICAL(&stop_lock);
    stop_latch_engage(&stop_latch);
    last_stop_cause = cause;
    if (cause != OC_STOP_USER) own_stops++;
    // Kept if a user stops too before the main loop has taken it.
    if (cause != OC_STOP_USER && cause != OC_STOP_BUTTON) stop_cause = cause;
    portEXIT_CRITICAL(&stop_lock);

    // Manual mode and motor 0, with plain stores only: no
    // events (plugin handlers run on the caller's task), no UI, no bus, no lock that the control
    // task or a plugin can hold for more than a few instructions (the motor's: a plugin's speed or
    // release is made before this, and undone by it, or refused). control_motor first, so a control
    // step under way that has not reached its own motor write yet takes the manual path. The
    // control task does the rest (_apply_stop). Allowed during a firmware update: it only lowers the
    // outputs.
    output_state.control_motor = OC_MANUAL_CONTROL;
    output_state.prev_control_motor = OC_MANUAL_CONTROL;
    output_state.output_mode = OC_MANUAL_CONTROL;
    handovers++;
    output_state.motor_speed = 0;
    speed_report_due = true;
    forget_scale();
    forget_pulse();
    motor_output_unlock();
    arousal_state.update_flag = ocTRUE;
}

void orgasm_control_stop_for(orgasm_stop_cause_t cause) {
    _stop(cause, NULL);
}

void orgasm_control_stop(void) {
    _stop(OC_STOP_USER, NULL);
}

bool orgasm_control_sensor_fault(void) {
    return sensor_fault_active;
}

bool orgasm_control_sample_faulted(void) {
    return arousal_state.sample_faulted;
}

/**
 * Pressure sensor fault (util/pressure_fault.h), once per control step after the reading. When
 * the fault becomes active the motor is stopped exactly as by the WebSocket "stop" (manual mode,
 * motor 0, the vibration mode stopped, accessories and plugins told, plugins refused until a user
 * action), whatever the mode, manual included. Until it clears (also during the second of good
 * readings that clears it), automatic mode or plugin control started again (a user action ends
 * the stop's hold) is stopped again at the next step; the motor in manual mode is the user's own
 * and is left alone. When the sensor recovers nothing restarts: the user starts again, as after
 * a stop.
 *
 * EVT_SENSOR_FAULT (1 stopped, 0 recovered) tells the screen (a message), the WebSocket clients
 * and plugins, once per fault: 1 when it becomes active, 0 when it clears. A restart stopped again
 * meanwhile is logged only.
 */
static void _sensor_fault_step(void) {
    pressure_fault_result_t result = arousal_state.fault_result;
    bool restart = pressure_fault.active && result != PRESSURE_FAULT_TRIPPED &&
                   output_state.output_mode != OC_MANUAL_CONTROL;

    if (result == PRESSURE_FAULT_TRIPPED || restart) {
        sensor_fault_active = true;
        if (restart) {
            ESP_LOGW(TAG, "Pressure sensor fault not cleared: %s stopped again", orgasm_control_get_output_mode_str());
        } else {
            ESP_LOGE(
                TAG, "Pressure sensor fault: no reading for %lu ms, motor stopped",
                (unsigned long)PRESSURE_FAULT_TRIP_MS
            );
        }
        orgasm_control_stop_for(OC_STOP_SENSOR_FAULT);
        // The control task's part of the stop at once, not at the next pass.
        _apply_stop();
        if (!restart) event_manager_dispatch(EVT_SENSOR_FAULT, NULL, 1);
    } else if (result == PRESSURE_FAULT_RECOVERED) {
        sensor_fault_active = false;
        ESP_LOGI(TAG, "Pressure sensor readings are back; start again by hand");
        arousal_state.update_flag = ocTRUE;
        event_manager_dispatch(EVT_SENSOR_FAULT, NULL, 0);
    }
}

bool orgasm_control_session_running(void) {
    return output_state.output_mode != OC_MANUAL_CONTROL || motor_output_speed() > 0;
}

bool orgasm_control_stop_latched(void) {
    return motor_output_stopped();
}

void orgasm_control_stop_counts(uint32_t* all, uint32_t* own) {
    portENTER_CRITICAL(&stop_lock);
    *all = stop_latch.seq;
    *own = own_stops;
    portEXIT_CRITICAL(&stop_lock);
}

uint32_t orgasm_control_stop_count(void) {
    return stop_latch.seq;
}

orgasm_stop_cause_t orgasm_control_last_stop_cause(void) {
    portENTER_CRITICAL(&stop_lock);
    orgasm_stop_cause_t cause = last_stop_cause;
    portEXIT_CRITICAL(&stop_lock);
    return cause;
}

orgasm_stop_cause_t orgasm_control_take_stop_cause(void) {
    portENTER_CRITICAL(&stop_lock);
    orgasm_stop_cause_t cause = stop_cause;
    stop_cause = OC_STOP_USER;
    portEXIT_CRITICAL(&stop_lock);
    return cause;
}

void orgasm_control_user_input(stop_input_t input, int value) {
    // Only the device's own inputs can be locked out.
    bool locked = (input == STOP_INPUT_BUTTON || input == STOP_INPUT_KNOB) &&
                  control_lock_is_locked();

    motor_output_lock();
    portENTER_CRITICAL(&stop_lock);
    bool cleared = stop_latch_input(&stop_latch, input, value, locked);
    portEXIT_CRITICAL(&stop_lock);
    if (cleared) motor_output_allow();
    motor_output_unlock();

    if (cleared) ESP_LOGI(TAG, "Stop latch cleared by %s", stop_input_name(input));
}

/**
 * The control task's part of a stop, at the start of every pass of the main loop. Runs when a
 * stop arrived since the last pass, and also when anything has moved away from the stop while it
 * is latched (a plugin call that raced the stop, a control step whose motor write raced it): the
 * latch is put back within one pass.
 *
 * Does what orgasm_control_set_output_mode(OC_MANUAL_CONTROL) does, whatever
 * the mode was: the vibration mode (ramp, pattern, edging) is stopped, the motor written 0, and
 * EVT_SPEED_CHANGE 0 (accessories, Bluetooth driver plugins) and EVT_MODE_SET sent, here on the
 * control task. The recording carries on. If a user action ended the stop before this pass, the
 * effects that would undo it are left out (see the first branch).
 */
static void _apply_stop(void) {
    portENTER_CRITICAL(&stop_lock);
    uint32_t seq = stop_latch.seq;
    bool latched = stop_latch.latched;
    portEXIT_CRITICAL(&stop_lock);

    bool fresh = seq != stop_applied_seq;
    if (fresh && !latched) {
        // A user action cleared the latch before this pass (stop, then a button, the knob,
        // setMotor 100 or setMode automatic at once): what the user did last stands. The stop
        // itself wrote manual mode and motor 0; its other effects are applied here, once, as far
        // as they do not undo that action. The motor is not written: the control step passes the
        // device's speed (0, or what the user set since) to the accessories (speed_report_due).
        stop_applied_seq = seq;
        // The stop ended the session, before whatever the user did next.
        end_offset();
        if (output_state.output_mode == OC_MANUAL_CONTROL) {
            // Still manual (a button, the knob, setMotor). After setMode automatic or plugin
            // control, set_output_mode has started the new mode and sent its own EVT_MODE_SET;
            // stopping the vibration mode now would undo it.
            orgasm_control_getVibrationMode()->stop();
        }
        orgasm_control_refresh_led();
        arousal_state.update_flag = ocTRUE;
        ui_redraw_all();
        ESP_LOGI(TAG, "Stop applied (stop %u), already ended by a user action", (unsigned)seq);
        if (output_state.output_mode == OC_MANUAL_CONTROL) {
            event_manager_dispatch(EVT_MODE_SET, NULL, OC_MANUAL_CONTROL);
        }
        return;
    }
    bool drifted = latched && (output_state.output_mode != OC_MANUAL_CONTROL ||
                               output_state.control_motor != OC_MANUAL_CONTROL ||
                               output_state.motor_speed != 0 || motor_output_speed() != 0);
    if (!fresh && !drifted) return;
    stop_applied_seq = seq;

    if (drifted) ESP_LOGW(TAG, "Stop latched: putting back manual mode and motor 0");

    orgasm_control_getVibrationMode()->stop();
    // A session ends when control returns to manual (as set_output_mode does).
    end_offset();
    // In one step: a client's setMode in between would leave the motor running in manual mode.
    motor_output_lock();
    output_state.control_motor = OC_MANUAL_CONTROL;
    output_state.prev_control_motor = OC_MANUAL_CONTROL;
    output_state.output_mode = OC_MANUAL_CONTROL;
    output_state.motor_speed = 0;
    motor_output_set(0);
    forget_scale();
    forget_pulse();
    motor_output_unlock();

    // Tell the accessories even if the last speed they were sent was already 0.
    speed_report_due = false;
    accessory_driver_release();
    _report_speed(0);

    orgasm_control_refresh_led();
    arousal_state.update_flag = ocTRUE;
    ui_redraw_all();
    if (fresh) {
        ESP_LOGI(TAG, "Stop applied (stop %u)", (unsigned)seq);
        event_manager_dispatch(EVT_MODE_SET, NULL, OC_MANUAL_CONTROL);
    }
}
