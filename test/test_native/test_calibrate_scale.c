/**
 * Pressure calibration (Limit Scaling, cal_enabled): the scale arithmetic
 * (src/util/arousal_limit.c), the rules for not using a result and the scale-mode steps
 * (src/util/calibrate.c). Both sources are compiled in by test_arousal_limit.c and
 * test_calibrate.c; this file uses their headers only.
 */
#include "util/arousal_limit.h"
#include "util/calibrate.h"

#include <limits.h>
#include <string.h>
#include <unity.h>

// ---------------------------------------------------------------------------------------------
// The scale

void test_scale_is_one_without_a_calibration(void) {
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(0, 0));
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(800, 0));
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(0, 800));
    // Values a hand-edited config.json could hold.
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(-5, 800));
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(800, -5));
}

void test_scale_is_clench_over_reference_rounded(void) {
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(800, 800));
    TEST_ASSERT_EQUAL_INT(1120, arousal_scale_permille(1120, 1000));
    TEST_ASSERT_EQUAL_INT(667, arousal_scale_permille(2, 3));
    TEST_ASSERT_EQUAL_INT(1500, arousal_scale_permille(3, 2));
}

void test_scale_is_held_to_half_and_double(void) {
    TEST_ASSERT_EQUAL_INT(500, arousal_scale_permille(100, 1000));
    TEST_ASSERT_EQUAL_INT(500, arousal_scale_permille(1, 4095));
    TEST_ASSERT_EQUAL_INT(2000, arousal_scale_permille(5000, 1000));
    TEST_ASSERT_EQUAL_INT(2000, arousal_scale_permille(4095, 1));
    // No overflow on the largest ints.
    TEST_ASSERT_EQUAL_INT(2000, arousal_scale_permille(INT_MAX, 1));
    TEST_ASSERT_EQUAL_INT(500, arousal_scale_permille(1, INT_MAX));
    TEST_ASSERT_EQUAL_INT(1000, arousal_scale_permille(INT_MAX, INT_MAX));
}

void test_scale_one_leaves_every_value_exactly_as_it_was(void) {
    // A scale of x1 returns the value itself, whatever it is: cal_enabled with no calibration
    // (or the reference just set) gives exactly the old limit.
    for (int v = -10; v <= 70000; v += 7) TEST_ASSERT_EQUAL_INT(v, arousal_scale_apply(v, 1000));
}

void test_scale_applies_rounded(void) {
    TEST_ASSERT_EQUAL_INT(450, arousal_scale_apply(300, 1500));
    TEST_ASSERT_EQUAL_INT(150, arousal_scale_apply(300, 500));
    TEST_ASSERT_EQUAL_INT(336, arousal_scale_apply(300, 1120));
    TEST_ASSERT_EQUAL_INT(2, arousal_scale_apply(3, 667)); // 2.001
    TEST_ASSERT_EQUAL_INT(2, arousal_scale_apply(3, 500)); // 1.5 rounds up
}

void test_scale_apply_bounds(void) {
    TEST_ASSERT_EQUAL_INT(0, arousal_scale_apply(0, 1500));
    TEST_ASSERT_EQUAL_INT(0, arousal_scale_apply(-20, 1500));
    TEST_ASSERT_EQUAL_INT(1, arousal_scale_apply(1, 500)); // never scaled down to 0
    TEST_ASSERT_EQUAL_INT(AROUSAL_SCALED_MAX, arousal_scale_apply(65535, 2000));
    TEST_ASSERT_EQUAL_INT(AROUSAL_SCALED_MAX, arousal_scale_apply(INT_MAX, 2000));
    TEST_ASSERT_EQUAL_INT(AROUSAL_SCALED_MAX, arousal_scale_apply(40000, 2000));
}

void test_scale_apply_holds_a_bad_permille_to_the_range(void) {
    TEST_ASSERT_EQUAL_INT(150, arousal_scale_apply(300, 100));
    TEST_ASSERT_EQUAL_INT(150, arousal_scale_apply(300, -7));
    TEST_ASSERT_EQUAL_INT(600, arousal_scale_apply(300, 9999));
    TEST_ASSERT_EQUAL_INT(600, arousal_scale_apply(300, INT_MAX));
}

void test_scale_with_offset_and_floor(void) {
    // As orgasm_control_get_effective_threshold() takes it: the scale applies to the saved
    // limit (the limit in force), then a plugin's offset is added and the floor holds it back.
    int in_force = arousal_scale_apply(600, 1200); // 720
    TEST_ASSERT_EQUAL_INT(720, in_force);
    TEST_ASSERT_EQUAL_INT(360, arousal_limit_effective(in_force, -400, 50)); // floor 360
    TEST_ASSERT_EQUAL_INT(620, arousal_limit_effective(in_force, -100, 50));
    TEST_ASSERT_EQUAL_INT(1200, arousal_limit_effective(arousal_scale_apply(600, 2000), 0, 0));
    // At x1 every offset gives what it gave without Limit Scaling.
    for (int off = -700; off <= 700; off += 13) {
        TEST_ASSERT_EQUAL_INT(
            arousal_limit_effective(600, off, 50),
            arousal_limit_effective(arousal_scale_apply(600, 1000), off, 50)
        );
    }
}

// A plugin sets the limit in the counts it reads (arousal_scale_saved_for).
void test_scale_saved_for_is_the_value_at_scale_one(void) {
    for (int v = -10; v <= 70000; v += 7) {
        TEST_ASSERT_EQUAL_INT(v, arousal_scale_saved_for(v, 1000, 600));
    }
    // 0 or less is passed on at any scale: the setter holds it at its lowest value.
    TEST_ASSERT_EQUAL_INT(0, arousal_scale_saved_for(0, 1500, 600));
    TEST_ASSERT_EQUAL_INT(-20, arousal_scale_saved_for(-20, 500, 600));
}

void test_scale_writing_back_what_was_read_changes_nothing(void) {
    static const int SCALES[] = { 500, 667, 800, 999, 1001, 1120, 1319, 1500, 2000 };
    for (size_t i = 0; i < sizeof(SCALES) / sizeof(SCALES[0]); i++) {
        for (int saved = 10; saved <= 4100; saved++) {
            int read = arousal_scale_apply(saved, SCALES[i]);
            TEST_ASSERT_EQUAL_INT(saved, arousal_scale_saved_for(read, SCALES[i], saved));
        }
    }
}

void test_scale_saved_for_gives_back_the_value_set(void) {
    // Scaling up: every saved value has its own scaled value, so the way back is exact whatever
    // the limit was before. Scaling down: several saved values share one scaled value; the one
    // chosen reads back as the value set.
    TEST_ASSERT_EQUAL_INT(300, arousal_scale_saved_for(450, 1500, 10));
    TEST_ASSERT_EQUAL_INT(300, arousal_scale_saved_for(336, 1120, 10));
    TEST_ASSERT_EQUAL_INT(600, arousal_scale_saved_for(300, 500, 10));
    static const int SCALES[] = { 500, 667, 800, 999, 1001, 1120, 1500, 2000 };
    for (size_t i = 0; i < sizeof(SCALES) / sizeof(SCALES[0]); i++) {
        for (int want = 10; want <= 4100; want++) {
            int saved = arousal_scale_saved_for(want, SCALES[i], 10);
            int back = arousal_scale_apply(saved, SCALES[i]);
            // Scaling up, the limit in force moves in steps of up to 2: the nearest one.
            TEST_ASSERT_INT_WITHIN(SCALES[i] > 1000 ? 1 : 0, want, back);
        }
    }
    TEST_ASSERT_EQUAL_INT(INT_MAX, arousal_scale_saved_for(INT_MAX, 500, 10));
    TEST_ASSERT_EQUAL_INT(1, arousal_scale_saved_for(1, 2000, 600)); // never 0
}

// ---------------------------------------------------------------------------------------------
// The rules for using a result

#define PMAX 4095

static calibrate_result_t judged(int ref, int noise, int smallest, int median, int largest, int top) {
    calibrate_params_t params = {
        .limit_percent = 100, .pressure_max = PMAX, .scale_mode = true, .ref_clench = ref
    };
    calibrate_result_t r;
    memset(&r, 0, sizeof(r));
    calibrate_compute_result(&r, &params, 2900, noise, 0, median);
    calibrate_judge_scale(&r, &params, smallest, largest, top);
    return r;
}

void test_judge_accepts_a_clear_result(void) {
    calibrate_result_t r = judged(1000, 30, 1000, 1120, 1200, 4060);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, r.reject);
    TEST_ASSERT_EQUAL_INT(1120, r.scale_permille);
    TEST_ASSERT_EQUAL_INT(1000, r.smallest);
    TEST_ASSERT_EQUAL_INT(1200, r.largest);
    TEST_ASSERT_EQUAL_INT(4060, r.max_reading);
}

void test_judge_first_calibration_is_one(void) {
    calibrate_result_t r = judged(0, 10, 300, 320, 340, 3300);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, r.reject);
    TEST_ASSERT_EQUAL_INT(1000, r.scale_permille);
}

void test_judge_rejects_clipping(void) {
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_CLIPPED, judged(0, 10, 300, 320, 340, PMAX).reject);
    TEST_ASSERT_EQUAL(
        CALIBRATE_REJECT_CLIPPED, judged(0, 10, 300, 320, 340, PMAX - CALIBRATE_SCALE_CLIP_MARGIN).reject
    );
    TEST_ASSERT_EQUAL(
        CALIBRATE_REJECT_NONE, judged(0, 10, 300, 320, 340, PMAX - CALIBRATE_SCALE_CLIP_MARGIN - 1).reject
    );
}

void test_judge_rejects_a_small_squeeze(void) {
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_SMALL, judged(0, 2, 45, 49, 52, 3000).reject);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, judged(0, 2, 45, 50, 52, 3000).reject);
}

void test_judge_rejects_noise(void) {
    // noise x 5 over the squeeze
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NOISY, judged(0, 21, 90, 100, 110, 3000).reject);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, judged(0, 20, 90, 100, 110, 3000).reject);
}

void test_judge_rejects_uneven_squeezes(void) {
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_UNEVEN, judged(0, 5, 100, 150, 201, 3000).reject);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, judged(0, 5, 100, 150, 200, 3000).reject);
}

void test_judge_rejects_a_scale_out_of_range(void) {
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_OUT_OF_RANGE, judged(100, 5, 240, 250, 260, 3000).reject);
    TEST_ASSERT_EQUAL_INT(2500, judged(100, 5, 240, 250, 260, 3000).scale_permille);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, judged(100, 5, 190, 200, 210, 3000).reject);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_OUT_OF_RANGE, judged(1000, 5, 480, 499, 510, 3000).reject);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, judged(1000, 5, 480, 500, 510, 3000).reject);
    // A huge squeeze against a tiny reference: no overflow, still refused.
    calibrate_result_t r = judged(1, 5, 3000, 3000, 3000, 3000);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_OUT_OF_RANGE, r.reject);
    TEST_ASSERT_EQUAL_INT(1000000, r.scale_permille);
}

void test_judge_gives_the_first_reason(void) {
    // Clipped, small, noisy and uneven at once: clipped.
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_CLIPPED, judged(1000, 30, 10, 40, 45, PMAX).reject);
    // Small, noisy and uneven: small.
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_SMALL, judged(1000, 30, 10, 40, 45, 3000).reject);
}

// ---------------------------------------------------------------------------------------------
// The scale-mode steps

#define STEP_MS 28
#define REST 2870

static calibrate_t sc;
static uint16_t sbuf[CALIBRATE_SAMPLE_MAX];
static unsigned long snow;
static calibrate_params_t sparams;

static void s_reset(int ref) {
    snow = 500000;
    sparams = (calibrate_params_t){
        .limit_percent = 100, .pressure_max = PMAX, .scale_mode = true, .ref_clench = ref
    };
    calibrate_open(&sc);
    TEST_ASSERT_TRUE(calibrate_begin(&sc, &sparams, sbuf, CALIBRATE_SAMPLE_MAX, snow));
}

static void s_reading(int pressure, unsigned long step) {
    snow += step;
    calibrate_step(&sc, snow, true, (uint16_t)pressure);
    TEST_ASSERT_FALSE(calibrate_wants_motor(&sc));
}

static void s_hold(int pressure, unsigned long ms, unsigned long step) {
    calibrate_phase_t phase = sc.phase;
    for (unsigned long t = 0; t < ms && sc.phase == phase; t += step) {
        s_reading(pressure + (int)(t / step % 5) - 2, step);
    }
}

static void s_squeeze(int height) {
    for (int i = 1; i <= 7; i++) s_reading(REST + height * i / 7, STEP_MS);
    for (int i = 0; i < 11; i++) s_reading(REST + height, STEP_MS);
    for (int i = 10; i >= 0; i--) s_reading(REST + height * i / 11, STEP_MS);
}

static void s_squeezes(int h1, int h2, int h3) {
    s_hold(REST, 1000, STEP_MS);
    s_squeeze(h1);
    s_hold(REST, 1500, STEP_MS);
    s_squeeze(h2);
    s_hold(REST, 1500, STEP_MS);
    s_squeeze(h3);
    // A pressure calibration counts the last one once no other has started within
    // CALIBRATE_SCALE_MIN_GAP_MS of it.
    if (sc.params.scale_mode) s_hold(REST, 1500, STEP_MS);
}

void test_scale_rest_lasts_twenty_seconds(void) {
    s_reset(0);
    TEST_ASSERT_EQUAL_UINT32(CALIBRATE_SCALE_REST_MS, calibrate_rest_ms(&sc));
    TEST_ASSERT_EQUAL_UINT32(CALIBRATE_SCALE_REST_MS, calibrate_remaining_ms(&sc, snow));
    s_hold(REST, CALIBRATE_SCALE_REST_MS - 500, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_REST, sc.phase);
    TEST_ASSERT_TRUE(calibrate_measuring(&sc));
    s_hold(REST, 1000, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_SQUEEZE, sc.phase);
    TEST_ASSERT_INT_WITHIN(2, REST, sc.rest);
}

void test_scale_rest_fits_the_buffer_at_any_rate(void) {
    // Readings every 5 ms (faster than any control step): the buffer must hold the rest step,
    // spread over all of it.
    s_reset(0);
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, 5);
    TEST_ASSERT_EQUAL(CALIBRATE_SQUEEZE, sc.phase);
    TEST_ASSERT_TRUE(sc.sample_count <= CALIBRATE_SAMPLE_MAX);
    TEST_ASSERT_TRUE(sc.sample_count >= CALIBRATE_SAMPLE_MAX - 2);
}

void test_scale_goes_from_the_squeezes_straight_to_the_result(void) {
    s_reset(1000);
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, STEP_MS);
    s_squeezes(900, 950, 1000); // highest reading 3870, clear of the top of the sensor
    TEST_ASSERT_EQUAL(CALIBRATE_RESULT, sc.phase);
    TEST_ASSERT_FALSE(calibrate_measuring(&sc));
    TEST_ASSERT_INT_WITHIN(30, 950, sc.result.squeeze);
    TEST_ASSERT_TRUE(sc.result.smallest <= sc.result.squeeze);
    TEST_ASSERT_TRUE(sc.result.largest >= sc.result.squeeze);
    TEST_ASSERT_TRUE(sc.result.max_reading >= REST + 990);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, sc.result.reject);
    TEST_ASSERT_INT_WITHIN(30, 950, sc.result.scale_permille);
}

void test_scale_refuses_the_motor_answer(void) {
    s_reset(0);
    TEST_ASSERT_FALSE(calibrate_answer_motor(&sc, true, snow + 5000));
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, STEP_MS);
    s_squeezes(400, 400, 400);
    TEST_ASSERT_EQUAL(CALIBRATE_RESULT, sc.phase);
    TEST_ASSERT_FALSE(calibrate_answer_motor(&sc, true, snow + 5000));
    TEST_ASSERT_FALSE(calibrate_wants_motor(&sc));
}

void test_scale_result_near_the_top_is_not_used(void) {
    s_reset(0);
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, STEP_MS);
    s_squeezes(1100, PMAX - REST, 1100); // one squeeze to the top of the sensor
    TEST_ASSERT_EQUAL(CALIBRATE_RESULT, sc.phase);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_CLIPPED, sc.result.reject);
}

void test_scale_uneven_squeezes_are_not_used(void) {
    s_reset(0);
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, STEP_MS);
    s_squeezes(200, 450, 900);
    TEST_ASSERT_EQUAL(CALIBRATE_RESULT, sc.phase);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_UNEVEN, sc.result.reject);
}

void test_scale_fail_stops_measuring(void) {
    // A button or a client during the squeezes: FAILED, with that reason, nothing to apply.
    s_reset(0);
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_SQUEEZE, sc.phase);
    calibrate_fail(&sc, CALIBRATE_FAIL_BUTTON);
    TEST_ASSERT_EQUAL(CALIBRATE_FAILED, sc.phase);
    TEST_ASSERT_EQUAL(CALIBRATE_FAIL_BUTTON, sc.failure);
    TEST_ASSERT_FALSE(calibrate_measuring(&sc));
    TEST_ASSERT_FALSE(calibrate_can_apply(&sc, snow + 10000));
    s_squeeze(800); // later readings change nothing
    TEST_ASSERT_EQUAL(CALIBRATE_FAILED, sc.phase);
}

void test_plain_mode_is_unchanged_by_the_new_fields(void) {
    // Without scale_mode: 8 s rest and the motor question, as before.
    calibrate_params_t p = { .limit_percent = 100, .pressure_max = PMAX };
    calibrate_open(&sc);
    snow = 1000;
    TEST_ASSERT_TRUE(calibrate_begin(&sc, &p, sbuf, CALIBRATE_SAMPLE_MAX, snow));
    TEST_ASSERT_EQUAL_UINT32(CALIBRATE_REST_MS, calibrate_rest_ms(&sc));
    s_hold(REST, CALIBRATE_REST_MS + 200, STEP_MS);
    s_squeezes(400, 420, 440);
    TEST_ASSERT_EQUAL(CALIBRATE_MOTOR_ASK, sc.phase);
}

// ---------------------------------------------------------------------------------------------
// One clench at a time (CALIBRATE_SCALE_MIN_GAP_MS)

static void s_to_squeezes(void) {
    s_reset(1000);
    s_hold(REST, CALIBRATE_SCALE_REST_MS + 200, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_SQUEEZE, sc.phase);
}

// Quick squeezes about a second apart (onset to onset), as in a recorded train.
static void s_train(int count, int height) {
    for (int i = 0; i < count; i++) {
        s_squeeze(height);
        s_hold(REST, 200, STEP_MS);
    }
}

void test_scale_prompts_clench_then_relax(void) {
    s_to_squeezes();
    TEST_ASSERT_EQUAL(CALIBRATE_PROMPT_CLENCH, calibrate_scale_prompt(&sc, snow));
    for (int i = 1; i <= 7; i++) s_reading(REST + 600 * i / 7, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_PROMPT_HOLD, calibrate_scale_prompt(&sc, snow));
    for (int i = 10; i >= 0; i--) s_reading(REST + 600 * i / 11, STEP_MS);
    // Let go: not counted yet, and the screen asks to relax.
    TEST_ASSERT_EQUAL(0, sc.squeeze_count);
    TEST_ASSERT_EQUAL(CALIBRATE_PROMPT_RELAX, calibrate_scale_prompt(&sc, snow));
    s_hold(REST, 1700, STEP_MS);
    TEST_ASSERT_EQUAL(1, sc.squeeze_count);
    TEST_ASSERT_EQUAL_INT(600, sc.heights[0]);
    TEST_ASSERT_EQUAL(CALIBRATE_PROMPT_CLENCH, calibrate_scale_prompt(&sc, snow));
}

void test_scale_single_clenches_count(void) {
    // Three clenches 2.5 s apart (onset to onset): all three count, with their own heights.
    s_to_squeezes();
    s_squeeze(500);
    s_hold(REST, 1700, STEP_MS);
    s_squeeze(520);
    s_hold(REST, 1700, STEP_MS);
    s_squeeze(540);
    s_hold(REST, 1700, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_RESULT, sc.phase);
    TEST_ASSERT_EQUAL_INT(500, sc.heights[0]);
    TEST_ASSERT_EQUAL_INT(520, sc.heights[1]);
    TEST_ASSERT_EQUAL_INT(540, sc.heights[2]);
    TEST_ASSERT_EQUAL(CALIBRATE_REJECT_NONE, sc.result.reject);
}

void test_scale_train_is_not_counted(void) {
    // Squeezes a second apart never count, not even the first one; one long train ends in
    // too_fast at the squeeze step's 15 s, and nothing can be applied.
    s_to_squeezes();
    s_train(20, 500);
    TEST_ASSERT_EQUAL(0, sc.squeeze_count);
    TEST_ASSERT_EQUAL(CALIBRATE_FAILED, sc.phase);
    TEST_ASSERT_EQUAL(CALIBRATE_FAIL_TOO_FAST, sc.failure);
    TEST_ASSERT_FALSE(calibrate_can_apply(&sc, snow + 10000));
}

void test_scale_train_then_single_clenches_is_asked_again(void) {
    // A train, then one clench at a time: the train is left out and the clenches count.
    s_to_squeezes();
    s_train(4, 900);
    TEST_ASSERT_EQUAL(0, sc.squeeze_count);
    TEST_ASSERT_EQUAL(CALIBRATE_PROMPT_TOO_FAST, calibrate_scale_prompt(&sc, snow));
    s_hold(REST, 2000, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_PROMPT_CLENCH, calibrate_scale_prompt(&sc, snow));
    s_squeezes(500, 500, 500);
    TEST_ASSERT_EQUAL(CALIBRATE_RESULT, sc.phase);
    TEST_ASSERT_EQUAL_INT(500, sc.result.squeeze);
    TEST_ASSERT_EQUAL_INT(500, sc.result.largest);
}

void test_scale_a_clench_followed_too_soon_does_not_count(void) {
    // A counted-looking clench and one 1 s after it: both are left out.
    s_to_squeezes();
    s_squeeze(500);
    s_hold(REST, 200, STEP_MS);
    s_squeeze(500);
    s_hold(REST, 3000, STEP_MS);
    TEST_ASSERT_EQUAL(0, sc.squeeze_count);
    TEST_ASSERT_EQUAL(CALIBRATE_SQUEEZE, sc.phase);
}

void test_scale_three_trains_fail(void) {
    s_to_squeezes();
    s_train(2, 500);
    s_hold(REST, 3000, STEP_MS);
    s_train(2, 500);
    s_hold(REST, 3000, STEP_MS);
    TEST_ASSERT_EQUAL(CALIBRATE_SQUEEZE, sc.phase);
    s_train(2, 500);
    TEST_ASSERT_EQUAL(CALIBRATE_FAILED, sc.phase);
    TEST_ASSERT_EQUAL(CALIBRATE_FAIL_TOO_FAST, sc.failure);
}

void test_plain_mode_counts_quick_squeezes_as_before(void) {
    // The gap rule is only for the pressure calibration.
    calibrate_params_t p = { .limit_percent = 100, .pressure_max = PMAX };
    calibrate_open(&sc);
    snow = 1000;
    TEST_ASSERT_TRUE(calibrate_begin(&sc, &p, sbuf, CALIBRATE_SAMPLE_MAX, snow));
    s_hold(REST, CALIBRATE_REST_MS + 200, STEP_MS);
    s_train(3, 400);
    TEST_ASSERT_EQUAL(CALIBRATE_MOTOR_ASK, sc.phase);
}
