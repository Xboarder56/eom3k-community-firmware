#include "calibration.h"
#include "api/index.h"
#include "config.h"
#include "data_logger.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "orgasm_control.h"
#include "orgasm_detection.h"
#include "system/motor_output.h"
#include "ui/control_lock.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include "update_mode.h"
#include <stdlib.h>

static const char* TAG = "calibration";

static calibrate_t cal;
static uint16_t* buffer;

// The motor is running because the motor check switched it on, at this speed.
static bool motor_ours;
static uint8_t motor_speed;

static unsigned long last_reading_ms;
static int detector_at_rest = -1;
static bool result_reported;

static portMUX_TYPE summary_lock = portMUX_INITIALIZER_UNLOCKED;
static calibration_summary_t summary;
static bool summary_valid;

// The current (or last) run is a pressure calibration. Main task.
static bool scale_run;
// Under summary_lock: a client's request, and the state for clients.
static volatile calibration_request_t request;
static int request_limit; // of CALIBRATION_REQUEST_APPLY_LIMIT
static calibration_status_t status;

static unsigned long now_ms(void) {
    return (unsigned long)(esp_timer_get_time() / 1000);
}

static bool measuring(calibrate_phase_t phase) {
    return phase == CALIBRATE_REST || phase == CALIBRATE_SQUEEZE ||
           phase == CALIBRATE_MOTOR_ASK || phase == CALIBRATE_MOTOR_RUN;
}

static void publish_status(void) {
    calibration_status_t next = {
        .phase = cal.phase,
        .failure = cal.failure,
        .scale_run = scale_run,
        .squeezes = cal.squeeze_count,
        .remaining_ms = calibrate_remaining_ms(&cal, now_ms()),
        .prompt = -1,
    };
    if (cal.phase == CALIBRATE_SQUEEZE) {
        next.rise = cal.rise_now;
        next.rise_needed = cal.squeeze_rise;
        // The device's own prompt, so that a client shows the same ("Clench now", "Relax").
        if (scale_run) next.prompt = (int)calibrate_scale_prompt(&cal, now_ms());
    }
    if (cal.phase == CALIBRATE_RESULT) {
        next.result = cal.result;
        next.detector_busy = detector_at_rest > (int)OD_STATE_IDLE;
    }
    portENTER_CRITICAL(&summary_lock);
    next.applied = cal.phase == CALIBRATE_RESULT && status.applied;
    next.request_pending = request != CALIBRATION_REQUEST_NONE;
    status = next;
    portEXIT_CRITICAL(&summary_lock);
}

static void report_result(void) {
    const calibrate_result_t* r = &cal.result;
    ESP_LOGI(
        TAG,
        "Calibration: rest %d, noise %d (rest %d, motor %d), squeeze %d, headroom %d, "
        "suggested limit %d (current %d)%s%s%s",
        r->rest, r->noise, r->noise_rest, r->noise_motor, r->squeeze, r->headroom, r->suggested,
        Config.sensitivity_threshold, r->near_ceiling ? ", sensor near its ceiling" : "",
        r->noise_high ? ", noise high for this limit" : "",
        r->not_counted ? ", squeeze under arousal_peak_min_amplitude: not counted" : ""
    );

    portENTER_CRITICAL(&summary_lock);
    summary.rest = r->rest;
    summary.noise = r->noise;
    summary.squeeze = r->squeeze;
    summary.pickup = r->noise_motor;
    summary.suggested = r->suggested;
    summary.applied = false;
    summary_valid = true;
    portEXIT_CRITICAL(&summary_lock);
}

/**
 * Runs at the end of every function that can change the phase. The motor rule lives here: if the
 * motor check switched the motor on and the motor check is no longer the current step, the motor
 * goes off, whatever ended the step.
 */
static void settle(void) {
    if (motor_ours && !calibrate_wants_motor(&cal)) {
        motor_ours = false;
        // Also clears the speed that plugin control would otherwise take over and keep.
        orgasm_control_set_motor_speed(0);
    }

    if (buffer != NULL && !measuring(cal.phase)) {
        cal.samples = NULL;
        cal.sample_cap = 0;
        cal.sample_count = 0;
        free(buffer);
        buffer = NULL;
    }

    if (cal.phase == CALIBRATE_RESULT && !result_reported) {
        result_reported = true;
        report_result();
    }
    publish_status();
}

// What must hold for a run, besides a motor at `expected`. `strict`: a pressure calibration, or a
// run a client started: any button must be able to stop it, and nothing else may be written to the
// card meanwhile.
static calibrate_failure_t blocked(uint8_t expected, bool strict) {
    if (update_mode_active()) return CALIBRATE_FAIL_UPDATING;
    if (orgasm_control_get_output_mode() != OC_MANUAL_CONTROL) return CALIBRATE_FAIL_NOT_MANUAL;
    if (motor_output_speed() != expected) return CALIBRATE_FAIL_MOTOR_ON;
    if (strict && control_lock_is_locked()) return CALIBRATE_FAIL_LOCKED;
    if (strict && api_plugin_install_active()) return CALIBRATE_FAIL_INSTALLING;
    return CALIBRATE_FAIL_NONE;
}

calibrate_failure_t calibration_client_blocked(bool scale) {
    calibrate_failure_t why = blocked(0, true);
    if (why == CALIBRATE_FAIL_NONE && !scale && orgasm_control_sensor_fault()) {
        why = CALIBRATE_FAIL_NO_READINGS;
    }
    return why;
}

calibrate_failure_t calibration_blocked(void) {
    if (measuring(cal.phase)) {
        if (cal.params.client_run) return calibration_client_blocked(false);
        // During the motor check the motor must be at the speed set here; a different speed means
        // something else has taken it. At every other time it must be off.
        return blocked(motor_ours ? motor_speed : 0, scale_run);
    }
    // No run: what the setting makes of the next one.
    return blocked(0, Config.cal_enabled);
}

void calibration_open(void) {
    calibrate_open(&cal);
    detector_at_rest = -1;
    result_reported = false;
    scale_run = false;
    portENTER_CRITICAL(&summary_lock);
    status.applied = false;
    portEXIT_CRITICAL(&summary_lock);
    settle();
}

void calibration_close(void) {
    calibrate_close(&cal);
    settle();
}

// `client`: a client started it.
static void begin(bool scale, bool client) {
    if (cal.phase != CALIBRATE_READY) return;

    calibrate_failure_t why = client ? calibration_client_blocked(scale) : blocked(0, scale);
    if (why == CALIBRATE_FAIL_NONE && buffer == NULL) {
        buffer = malloc(CALIBRATE_SAMPLE_MAX * sizeof(buffer[0]));
        if (buffer == NULL) why = CALIBRATE_FAIL_NO_MEMORY;
    }

    if (why != CALIBRATE_FAIL_NONE) {
        calibrate_fail(&cal, why);
    } else {
        // Read once and bounded here: another task can store a setting before it is checked.
        int percent = Config.calibrate_limit_percent;
        if (percent < CALIBRATE_PERCENT_MIN) percent = CALIBRATE_PERCENT_MIN;
        if (percent > CALIBRATE_PERCENT_MAX) percent = CALIBRATE_PERCENT_MAX;
        // The mode is fixed for the run: a setting changed meanwhile does not change it.
        scale_run = scale;
        int ref = Config.cal_ref_clench;
        calibrate_params_t params = {
            .limit_percent = percent,
            .fixed_gate = Config.arousal_peak_min_amplitude,
            .pressure_max = EOM_HAL_PRESSURE_MAX,
            .scale_mode = scale_run,
            .ref_clench = ref > 0 ? ref : 0,
            .client_run = client && !scale,
        };
        last_reading_ms = orgasm_control_get_last_update_ms();
        calibrate_begin(&cal, &params, buffer, CALIBRATE_SAMPLE_MAX, now_ms());
    }
    settle();
}

void calibration_begin(void) {
    begin(Config.cal_enabled, false);
}

void calibration_answer_motor(bool run) {
    if (cal.phase != CALIBRATE_MOTOR_ASK) return;

    if (!run) {
        calibrate_answer_motor(&cal, false, now_ms());
    } else {
        uint8_t speed = Config.motor_max_speed;
        calibrate_failure_t why = calibration_blocked();
        if (why != CALIBRATE_FAIL_NONE) {
            calibrate_fail(&cal, why);
        } else if (speed == 0) {
            // Nothing to run: go on as if skipped.
            calibrate_answer_motor(&cal, false, now_ms());
        } else if (calibrate_answer_motor(&cal, true, now_ms())) {
            motor_ours = true;
            motor_speed = speed;
            orgasm_control_set_motor_speed(speed);
            ESP_LOGI(TAG, "Motor check: speed %d for %lu ms", speed, CALIBRATE_MOTOR_MS);
        }
    }
    settle();
}

void calibration_stop_motor(void) {
    calibrate_stop_motor(&cal, now_ms());
    settle();
}

static bool apply_scale(void) {
    const calibrate_result_t* r = &cal.result;
    if (r->reject != CALIBRATE_REJECT_NONE) return false;

    // Plain stores of whole ints on this task, as a menu's; config_enqueue_save never waits.
    bool first = Config.cal_ref_clench <= 0;
    Config.cal_clench = r->squeeze;
    Config.cal_rest = r->rest;
    Config.cal_noise = r->noise_rest;
    if (first) Config.cal_ref_clench = r->squeeze;
    config_enqueue_save(300);
    data_logger_note_calibration();
    ESP_LOGI(
        TAG, "Pressure calibration applied: clench %d, reference %d, scale %d/1000%s", r->squeeze,
        Config.cal_ref_clench, orgasm_control_get_cal_scale_permille(),
        first ? " (first: made the reference)" : ""
    );
    return true;
}

// A pressure calibration's result, from the page or a client: once, and only a usable one.
static bool apply_scale_run(void) {
    if (!scale_run || cal.phase != CALIBRATE_RESULT) return false;
    portENTER_CRITICAL(&summary_lock);
    bool done = status.applied;
    portEXIT_CRITICAL(&summary_lock);
    if (done || !apply_scale()) return false;
    // Not summary.applied (getState "calibration"): that says the suggested limit was made the
    // Arousal Limit, which a pressure calibration never does. Clients read calScale for this.
    portENTER_CRITICAL(&summary_lock);
    status.applied = true;
    portEXIT_CRITICAL(&summary_lock);
    publish_status();
    return true;
}

// A plain run's result, from the page or a client: the suggested limit becomes the Arousal Limit.
static bool apply_limit(void) {
    if (scale_run || cal.phase != CALIBRATE_RESULT) return false;
    // With Limit Scaling on since the run, the saved limit no longer is in today's counts.
    if (Config.cal_enabled) return false;
    int limit = cal.result.suggested;
    ESP_LOGI(
        TAG, "Calibration applied: Arousal Limit %d -> %d", Config.sensitivity_threshold, limit
    );
    // Stores the value and saves the settings, as turning the knob on the main screen does.
    orgasm_control_set_arousal_threshold(limit);

    portENTER_CRITICAL(&summary_lock);
    summary.applied = true;
    status.applied = true;
    portEXIT_CRITICAL(&summary_lock);
    return true;
}

bool calibration_apply(void) {
    // The guard time is for a button press carried over onto the result screen.
    if (!calibrate_can_apply(&cal, now_ms())) return false;

    return scale_run ? apply_scale_run() : apply_limit();
}

// A client's request, on the main task (calibration.h).
static void take_request(void) {
    portENTER_CRITICAL(&summary_lock);
    calibration_request_t r = request;
    int limit = request_limit;
    request = CALIBRATION_REQUEST_NONE;
    portEXIT_CRITICAL(&summary_lock);

    switch (r) {
    case CALIBRATION_REQUEST_START:
    case CALIBRATION_REQUEST_START_LIMIT: {
        // Accepted before update mode came on (toys were being disconnected): its page would cover that of
        // the update or of Format SD Card.
        if (update_mode_active()) break;
        // The client checked calibration_client_blocked(); a change since then shows as FAILED on
        // the page, with the reason.
        bool scale = r == CALIBRATION_REQUEST_START;
        if (Config.cal_enabled != scale || measuring(cal.phase)) break;
        if (cal.phase == CALIBRATE_OFF) {
            ui_open_page(&PAGE_CALIBRATE, NULL); // on_open: calibration_open()
            ui_close_all(); // menus and an open input, which would hide the page
        } else {
            calibration_open();
        }
        ESP_LOGI(TAG, "%s started by a client", scale ? "Pressure calibration" : "Calibration");
        begin(scale, true);
        break;
    }
    case CALIBRATION_REQUEST_ABORT:
        if (measuring(cal.phase)) {
            ESP_LOGI(TAG, "Calibration stopped by a client");
            calibrate_fail(&cal, CALIBRATE_FAIL_REMOTE_ABORT);
        } else if (cal.phase != CALIBRATE_OFF) {
            ui_open_page(&PAGE_EDGING_STATS, NULL); // on_close: calibration_close()
        }
        break;
    case CALIBRATION_REQUEST_APPLY:
        // A client asks for this result itself: no guard time.
        if (apply_scale_run()) {
            int permille = orgasm_control_get_cal_scale_permille();
            ui_open_page(&PAGE_EDGING_STATS, NULL);
            ui_toast(_("Limit scale set to x%d.%02d."), permille / 1000, permille % 1000 / 10);
        }
        break;
    case CALIBRATION_REQUEST_APPLY_LIMIT:
        if (control_lock_is_locked() || update_mode_active()) break;
        if (calibrate_suggests(&cal, limit) && apply_limit()) {
            ui_open_page(&PAGE_EDGING_STATS, NULL);
            ui_toast(_("Arousal Limit set to %d."), limit);
        }
        break;
    default: break;
    }
}

void calibration_tick(void) {
    if (request != CALIBRATION_REQUEST_NONE) {
        take_request();
        publish_status();
    }

    calibrate_phase_t phase = cal.phase;
    if (phase == CALIBRATE_OFF) return;

    if (phase == CALIBRATE_MOTOR_RUN && control_lock_is_locked()) {
        // A locked screen ignores the buttons, STOP included, so the motor check cannot be left
        // running under a lock (from a plugin or the API). End it as a button stop does.
        ESP_LOGW(TAG, "Controls locked: motor check stopped");
        calibrate_stop_motor(&cal, now_ms());
    } else if (measuring(phase)) {
        calibrate_failure_t why = calibration_blocked();
        if (why != CALIBRATE_FAIL_NONE) {
            ESP_LOGW(TAG, "Calibration stopped in phase %d: reason %d", phase, why);
            calibrate_fail(&cal, why);
        } else {
            // One reading per control step, and the same one that arousal is worked out from. A
            // step whose reading was a sensor fault brings none (the pressure is the last good
            // one, held).
            unsigned long reading_ms = orgasm_control_get_last_update_ms();
            bool fresh = reading_ms != last_reading_ms && !orgasm_control_sample_faulted();
            last_reading_ms = reading_ms;
            uint16_t pressure = Config.use_average_values ? orgasm_control_get_average_pressure()
                                                          : orgasm_control_get_last_pressure();
            calibrate_step(&cal, now_ms(), fresh, pressure);

            if (phase == CALIBRATE_REST && cal.phase != CALIBRATE_REST) {
                detector_at_rest = (int)orgasm_detection_get_state();
            }
            // The steps that run by themselves keep the screen on: the user is reading it and
            // not pressing anything.
            if (phase != CALIBRATE_MOTOR_ASK) ui_reset_idle_timer();
        }
    }
    settle();
}

const calibrate_t* calibration_state(void) {
    return &cal;
}

uint8_t calibration_motor_speed(void) {
    return motor_ours ? motor_speed : Config.motor_max_speed;
}

int calibration_detector_at_rest(void) {
    return detector_at_rest;
}

bool calibration_get_summary(calibration_summary_t* out) {
    portENTER_CRITICAL(&summary_lock);
    bool valid = summary_valid;
    if (valid) *out = summary;
    portEXIT_CRITICAL(&summary_lock);
    return valid;
}

static bool post_request(calibration_request_t r, int limit) {
    portENTER_CRITICAL(&summary_lock);
    bool taken = request == CALIBRATION_REQUEST_NONE;
    if (taken) {
        request = r;
        request_limit = limit;
        status.request_pending = true;
    }
    portEXIT_CRITICAL(&summary_lock);
    return taken;
}

bool calibration_request(calibration_request_t r) {
    return post_request(r, 0);
}

bool calibration_request_limit(int limit) {
    return post_request(CALIBRATION_REQUEST_APPLY_LIMIT, limit);
}

void calibration_get_status(calibration_status_t* out) {
    portENTER_CRITICAL(&summary_lock);
    *out = status;
    portEXIT_CRITICAL(&summary_lock);
}

bool calibration_set_reference(void) {
    int clench = Config.cal_clench;
    if (clench <= 0) return false;
    Config.cal_ref_clench = clench;
    config_enqueue_save(300);
    ESP_LOGI(TAG, "Pressure calibration: clench %d is the reference now", clench);
    return true;
}

const char* calibration_phase_name(calibrate_phase_t phase) {
    switch (phase) {
    case CALIBRATE_OFF: return "off";
    case CALIBRATE_READY: return "ready";
    case CALIBRATE_REST: return "rest";
    case CALIBRATE_SQUEEZE: return "squeeze";
    case CALIBRATE_MOTOR_ASK: return "motorAsk";
    case CALIBRATE_MOTOR_RUN: return "motorRun";
    case CALIBRATE_RESULT: return "result";
    case CALIBRATE_FAILED: return "failed";
    default: return "?";
    }
}

const char* calibration_failure_name(calibrate_failure_t failure) {
    switch (failure) {
    case CALIBRATE_FAIL_NONE: return "";
    case CALIBRATE_FAIL_NO_READINGS: return "no_readings";
    case CALIBRATE_FAIL_NO_SQUEEZE: return "no_squeeze";
    case CALIBRATE_FAIL_NOT_RELEASED: return "not_released";
    case CALIBRATE_FAIL_NOT_MANUAL: return "not_manual";
    case CALIBRATE_FAIL_MOTOR_ON: return "motor_on";
    case CALIBRATE_FAIL_UPDATING: return "updating";
    case CALIBRATE_FAIL_NO_MEMORY: return "no_memory";
    case CALIBRATE_FAIL_LOCKED: return "locked";
    case CALIBRATE_FAIL_INSTALLING: return "installing";
    case CALIBRATE_FAIL_BUTTON: return "button";
    case CALIBRATE_FAIL_REMOTE_ABORT: return "aborted";
    case CALIBRATE_FAIL_TOO_FAST: return "too_fast";
    default: return "?";
    }
}

const char* calibration_reject_name(calibrate_reject_t reject) {
    switch (reject) {
    case CALIBRATE_REJECT_NONE: return "";
    case CALIBRATE_REJECT_CLIPPED: return "clipped";
    case CALIBRATE_REJECT_SMALL: return "small";
    case CALIBRATE_REJECT_NOISY: return "noisy";
    case CALIBRATE_REJECT_UNEVEN: return "uneven";
    case CALIBRATE_REJECT_OUT_OF_RANGE: return "out_of_range";
    default: return "?";
    }
}

bool calibration_scale_run(void) {
    return scale_run;
}

bool calibration_button_abort(void) {
    if (!calibrate_any_button_stops(&cal) || !measuring(cal.phase)) return false;
    ESP_LOGI(TAG, "Calibration stopped by a button");
    calibrate_fail(&cal, CALIBRATE_FAIL_BUTTON);
    settle();
    return true;
}
