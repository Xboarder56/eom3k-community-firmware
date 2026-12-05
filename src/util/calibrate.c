#include "util/calibrate.h"
#include <stdlib.h>
#include <string.h>

static int compare_u16(const void* a, const void* b) {
    return (int)*(const uint16_t*)a - (int)*(const uint16_t*)b;
}

static int compare_int(const void* a, const void* b) {
    return *(const int*)a - *(const int*)b;
}

// Sorts the readings of the step. Median, and the spread between the 5th and 95th percentile:
// a spread that a single stray reading does not change.
static void summarise(calibrate_t* c, int* median, int* spread) {
    size_t n = c->sample_count;
    qsort(c->samples, n, sizeof(c->samples[0]), compare_u16);
    *median = ((int)c->samples[(n - 1) / 2] + (int)c->samples[n / 2]) / 2;
    *spread = (int)c->samples[(n - 1) * 95 / 100] - (int)c->samples[(n - 1) * 5 / 100];
}

static void enter(calibrate_t* c, calibrate_phase_t phase, unsigned long now_ms) {
    c->phase = phase;
    c->phase_start_ms = now_ms;
}

unsigned long calibrate_rest_ms(const calibrate_t* c) {
    return c->params.scale_mode ? CALIBRATE_SCALE_REST_MS : CALIBRATE_REST_MS;
}

// The rest step is longer in scale mode; its readings are spread over the same buffer.
static unsigned long sample_spacing_ms(const calibrate_t* c) {
    unsigned long spacing = calibrate_rest_ms(c) / CALIBRATE_SAMPLE_MAX;
    return spacing > CALIBRATE_SAMPLE_SPACING_MS ? spacing : CALIBRATE_SAMPLE_SPACING_MS;
}

static void store_reading(calibrate_t* c, unsigned long now_ms, uint16_t pressure) {
    if (c->sample_count >= c->sample_cap) return;
    if (c->sample_count > 0 && now_ms - c->last_sample_ms < sample_spacing_ms(c)) return;
    c->samples[c->sample_count++] = pressure;
    c->last_sample_ms = now_ms;
}

void calibrate_compute_result(
    calibrate_result_t* out, const calibrate_params_t* params, int rest, int noise_rest,
    int noise_motor, int squeeze
) {
    out->rest = rest;
    out->noise_rest = noise_rest;
    out->noise_motor = noise_motor;
    out->noise = noise_motor > noise_rest ? noise_motor : noise_rest;
    out->squeeze = squeeze;
    out->headroom = params->pressure_max - rest;

    long suggested = (long)squeeze * params->limit_percent / 100;
    if (suggested < CALIBRATE_LIMIT_MIN) suggested = CALIBRATE_LIMIT_MIN;
    if (suggested > CALIBRATE_LIMIT_MAX) suggested = CALIBRATE_LIMIT_MAX;
    out->suggested = (int)suggested;

    out->near_ceiling = (long)rest + 3L * squeeze > params->pressure_max;
    // The smallest rise that adds to arousal, as orgasm_control works it out.
    int gate = params->fixed_gate > 0 ? params->fixed_gate : out->suggested / 10;
    out->noise_high = 2 * out->noise > gate;
}

void calibrate_judge_scale(
    calibrate_result_t* r, const calibrate_params_t* params, int smallest, int largest,
    int max_reading
) {
    r->smallest = smallest;
    r->largest = largest;
    r->max_reading = max_reading;
    r->scale_permille = 1000;
    if (params->ref_clench > 0) {
        // 64-bit and rounded, as arousal_scale_permille() does it, but not held to its range:
        // a result outside it is refused instead.
        int64_t permille =
            ((int64_t)r->squeeze * 1000 + params->ref_clench / 2) / params->ref_clench;
        r->scale_permille = permille > 1000000 ? 1000000 : (int)permille;
    }

    if (max_reading >= params->pressure_max - CALIBRATE_SCALE_CLIP_MARGIN) {
        r->reject = CALIBRATE_REJECT_CLIPPED;
    } else if (r->squeeze < CALIBRATE_SCALE_MIN_SQUEEZE) {
        r->reject = CALIBRATE_REJECT_SMALL;
    } else if ((long)r->noise_rest * CALIBRATE_SCALE_NOISE_RATIO > r->squeeze) {
        r->reject = CALIBRATE_REJECT_NOISY;
    } else if ((long)largest > (long)CALIBRATE_SCALE_UNEVEN_RATIO * smallest) {
        r->reject = CALIBRATE_REJECT_UNEVEN;
    } else if (r->scale_permille < CALIBRATE_SCALE_PERMILLE_MIN ||
               r->scale_permille > CALIBRATE_SCALE_PERMILLE_MAX) {
        r->reject = CALIBRATE_REJECT_OUT_OF_RANGE;
    } else {
        r->reject = CALIBRATE_REJECT_NONE;
    }
}

static void finish(calibrate_t* c, unsigned long now_ms) {
    int heights[CALIBRATE_SQUEEZES];
    memcpy(heights, c->heights, sizeof(heights));
    qsort(heights, CALIBRATE_SQUEEZES, sizeof(heights[0]), compare_int);
    int squeeze = heights[CALIBRATE_SQUEEZES / 2];
    if (CALIBRATE_SQUEEZES % 2 == 0) squeeze = (squeeze + heights[CALIBRATE_SQUEEZES / 2 - 1]) / 2;

    calibrate_compute_result(
        &c->result, &c->params, c->rest, c->noise_rest, c->noise_motor, squeeze
    );
    if (c->params.scale_mode) {
        calibrate_judge_scale(
            &c->result, &c->params, heights[0], heights[CALIBRATE_SQUEEZES - 1], c->max_reading
        );
    }
    enter(c, CALIBRATE_RESULT, now_ms);
}

void calibrate_open(calibrate_t* c) {
    memset(c, 0, sizeof(*c));
    c->phase = CALIBRATE_READY;
    c->noise_motor = -1;
}

void calibrate_close(calibrate_t* c) {
    memset(c, 0, sizeof(*c));
    c->phase = CALIBRATE_OFF;
}

bool calibrate_begin(
    calibrate_t* c, const calibrate_params_t* params, uint16_t* buffer, size_t cap,
    unsigned long now_ms
) {
    if (c->phase != CALIBRATE_READY || buffer == NULL || cap < CALIBRATE_SAMPLE_MIN) return false;
    calibrate_open(c);
    c->params = *params;
    c->samples = buffer;
    c->sample_cap = cap;
    enter(c, CALIBRATE_REST, now_ms);
    return true;
}

static void step_rest(calibrate_t* c, unsigned long now_ms, bool has_reading, uint16_t pressure) {
    if (now_ms - c->phase_start_ms < calibrate_rest_ms(c)) {
        if (has_reading) store_reading(c, now_ms, pressure);
        return;
    }
    if (c->sample_count < CALIBRATE_SAMPLE_MIN) {
        calibrate_fail(c, CALIBRATE_FAIL_NO_READINGS);
        return;
    }
    summarise(c, &c->rest, &c->noise_rest);
    c->squeeze_rise = 4 * c->noise_rest;
    if (c->squeeze_rise < CALIBRATE_SQUEEZE_MIN_RISE) c->squeeze_rise = CALIBRATE_SQUEEZE_MIN_RISE;
    c->squeeze_count = 0;
    c->in_squeeze = false;
    c->rise_now = 0;
    c->max_reading = 0;
    c->wait_start_ms = now_ms;
    enter(c, CALIBRATE_SQUEEZE, now_ms);
}

static void
step_squeeze(calibrate_t* c, unsigned long now_ms, bool has_reading, uint16_t pressure) {
    if (has_reading) {
        int rise = (int)pressure - c->rest;
        c->rise_now = rise;
        if ((int)pressure > c->max_reading) c->max_reading = pressure;

        if (!c->in_squeeze) {
            if (rise >= c->squeeze_rise) {
                c->in_squeeze = true;
                c->peak = rise;
                c->squeeze_start_ms = now_ms;
            }
        } else {
            if (rise > c->peak) c->peak = rise;
            if (rise <= c->squeeze_rise / 2) {
                c->in_squeeze = false;
                if (now_ms - c->squeeze_start_ms >= CALIBRATE_SQUEEZE_MIN_MS) {
                    c->heights[c->squeeze_count++] = c->peak;
                    c->wait_start_ms = now_ms;
                    if (c->squeeze_count == CALIBRATE_SQUEEZES) {
                        // Pressure calibration has no motor check: the motor stays off.
                        if (c->params.scale_mode) {
                            finish(c, now_ms);
                        } else {
                            enter(c, CALIBRATE_MOTOR_ASK, now_ms);
                        }
                        return;
                    }
                }
            }
        }
    }

    if (now_ms - c->wait_start_ms >= CALIBRATE_SQUEEZE_TIMEOUT_MS) {
        calibrate_fail(
            c, c->in_squeeze ? CALIBRATE_FAIL_NOT_RELEASED : CALIBRATE_FAIL_NO_SQUEEZE
        );
    }
}

static void step_motor(calibrate_t* c, unsigned long now_ms, bool has_reading, uint16_t pressure) {
    unsigned long elapsed = now_ms - c->phase_start_ms;
    if (elapsed < CALIBRATE_MOTOR_MS) {
        if (has_reading && elapsed >= CALIBRATE_MOTOR_SETTLE_MS) {
            store_reading(c, now_ms, pressure);
        }
        return;
    }
    if (c->sample_count >= CALIBRATE_SAMPLE_MIN) {
        int median;
        summarise(c, &median, &c->noise_motor);
    }
    finish(c, now_ms);
}

void calibrate_step(calibrate_t* c, unsigned long now_ms, bool has_reading, uint16_t pressure) {
    switch (c->phase) {
    case CALIBRATE_REST: step_rest(c, now_ms, has_reading, pressure); break;
    case CALIBRATE_SQUEEZE: step_squeeze(c, now_ms, has_reading, pressure); break;
    case CALIBRATE_MOTOR_RUN: step_motor(c, now_ms, has_reading, pressure); break;
    default: break;
    }
}

bool calibrate_answer_motor(calibrate_t* c, bool run, unsigned long now_ms) {
    if (c->phase != CALIBRATE_MOTOR_ASK) return false;
    if (!run) {
        finish(c, now_ms);
        return true;
    }
    if (now_ms - c->phase_start_ms < CALIBRATE_INPUT_GUARD_MS) return false;
    // Not reached (scale mode skips MOTOR_ASK); the motor stays off in scale mode whatever calls.
    if (c->params.scale_mode) return false;
    c->sample_count = 0;
    c->noise_motor = -1;
    enter(c, CALIBRATE_MOTOR_RUN, now_ms);
    return true;
}

void calibrate_stop_motor(calibrate_t* c, unsigned long now_ms) {
    if (c->phase != CALIBRATE_MOTOR_RUN) return;
    c->noise_motor = -1;
    finish(c, now_ms);
}

void calibrate_fail(calibrate_t* c, calibrate_failure_t why) {
    switch (c->phase) {
    case CALIBRATE_READY:
    case CALIBRATE_REST:
    case CALIBRATE_SQUEEZE:
    case CALIBRATE_MOTOR_ASK:
    case CALIBRATE_MOTOR_RUN:
        c->phase = CALIBRATE_FAILED;
        c->failure = why;
        break;
    default: break;
    }
}

bool calibrate_measuring(const calibrate_t* c) {
    return c->phase == CALIBRATE_REST || c->phase == CALIBRATE_SQUEEZE ||
           c->phase == CALIBRATE_MOTOR_ASK || c->phase == CALIBRATE_MOTOR_RUN;
}

bool calibrate_wants_motor(const calibrate_t* c) {
    return c->phase == CALIBRATE_MOTOR_RUN;
}

bool calibrate_can_apply(const calibrate_t* c, unsigned long now_ms) {
    return c->phase == CALIBRATE_RESULT &&
           now_ms - c->phase_start_ms >= CALIBRATE_INPUT_GUARD_MS;
}

unsigned long calibrate_remaining_ms(const calibrate_t* c, unsigned long now_ms) {
    unsigned long total, since;
    switch (c->phase) {
    case CALIBRATE_REST:
        total = calibrate_rest_ms(c);
        since = c->phase_start_ms;
        break;
    case CALIBRATE_MOTOR_RUN:
        total = CALIBRATE_MOTOR_MS;
        since = c->phase_start_ms;
        break;
    case CALIBRATE_SQUEEZE:
        total = CALIBRATE_SQUEEZE_TIMEOUT_MS;
        since = c->wait_start_ms;
        break;
    default: return 0;
    }
    unsigned long elapsed = now_ms - since;
    return elapsed >= total ? 0 : total - elapsed;
}
