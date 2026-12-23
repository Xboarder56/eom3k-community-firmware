#ifndef __util__calibrate_h
#define __util__calibrate_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Calibration and rig check: the measuring steps and the arithmetic, with no device
 * dependencies (native tests: test/test_native/test_calibrate.c). src/calibration.c feeds it the
 * pressure readings and owns the motor; src/pages/calibrate.c shows it.
 *
 *   READY      waiting for the user to start
 *   REST       CALIBRATE_REST_MS at rest: resting pressure (median) and noise (spread between
 *              the 5th and 95th percentile)
 *   SQUEEZE    CALIBRATE_SQUEEZES squeezes; each must come within
 *              CALIBRATE_SQUEEZE_TIMEOUT_MS. Squeeze size = median height above rest.
 *   MOTOR_ASK  waiting for the user: run the motor check, or skip it
 *   MOTOR_RUN  motor on for CALIBRATE_MOTOR_MS: noise with the motor running
 *   RESULT     the numbers and a suggested Arousal Limit
 *   FAILED     stopped, with the reason
 *
 * Pressure calibration (Limit Scaling, cal_enabled) runs the same steps with params.scale_mode:
 * the rest step lasts CALIBRATE_SCALE_REST_MS, there is no motor check (SQUEEZE goes straight to
 * RESULT), and the result is checked for use as a scale (calibrate_judge_scale).
 *
 * A plain run that a client started (params.client_run) has no motor check either: SQUEEZE goes
 * straight to RESULT, and the motor stays off whatever is called.
 *
 * This code never touches the motor. calibrate_wants_motor() is true in MOTOR_RUN and in no
 * other phase; MOTOR_RUN is entered only by calibrate_answer_motor(run = true), and left after
 * CALIBRATE_MOTOR_MS at the latest, by time alone.
 */

#define CALIBRATE_REST_MS 8000UL
#define CALIBRATE_SQUEEZES 3
#define CALIBRATE_SQUEEZE_TIMEOUT_MS 15000UL
#define CALIBRATE_MOTOR_MS 3000UL
// The motor's run-up is left out of the noise measurement.
#define CALIBRATE_MOTOR_SETTLE_MS 500UL
// A rise shorter than this is a glitch, not a squeeze.
#define CALIBRATE_SQUEEZE_MIN_MS 100UL
// Smallest rise above rest that starts a squeeze (ADC counts); otherwise four times the noise.
#define CALIBRATE_SQUEEZE_MIN_RISE 15
// "Run the motor" and "apply" are refused for this long after their screen appears, so that a
// press meant for the screen before cannot start the motor or change the limit.
#define CALIBRATE_INPUT_GUARD_MS 700UL
// One stored reading per this many milliseconds at most; the buffer then covers the rest step.
#define CALIBRATE_SAMPLE_SPACING_MS 20UL
#define CALIBRATE_SAMPLE_MAX (CALIBRATE_REST_MS / CALIBRATE_SAMPLE_SPACING_MS)
// Fewer readings than this in a step is no measurement.
#define CALIBRATE_SAMPLE_MIN 20
// The suggested limit stays within what the menu and the knob allow.
#define CALIBRATE_LIMIT_MIN 10
#define CALIBRATE_LIMIT_MAX 2048
// Pressure calibration: rest step length. The readings are spaced further apart so that the
// same buffer (CALIBRATE_SAMPLE_MAX) covers it.
#define CALIBRATE_SCALE_REST_MS 20000UL
// Pressure calibration, reasons not to use a result (calibrate_judge_scale):
// - a reading this close to the top of the sensor range: the squeezes may have been cut off;
#define CALIBRATE_SCALE_CLIP_MARGIN 32
// - a squeeze size under this (sensor counts) is no clear squeeze;
#define CALIBRATE_SCALE_MIN_SQUEEZE 50
// - the noise at rest is more than 1/this of the squeeze size;
#define CALIBRATE_SCALE_NOISE_RATIO 5
// - the largest squeeze is more than this many times the smallest: not three alike squeezes;
#define CALIBRATE_SCALE_UNEVEN_RATIO 2
// - against the reference, the scale would be outside 500-2000 thousandths (AROUSAL_SCALE_MIN,
//   AROUSAL_SCALE_MAX in util/arousal_limit.h).
#define CALIBRATE_SCALE_PERMILLE_MIN 500
#define CALIBRATE_SCALE_PERMILLE_MAX 2000
// Pressure calibration, one clench at a time: a squeeze counts only if it starts at least this
// long after the start of the one before (counted or not) and no other starts within this long
// after it. Closer squeezes are a train of quick squeezes, which adds up to a higher peak than
// one clench: they are not counted and the person is asked again ("Too fast").
#define CALIBRATE_SCALE_MIN_GAP_MS 2000UL
// After this many trains the calibration fails (CALIBRATE_FAIL_TOO_FAST); the old one stays.
#define CALIBRATE_SCALE_MAX_TRAINS 3
// Range of calibrate_limit_percent.
#define CALIBRATE_PERCENT_MIN 25
#define CALIBRATE_PERCENT_MAX 300

typedef enum {
    CALIBRATE_OFF = 0,
    CALIBRATE_READY,
    CALIBRATE_REST,
    CALIBRATE_SQUEEZE,
    CALIBRATE_MOTOR_ASK,
    CALIBRATE_MOTOR_RUN,
    CALIBRATE_RESULT,
    CALIBRATE_FAILED,
} calibrate_phase_t;

typedef enum {
    CALIBRATE_FAIL_NONE = 0,
    CALIBRATE_FAIL_NO_READINGS,
    CALIBRATE_FAIL_NO_SQUEEZE,
    CALIBRATE_FAIL_NOT_RELEASED,
    // Reported by the device side (src/calibration.c):
    CALIBRATE_FAIL_NOT_MANUAL,
    CALIBRATE_FAIL_MOTOR_ON,
    CALIBRATE_FAIL_UPDATING,
    CALIBRATE_FAIL_NO_MEMORY,
    // Pressure calibration only (src/calibration.c):
    CALIBRATE_FAIL_LOCKED,       // the controls are locked: a button could not stop it
    CALIBRATE_FAIL_INSTALLING,   // a plugin is being installed
    CALIBRATE_FAIL_BUTTON,       // a button was pressed while measuring
    CALIBRATE_FAIL_REMOTE_ABORT, // stopped by a client (WebSocket "calibrate")
    CALIBRATE_FAIL_TOO_FAST,     // squeezes kept coming closer than CALIBRATE_SCALE_MIN_GAP_MS
} calibrate_failure_t;

// Why a pressure calibration result is not used as a scale.
typedef enum {
    CALIBRATE_REJECT_NONE = 0,
    CALIBRATE_REJECT_CLIPPED,    // a reading reached the top of the sensor range
    CALIBRATE_REJECT_SMALL,      // squeeze size under CALIBRATE_SCALE_MIN_SQUEEZE
    CALIBRATE_REJECT_NOISY,      // noise more than a fifth of the squeeze size
    CALIBRATE_REJECT_UNEVEN,     // the three squeezes differ too much
    CALIBRATE_REJECT_OUT_OF_RANGE, // scale against the reference outside 0.5-2
} calibrate_reject_t;

typedef struct {
    // Suggested limit as a percentage of the squeeze size (calibrate_limit_percent).
    int limit_percent;
    // arousal_peak_min_amplitude: smallest rise that counts, or 0 for a tenth of the limit.
    int fixed_gate;
    // Top of the sensor range (EOM_HAL_PRESSURE_MAX).
    int pressure_max;
    // Pressure calibration (see above). Off (false, 0) is the plain Calibrate Limit.
    bool scale_mode;
    // Pressure calibration: the reference squeeze size (cal_ref_clench), 0 for none.
    int ref_clench;
    // A plain Calibrate Limit started by a client (WebSocket "calibrate"): no motor check, and any
    // button on the device stops it (calibrate_any_button_stops).
    bool client_run;
} calibrate_params_t;

typedef struct {
    int rest;        // resting pressure
    int noise_rest;  // noise at rest
    int noise_motor; // noise with the motor running, or -1: not measured
    int noise;       // the larger of the two
    int squeeze;     // squeeze size: median height of the squeezes above rest
    int headroom;    // from rest to the top of the sensor range
    int suggested;   // suggested Arousal Limit
    // Three squeezes on top of the resting pressure do not fit in the sensor range.
    bool near_ceiling;
    // The noise is more than half of the smallest rise that would count at the suggested limit.
    bool noise_high;
    // The squeeze is under arousal_peak_min_amplitude: such squeezes add nothing to arousal, so no
    // limit is ever reached.
    bool not_counted;
    // Pressure calibration only (calibrate_judge_scale), else 0:
    int smallest;              // smallest and largest of the three squeezes
    int largest;
    int max_reading;           // highest reading during the squeezes
    int scale_permille;        // squeeze / reference squeeze in thousandths (1000 with none)
    calibrate_reject_t reject; // why it is not used, or CALIBRATE_REJECT_NONE
} calibrate_result_t;

typedef struct {
    calibrate_phase_t phase;
    calibrate_failure_t failure;
    calibrate_params_t params;
    unsigned long phase_start_ms;

    // Readings of the current step (REST, MOTOR_RUN). The buffer belongs to the caller.
    uint16_t* samples;
    size_t sample_cap;
    size_t sample_count;
    unsigned long last_sample_ms;

    int rest;
    int noise_rest;
    int noise_motor;

    // Rise above rest that starts a squeeze; a squeeze ends at half of it.
    int squeeze_rise;
    int heights[CALIBRATE_SQUEEZES];
    int squeeze_count;
    bool in_squeeze;
    int peak;
    unsigned long squeeze_start_ms;
    // Start of the wait for the current squeeze.
    unsigned long wait_start_ms;
    // Latest reading above rest, for the display.
    int rise_now;
    // Highest reading during the squeeze step.
    int max_reading;

    // Pressure calibration only (one clench at a time, CALIBRATE_SCALE_MIN_GAP_MS):
    // start of the latest squeeze that lasted CALIBRATE_SQUEEZE_MIN_MS, counted or not;
    bool have_onset;
    unsigned long last_onset_ms;
    // a squeeze let go but not yet counted: it counts once no other starts too soon after it;
    bool pending;
    int pending_height;
    unsigned long pending_onset_ms;
    // the latest squeeze was part of a train; trains seen in this run.
    bool in_train;
    int trains;

    calibrate_result_t result;
} calibrate_t;

/** Any phase -> READY. Forgets everything. */
void calibrate_open(calibrate_t* c);

/** Any phase -> OFF. */
void calibrate_close(calibrate_t* c);

/**
 * @brief READY -> REST.
 * @param buffer Room for `cap` readings (CALIBRATE_SAMPLE_MAX is enough), kept by the caller
 *               until the phase is RESULT, FAILED or OFF.
 * @return false if the phase is not READY or there is no buffer; nothing changes then.
 */
bool calibrate_begin(
    calibrate_t* c, const calibrate_params_t* params, uint16_t* buffer, size_t cap,
    unsigned long now_ms
);

/**
 * @brief Call often (every pass of the main loop). Steps that end by time end here, whether or
 *        not readings arrive.
 * @param has_reading `pressure` is a new reading (one per control step).
 */
void calibrate_step(calibrate_t* c, unsigned long now_ms, bool has_reading, uint16_t pressure);

/**
 * @brief The user's answer on the motor check screen. run = true is the only way into
 *        MOTOR_RUN.
 * @return false if it was not accepted: not in MOTOR_ASK, or run = true within
 *         CALIBRATE_INPUT_GUARD_MS of the screen appearing.
 */
bool calibrate_answer_motor(calibrate_t* c, bool run, unsigned long now_ms);

/** MOTOR_RUN -> RESULT now, without a motor noise figure. */
void calibrate_stop_motor(calibrate_t* c, unsigned long now_ms);

/** A measuring phase -> FAILED with this reason. No effect in OFF, RESULT or FAILED. */
void calibrate_fail(calibrate_t* c, calibrate_failure_t why);

/** True in MOTOR_RUN only. */
bool calibrate_wants_motor(const calibrate_t* c);

/** True in RESULT once CALIBRATE_INPUT_GUARD_MS have passed. */
bool calibrate_can_apply(const calibrate_t* c, unsigned long now_ms);

/** Length of the rest step of this run (CALIBRATE_REST_MS or CALIBRATE_SCALE_REST_MS). */
unsigned long calibrate_rest_ms(const calibrate_t* c);

/** True from begin to the end of the measuring steps: REST, SQUEEZE, MOTOR_ASK, MOTOR_RUN. */
bool calibrate_measuring(const calibrate_t* c);

/**
 * True for a run that any button on the device stops while it measures: a pressure calibration, and
 * a run a client started. In the others only BACK leaves.
 */
bool calibrate_any_button_stops(const calibrate_t* c);

/**
 * True if a client that asks for `limit` may have it: the result of a plain run is there, and it
 * suggests just that. Another run may have ended since the client showed its suggestion.
 */
bool calibrate_suggests(const calibrate_t* c, int limit);

/** Milliseconds left of a timed step (REST, MOTOR_RUN, the wait for a squeeze), else 0. */
unsigned long calibrate_remaining_ms(const calibrate_t* c, unsigned long now_ms);

// What the squeeze step of a pressure calibration asks for now.
typedef enum {
    CALIBRATE_PROMPT_CLENCH = 0, // "Clench now"
    CALIBRATE_PROMPT_HOLD,       // a squeeze is going on: let go when it is firm
    CALIBRATE_PROMPT_RELAX,      // wait: too soon after the last squeeze for the next
    CALIBRATE_PROMPT_TOO_FAST,   // the last squeezes were a train: relax, then one at a time
} calibrate_prompt_t;
calibrate_prompt_t calibrate_scale_prompt(const calibrate_t* c, unsigned long now_ms);

/** The result arithmetic by itself (also used by the tests). */
void calibrate_compute_result(
    calibrate_result_t* out, const calibrate_params_t* params, int rest, int noise_rest,
    int noise_motor, int squeeze
);

/**
 * Pressure calibration: fill in the scale fields of a result that calibrate_compute_result()
 * made, and say whether it can be used. The first reason that applies, in the order of
 * calibrate_reject_t, is the one given.
 */
void calibrate_judge_scale(
    calibrate_result_t* r, const calibrate_params_t* params, int smallest, int largest,
    int max_reading
);

#ifdef __cplusplus
}
#endif

#endif
