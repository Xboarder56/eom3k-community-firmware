#ifndef __calibration_h
#define __calibration_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/calibrate.h"
#include <stdbool.h>

/**
 * Calibration and rig check, device side: feeds the measuring steps (util/calibrate.h) with the
 * pressure readings of the control step, and owns the motor during the optional motor check.
 * The page (src/pages/calibrate.c) shows it and passes on the buttons.
 *
 * Everything here runs on the main task, except calibration_get_summary().
 *
 * Motor rules:
 * - The motor is switched on in one place only: calibration_answer_motor(true), which the page
 *   calls for a press of OK on the motor check screen, and only in manual mode with the motor
 *   at 0.
 * - It is switched off again by calibration_tick(), which the main loop calls on every pass
 *   whatever the screen shows: after CALIBRATE_MOTOR_MS, or at once when the mode is no longer
 *   manual, the speed is no longer the one set here, an update starts, or the controls are
 *   locked (a locked screen would ignore the STOP buttons).
 * - Every function here ends by switching the motor off if the motor check is no longer the
 *   current step, so no way out of that step (button, time, error, the page closing) leaves it
 *   on.
 */

/** The page opened: show the first screen. Nothing is measured yet. */
void calibration_open(void);

/** The page closed, or the user backed out: stop everything. */
void calibration_close(void);

/** Why a calibration cannot run now, or CALIBRATE_FAIL_NONE. */
calibrate_failure_t calibration_blocked(void);

/** Start measuring (the user pressed OK on the first screen). On failure the phase is FAILED. */
void calibration_begin(void);

/** Motor check screen: run it (OK) or skip it. */
void calibration_answer_motor(bool run);

/** Stop the motor check now and go on to the result. */
void calibration_stop_motor(void);

/**
 * @brief Result screen, OK: make the suggested limit the Arousal Limit and save the settings.
 * @return false if there is no result to apply, the screen has only just appeared, or Limit Scaling
 * was turned on since a plain run.
 */
bool calibration_apply(void);

/** Call on every pass of the main loop. Costs one comparison when no calibration is open. */
void calibration_tick(void);

/** The state, for the page. */
const calibrate_t* calibration_state(void);

/** Speed of the motor check (motor_max_speed). */
uint8_t calibration_motor_speed(void);

/**
 * The orgasm detector's state at the end of the rest step (orgasm_detect_state_t), or -1. After
 * eight seconds at rest it should be idle; anything else means its baseline is stuck.
 */
int calibration_detector_at_rest(void);

/** The last completed calibration since power-on, for getState. Safe from any task. */
typedef struct {
    int rest;
    int noise;
    int squeeze;
    int pickup; // noise with the motor running, -1 if the motor check was not run
    int suggested;
    bool applied;
} calibration_summary_t;

bool calibration_get_summary(calibration_summary_t* out);

/*
 * Pressure calibration (Limit Scaling, cal_enabled; doc/Configuration.md, "Pressure calibration").
 *
 * The same page and steps, with params.scale_mode: 20 s at rest, three clenches at least
 * CALIBRATE_SCALE_MIN_GAP_MS apart (one at a time), no motor check.
 * APPLY stores the clench size (cal_clench, and cal_ref_clench if there is none yet) instead of
 * setting the limit, and only for a result calibrate_judge_scale() accepted. While it measures,
 * any button stops it, and so does locking the controls or starting a plugin install.
 *
 * With Limit Scaling off a client can run the plain Calibrate Limit: the same steps and result,
 * without the motor check, and stopped by the same things as a pressure calibration.
 *
 * Clients (WebSocket "calibrate") never touch the state here: they post a request, which
 * calibration_tick() carries out on the main task, and read calibration_get_status().
 */

typedef enum {
    CALIBRATION_REQUEST_NONE = 0,
    // Open the page if it is not open, and start measuring (scale mode).
    CALIBRATION_REQUEST_START,
    // The same, the plain Calibrate Limit without its motor check. Only with Limit Scaling off.
    CALIBRATION_REQUEST_START_LIMIT,
    // Measuring: stop (FAILED, "Stopped by the app"). Otherwise: close the page.
    CALIBRATION_REQUEST_ABORT,
    // Result of a scale run: as APPLY, then back to the main screen.
    CALIBRATION_REQUEST_APPLY,
    // Result of a plain run: as APPLY, then back to the main screen (calibration_request_limit).
    CALIBRATION_REQUEST_APPLY_LIMIT,
} calibration_request_t;

/** The current (or last) run is a pressure calibration. Main task. */
bool calibration_scale_run(void);

/**
 * A button went down: a pressure calibration, or a run a client started, that is measuring stops
 * (FAILED, "Stopped by a button"). True if it did. Main task.
 */
bool calibration_button_abort(void);

/** Any task. False if an earlier request is still waiting to be taken. */
bool calibration_request(calibration_request_t request);

/**
 * Ask for APPLY of a plain run's result. `limit` is the suggestion the client showed: with another
 * one on the page by the time the main task takes this, nothing changes. Any task, as above.
 */
bool calibration_request_limit(int limit);

/**
 * Why a client cannot start a calibration now, or CALIBRATE_FAIL_NONE. `scale`: a pressure
 * calibration, else the plain one, which is also refused during a sensor fault. Any task; the main
 * task checks again when it takes the request.
 */
calibrate_failure_t calibration_client_blocked(bool scale);

typedef struct {
    calibrate_phase_t phase;
    calibrate_failure_t failure;   // in FAILED
    bool scale_run;                // the run (or the last one) is a pressure calibration
    bool request_pending;          // a client's request waits to be taken
    int squeezes;                  // squeezes seen so far
    unsigned long remaining_ms;    // of the timed step
    int rise;                      // in SQUEEZE: the latest reading above rest
    int rise_needed;               // in SQUEEZE: the rise that counts as a squeeze
    int prompt;                    // in SQUEEZE of a scale run: calibrate_prompt_t; else -1
    calibrate_result_t result;     // in RESULT
    bool detector_busy;            // in RESULT: the orgasm detector was not idle after the rest step
    bool applied;                  // the result was applied
} calibration_status_t;

/** The state for clients, as of the main loop's last pass. Any task. */
void calibration_get_status(calibration_status_t* out);

/**
 * Make the last applied clench size the reference (cal_ref_clench = cal_clench), so that the
 * scale is 1 from now on, and save. False if there is none. Any task.
 */
bool calibration_set_reference(void);

/** Name of a phase for clients: "off", "ready", "rest", "squeeze", ... */
const char* calibration_phase_name(calibrate_phase_t phase);
/** Name of a failure for clients ("" for none). */
const char* calibration_failure_name(calibrate_failure_t failure);
/** Name of a rejection for clients ("" for none). */
const char* calibration_reject_name(calibrate_reject_t reject);

#ifdef __cplusplus
}
#endif

#endif
