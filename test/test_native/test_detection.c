/**
 * The orgasm detector (src/orgasm_detection.c), compiled as it is, fed made-up pressure series at
 * the control-step rate. Covers od_episode_tracking: with it off a series of contractions under
 * the threshold above an inflated baseline is lost to the dropout, with it on the episode lasts
 * and the contraction that starts it is counted; the sustained fallback still needs a held
 * clench.
 */
#include "../../src/orgasm_detection.c"

#include <unity.h>

#define STEP_MS 28
#define REST 3000

// The event names, as src/system/event_manager.c defines them on the device.
EVENTS(EVENT_DEFINE);

static int64_t clock_us;
static int orgasm_events, edge_events;

int64_t esp_timer_get_time(void) {
    return clock_us;
}
float orgasm_control_get_tick_seconds(void) {
    return STEP_MS / 1000.0f;
}
int orgasm_control_get_effective_threshold(void) {
    return 300;
}
// The pressure calibration's scale (Limit Scaling); 1000 is x1, as with cal_enabled off.
static int cal_permille = 1000;
int orgasm_control_get_cal_scale_permille(void) {
    return cal_permille;
}
void event_manager_dispatch(const char* event, EVENT_HANDLER_ARG_TYPE ptr, int arg) {
    if (event == EVT_ORGASM_START) orgasm_events++;
    if (event == EVT_EDGE_START) edge_events++;
}

static void detection_defaults(bool episode) {
    Config.od_mode = OD_MODE_AUTO;
    Config.od_sustained_threshold = 200;
    Config.od_sustained_fallback_ms = 8000;
    Config.od_sustained_dropout_ms = 1300;
    Config.od_peak_min_amplitude = 40;
    Config.od_rhythmic_min_peaks = 4;
    Config.od_rhythmic_interval_min_ms = 500;
    Config.od_rhythmic_interval_max_ms = 2000;
    Config.od_rhythmic_interval_variance_ms = 350;
    Config.od_rhythmic_timeout_ms = 1500;
    Config.od_relax_gate = false;
    Config.od_relax_gate_counts = 50;
    Config.od_arousal_gate_percent = 70;
    Config.od_recovery_ms = 3000;
    Config.od_auto_rezero_ms = 0;
    Config.od_auto_rezero_before_orgasm = false;
    Config.od_detection_armed = true;
    Config.od_episode_tracking = episode;
    Config.update_frequency_hz = 50;
}

static void start(bool episode) {
    detection_defaults(episode);
    cal_permille = 1000;
    clock_us = 1000000;
    orgasm_events = edge_events = 0;
    orgasm_detection_init();
    // 20 s at rest: the baseline settles at REST.
    for (int i = 0; i < 20000 / STEP_MS; i++) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick(REST, 1000);
    }
}

static void hold(int pressure, int ms) {
    for (int t = 0; t < ms; t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick((uint16_t)pressure, 1000);
    }
}

// One contraction from `from` to `from + height` and back to `to`, over about 700 ms, then
// `to` until `period_ms` has passed.
static void contraction(int from, int height, int to, int period_ms) {
    const int rise = 300, fall = 400;
    int t = 0;
    for (; t < rise; t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick((uint16_t)(from + height * t / rise), 1000);
    }
    for (int u = 0; u < fall; u += STEP_MS, t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick((uint16_t)(from + height + (to - from - height) * u / fall), 1000);
    }
    if (period_ms > t) hold(to, period_ms - t);
}

// The S8 over: one contraction that reaches the threshold, then contractions 1.2 s apart that
// stay under it (+150 above the baseline, from troughs below it).
static void s8_like_over(void) {
    contraction(REST, 260, REST - 40, 1200);
    for (int i = 0; i < 5; i++) contraction(REST - 40, 190, REST - 40, 1200);
    hold(REST, 4000);
}

void test_detection_episode_off_loses_contractions_under_threshold(void) {
    start(false);
    s8_like_over();
    TEST_ASSERT_EQUAL(1, edge_events);
    TEST_ASSERT_EQUAL(0, orgasm_events);
}

void test_detection_episode_on_detects_them(void) {
    start(true);
    s8_like_over();
    TEST_ASSERT_EQUAL(1, edge_events);
    TEST_ASSERT_EQUAL(1, orgasm_events);
    TEST_ASSERT_TRUE(orgasm_detection_last_was_rhythmic());
}

void test_detection_episode_counts_the_peak_that_starts_sustained(void) {
    // Off: the trough is set at the entry tick, so the first peak is under od_peak_min_amplitude.
    start(false);
    contraction(REST, 230, REST, 1000);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    TEST_ASSERT_EQUAL(0, orgasm_detection_get_peak_count());

    start(true);
    contraction(REST, 230, REST, 1000);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    TEST_ASSERT_EQUAL(1, orgasm_detection_get_peak_count());
}

void test_detection_episode_still_ends_without_contractions(void) {
    start(true);
    contraction(REST, 260, REST, 700);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    // Back at rest, nothing moving: gone after the dropout time.
    hold(REST, 1300 + 2 * STEP_MS);
    TEST_ASSERT_EQUAL(OD_STATE_IDLE, orgasm_detection_get_state());
}

void test_detection_episode_fallback_needs_a_held_clench(void) {
    // Sustained-only mode, so that the rhythm path cannot report: contractions under the
    // threshold keep the episode going for 12 s, longer than the 8 s fallback, but nothing is
    // held, so no orgasm.
    start(true);
    Config.od_mode = OD_MODE_SUSTAINED;
    contraction(REST, 260, REST - 40, 1000);
    for (int i = 0; i < 11; i++) contraction(REST - 40, 190, REST - 40, 1000);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    TEST_ASSERT_EQUAL(0, orgasm_events);

    // A held clench still reports after the fallback time, as with the setting off.
    start(true);
    Config.od_mode = OD_MODE_SUSTAINED;
    hold(REST + 300, 8000 + 2 * STEP_MS);
    TEST_ASSERT_EQUAL(1, orgasm_events);
    TEST_ASSERT_EQUAL(OD_STATE_DETECTED, orgasm_detection_get_state());
}

void test_detection_episode_hold_reports_as_before(void) {
    // Off and on agree on a plain held clench and on rest.
    for (int on = 0; on < 2; on++) {
        start(on);
        hold(REST + 300, 7000);
        TEST_ASSERT_EQUAL(0, orgasm_events);
        hold(REST + 300, 1100);
        TEST_ASSERT_EQUAL(1, orgasm_events);
    }
}

// The setting is fixed for an episode when it begins: switching it part-way (menu, configSet)
// must not make the fallback read a start time that this episode never set.
void test_detection_episode_switched_on_mid_clench_reports_no_orgasm(void) {
    start(false);
    hold(REST + 300, 2000);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    Config.od_episode_tracking = true;
    hold(REST + 300, 2000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    // The clench is still reported at the fallback time, counted from its real start.
    hold(REST + 300, 4000 + 2 * STEP_MS);
    TEST_ASSERT_EQUAL(1, orgasm_events);
    // The next episode runs with the setting on: a contraction that starts it is counted.
    hold(REST, 8000);
    TEST_ASSERT_EQUAL(OD_STATE_IDLE, orgasm_detection_get_state());
    contraction(REST, 230, REST, 1000);
    TEST_ASSERT_EQUAL(1, orgasm_detection_get_peak_count());
}

void test_detection_episode_switched_off_mid_episode_reports_no_orgasm(void) {
    // Sustained-only mode. Contractions under the threshold keep an episode going for 12 s; the
    // setting goes off during a clench above the threshold. Nothing was held for 8 s.
    start(true);
    Config.od_mode = OD_MODE_SUSTAINED;
    contraction(REST, 260, REST - 40, 1000);
    for (int i = 0; i < 11; i++) contraction(REST - 40, 190, REST - 40, 1000);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    hold(REST + 300, 200);
    Config.od_episode_tracking = false;
    hold(REST + 300, 1000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
}

// ---------------------------------------------------------------------------------------------
// Limit Scaling (cal_enabled): the od_* settings in sensor counts follow the scale.

void test_detection_counts_are_exact_at_scale_one(void) {
    start(false);
    _scale_counts();
    TEST_ASSERT_EQUAL_INT(200, od_counts.sustained_threshold);
    TEST_ASSERT_EQUAL_INT(40, od_counts.peak_min_amplitude);
    TEST_ASSERT_EQUAL_INT(50, od_counts.relax_gate_counts);
    // Any value, also ones over 65535 from a hand-edited file, is used exactly as set.
    Config.od_sustained_threshold = 100000;
    Config.od_peak_min_amplitude = 0;
    Config.od_relax_gate_counts = 500;
    _scale_counts();
    TEST_ASSERT_EQUAL_INT(100000, od_counts.sustained_threshold);
    TEST_ASSERT_EQUAL_INT(0, od_counts.peak_min_amplitude);
    TEST_ASSERT_EQUAL_INT(500, od_counts.relax_gate_counts);
}

void test_detection_counts_scale_rounded_and_held(void) {
    start(false);
    cal_permille = 1500;
    _scale_counts();
    TEST_ASSERT_EQUAL_INT(300, od_counts.sustained_threshold);
    TEST_ASSERT_EQUAL_INT(60, od_counts.peak_min_amplitude);
    TEST_ASSERT_EQUAL_INT(75, od_counts.relax_gate_counts);
    cal_permille = 667;
    _scale_counts();
    TEST_ASSERT_EQUAL_INT(133, od_counts.sustained_threshold); // 133.4
    TEST_ASSERT_EQUAL_INT(27, od_counts.peak_min_amplitude);   // 26.68
    TEST_ASSERT_EQUAL_INT(33, od_counts.relax_gate_counts);    // 33.35
    // 0 stays 0 (the setting's own meaning); od_relax_gate_counts stays within 0..500.
    Config.od_peak_min_amplitude = 0;
    Config.od_relax_gate_counts = 400;
    cal_permille = 2000;
    _scale_counts();
    TEST_ASSERT_EQUAL_INT(0, od_counts.peak_min_amplitude);
    TEST_ASSERT_EQUAL_INT(500, od_counts.relax_gate_counts);
}

void test_detection_threshold_follows_the_scale(void) {
    // A clench of +260 enters SUSTAINED against od_sustained_threshold 200 (x1), not against
    // 300 (x1.5); at x0.5 (100) a clench of +150 does.
    start(false);
    contraction(REST, 260, REST, 700);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());

    start(false);
    cal_permille = 1500;
    contraction(REST, 260, REST, 700);
    TEST_ASSERT_EQUAL(OD_STATE_IDLE, orgasm_detection_get_state());
    TEST_ASSERT_EQUAL(0, edge_events);

    start(false);
    contraction(REST, 150, REST, 700);
    TEST_ASSERT_EQUAL(OD_STATE_IDLE, orgasm_detection_get_state());
    start(false);
    cal_permille = 500;
    contraction(REST, 150, REST, 700);
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
}
