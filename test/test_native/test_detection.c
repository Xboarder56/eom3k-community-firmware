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
// The limit the arousal gates are a percentage of (orgasm_control_get_detector_gate_base()).
static int gate_base = 300;
int orgasm_control_get_detector_gate_base(void) {
    return gate_base;
}
// The pressure calibration's scale (Limit Scaling); 1000 is x1, as with cal_enabled off.
static int cal_permille = 1000;
int orgasm_control_get_cal_scale_permille(void) {
    return cal_permille;
}
// Series mode's context gate: the motor on in automatic mode or under a plugin.
static orgasm_output_mode_t output_mode = OC_MANUAL_CONTROL;
static uint8_t motor_speed = 0;
orgasm_output_mode_t orgasm_control_get_output_mode(void) {
    return output_mode;
}
uint8_t orgasm_control_get_motor_speed(void) {
    return motor_speed;
}
// The source the detector gave its last orgasm_start, as a handler sees it during the dispatch.
static const char* dispatched_source;

void event_manager_dispatch(const char* event, EVENT_HANDLER_ARG_TYPE ptr, int arg) {
    if (event == EVT_ORGASM_START) {
        orgasm_events++;
        dispatched_source = orgasm_detection_get_report_source();
    }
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
    Config.od_series_min_rise = 0;
    Config.od_series_max_width_ms = 1000;
    Config.od_series_context_gate = false;
}

static void start(bool episode) {
    detection_defaults(episode);
    cal_permille = 1000;
    gate_base = 300;
    clock_us = 1000000;
    orgasm_events = edge_events = 0;
    dispatched_source = NULL;
    output_mode = OC_MANUAL_CONTROL;
    motor_speed = 0;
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

// A recorded pattern: one contraction that reaches the threshold, then contractions 1.2 s apart that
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

// ---- Series mode (od_mode OD_MODE_SERIES)

static void start_series(void) {
    start(false);
    Config.od_mode = OD_MODE_SERIES;
}

// A pulse: up by `height` over rise_ms, held for top_ms, back down over fall_ms, then rest until
// period_ms has passed since it began.
static void pulse(int from, int height, int rise_ms, int top_ms, int fall_ms, int period_ms) {
    int t = 0;
    for (int u = 0; u < rise_ms; u += STEP_MS, t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick((uint16_t)(from + height * u / rise_ms), 1000);
    }
    hold(from + height, top_ms);
    t += top_ms;
    for (int u = 0; u < fall_ms; u += STEP_MS, t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick((uint16_t)(from + height - height * u / fall_ms), 1000);
    }
    if (period_ms > t) hold(from, period_ms - t);
}

// No readings for `ms` (a blocked main loop).
static void gap(int ms) {
    clock_us += (int64_t)ms * 1000;
}

void test_detection_series_reports_a_contraction_series_once(void) {
    // Bohlen 1980: about 0.6 s apart at first, each interval about 0.1 s longer; 10 contractions.
    start_series();
    for (int i = 0; i < 10; i++) contraction(REST, 200, REST, 600 + 100 * i);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
    TEST_ASSERT_TRUE(orgasm_detection_last_was_rhythmic());
}

void test_detection_series_three_contractions_are_not_enough(void) {
    // od_rhythmic_min_peaks 4.
    start_series();
    for (int i = 0; i < 3; i++) contraction(REST, 200, REST, 800);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
}

void test_detection_series_ignores_a_hold(void) {
    // A 5.5 s hold, and an 8 s one: the sustained fallback (8 s) that would report it in auto
    // mode does not report in series mode.
    start_series();
    pulse(REST, 300, 300, 5500, 300, 7000);
    pulse(REST, 300, 300, 8500, 300, 10000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
    TEST_ASSERT_TRUE(edge_events >= 1);

    start(false);
    pulse(REST, 300, 300, 8500, 300, 10000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

void test_detection_series_ignores_single_clenches(void) {
    // Firm single clenches, 1.3 s wide at half height, 1.8 s apart (inside the interval bounds):
    // wider than od_series_max_width_ms (1000), so none counts.
    start_series();
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 1150, 150, 1800);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
}

void test_detection_series_reports_a_deliberate_train(void) {
    // Quick deliberate squeezes about 1 s apart look like contractions and are reported: a known
    // limit. The context gate holds them back when they are not made with the motor running in
    // automatic mode.
    start_series();
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 200, 150, 1000);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);

    start_series();
    Config.od_series_context_gate = true;
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 200, 150, 1000);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);

    start_series();
    Config.od_series_context_gate = true;
    output_mode = OC_AUTOMAITC_CONTROL;
    motor_speed = 200;
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 200, 150, 1000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

// Series Gate under a plugin: automatic mode first, then `mode` with the motor at `speed` for 20 s
// (longer than the gate's 15 s), then a train of contractions.
static int series_gate_after(orgasm_output_mode_t mode, uint8_t speed) {
    start_series();
    Config.od_series_context_gate = true;
    output_mode = OC_AUTOMAITC_CONTROL;
    motor_speed = 150;
    hold(REST, 2000);
    output_mode = mode;
    motor_speed = speed;
    hold(REST, 20000);
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 200, 150, 1000);
    hold(REST, 4000);
    return orgasm_events;
}

void test_detection_series_gate_counts_plugin_control(void) {
    // A plugin running the motor opens the gate as automatic mode does.
    TEST_ASSERT_EQUAL(1, series_gate_after(OC_PLUGIN_CONTROL, 150));
    // A plugin that holds the motor off does not, nor does manual mode with the motor on.
    TEST_ASSERT_EQUAL(0, series_gate_after(OC_PLUGIN_CONTROL, 0));
    TEST_ASSERT_EQUAL(0, series_gate_after(OC_MANUAL_CONTROL, 150));
    // Automatic mode throughout, as before.
    TEST_ASSERT_EQUAL(1, series_gate_after(OC_AUTOMAITC_CONTROL, 150));
}

void test_detection_gates_follow_the_gate_base(void) {
    // A held clench (sustained fallback, 8 s) at arousal 1000 (every tick here): reported while
    // 70 % of the gate base is at most 1000, not above.
    start(false);
    gate_base = 1428; // gate 999
    pulse(REST, 300, 300, 8500, 300, 10000);
    TEST_ASSERT_EQUAL(1, orgasm_events);

    start(false);
    gate_base = 1500; // gate 1050
    pulse(REST, 300, 300, 8500, 300, 10000);
    TEST_ASSERT_EQUAL(0, orgasm_events);

    // Series: half the gate, 999 then 1050.
    start_series();
    gate_base = 2857;
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 200, 150, 1000);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);

    start_series();
    gate_base = 3000;
    for (int i = 0; i < 6; i++) pulse(REST, 300, 150, 200, 150, 1000);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
}

void test_detection_series_counts_contractions_on_a_held_clench(void) {
    // A clench held for 3 s, then contractions on top of it that never come back to rest.
    start_series();
    pulse(REST, 300, 200, 3000, 0, 3200);
    for (int i = 0; i < 5; i++) contraction(REST + 300, 150, REST + 300, 900);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

void test_detection_series_needs_relaxing_between_contractions(void) {
    // Each low point 100 above the one before (od_relax_gate_counts 50): a rising staircase of
    // squeezes, not a relaxed series.
    start_series();
    for (int i = 0; i < 6; i++) contraction(REST + 100 * i, 200, REST + 100 * (i + 1), 900);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
}

void test_detection_series_gap_inside_a_pulse(void) {
    // A gap of 1.2 s in the readings while a pulse is up makes it wider than 1000 ms: it is not
    // counted, and the next pulse is too far from the one before it to continue the series
    // (counted, it would complete one).
    start_series();
    contraction(REST, 200, REST, 800);
    contraction(REST, 200, REST, 800);
    pulse(REST, 200, 300, 0, 0, 0);
    gap(1200);
    hold(REST, 200);
    contraction(REST, 200, REST, 800);
    contraction(REST, 200, REST, 800);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);

    // A gap of 100 ms (a slow step) inside a pulse leaves it a pulse.
    start_series();
    contraction(REST, 200, REST, 800);
    contraction(REST, 200, REST, 800);
    pulse(REST, 200, 300, 0, 0, 0);
    gap(100);
    for (int u = 0; u < 400; u += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick((uint16_t)(REST + 200 - 200 * u / 400), 1000);
    }
    contraction(REST, 200, REST, 800);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

void test_detection_series_off_in_other_modes(void) {
    // The same contractions under the clench level: auto mode does not see them, series mode does.
    start(false);
    for (int i = 0; i < 6; i++) contraction(REST, 150, REST, 900);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);

    start_series();
    for (int i = 0; i < 6; i++) contraction(REST, 150, REST, 900);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

void test_detection_series_switch_mid_series_starts_over(void) {
    // Two contractions in auto mode, then series mode: the series starts with the switch, so two
    // more are not enough, four are.
    start(false);
    for (int i = 0; i < 2; i++) contraction(REST, 150, REST, 900);
    Config.od_mode = OD_MODE_SERIES;
    for (int i = 0; i < 2; i++) contraction(REST, 150, REST, 900);
    TEST_ASSERT_EQUAL(0, orgasm_events);
    for (int i = 0; i < 2; i++) contraction(REST, 150, REST, 900);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

void test_detection_series_min_rise_and_scale(void) {
    // od_series_min_rise 0 uses od_peak_min_amplitude (40); 200 needs a rise of 200, which
    // Limit Scaling x0.5 brings down to 100.
    start_series();
    Config.od_series_min_rise = 200;
    for (int i = 0; i < 6; i++) contraction(REST, 150, REST, 900);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);

    start_series();
    Config.od_series_min_rise = 200;
    cal_permille = 500;
    for (int i = 0; i < 6; i++) contraction(REST, 150, REST, 900);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}

// Which rule reported: given to orgasm_start's handlers during the dispatch only (the recording's
// "series" marker, the WebSocket event's source) and kept for getState, armed or not.
void test_detection_reports_its_source(void) {
    start_series();
    TEST_ASSERT_EQUAL_STRING("", orgasm_detection_get_last_source());
    for (int i = 0; i < 10; i++) contraction(REST, 200, REST, 600 + 100 * i);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
    TEST_ASSERT_EQUAL_STRING("series", dispatched_source);
    TEST_ASSERT_EQUAL_STRING("series", orgasm_detection_get_last_source());
    TEST_ASSERT_NULL(orgasm_detection_get_report_source());
    // The CSV column keeps R for it.
    TEST_ASSERT_TRUE(orgasm_detection_last_was_rhythmic());

    // Not armed: nothing is dispatched, the detection is still noted.
    start_series();
    Config.od_detection_armed = false;
    for (int i = 0; i < 10; i++) contraction(REST, 200, REST, 600 + 100 * i);
    hold(REST, 4000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
    TEST_ASSERT_NULL(dispatched_source);
    TEST_ASSERT_EQUAL_STRING("series", orgasm_detection_get_last_source());

    // Auto mode: the recorded pattern (episode tracking on) is reported by rhythm, a long hold by the
    // sustained fallback.
    start(true);
    s8_like_over();
    TEST_ASSERT_EQUAL(1, orgasm_events);
    TEST_ASSERT_EQUAL_STRING("rhythm", dispatched_source);
    TEST_ASSERT_EQUAL_STRING("rhythm", orgasm_detection_get_last_source());

    start(false);
    pulse(REST, 300, 300, 8500, 300, 10000);
    TEST_ASSERT_EQUAL(1, orgasm_events);
    TEST_ASSERT_EQUAL_STRING("sustained", dispatched_source);
    TEST_ASSERT_EQUAL_STRING("sustained", orgasm_detection_get_last_source());
    TEST_ASSERT_NULL(orgasm_detection_get_report_source());
}

// ---- Clench Boost (orgasm_detection_boost_active)

// The resting pressure rises by 300 and stays: how long (ms) the boost is on in the next 60 s.
static int boost_ms_after_a_lasting_rise(int mode, bool episode) {
    start(episode);
    Config.od_mode = mode;
    int on = 0;
    for (int t = 0; t < 60000; t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick(REST + 300, 1000);
        if (orgasm_detection_boost_active()) on += STEP_MS;
    }
    return on;
}

void test_detection_boost_ends_with_a_lasting_rise_in_every_mode(void) {
    static const int modes[] = { OD_MODE_AUTO, OD_MODE_SUSTAINED, OD_MODE_RHYTHMIC, OD_MODE_SERIES };
    for (int episode = 0; episode < 2; episode++) {
        int in_auto = boost_ms_after_a_lasting_rise(OD_MODE_AUTO, episode);
        TEST_ASSERT_INT_WITHIN(STEP_MS, 8000, in_auto);
        for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
            TEST_ASSERT_EQUAL(in_auto, boost_ms_after_a_lasting_rise(modes[i], episode));
            // Only the boost ends: rhythm and series modes stay in the clench and report nothing.
            bool reports = modes[i] == OD_MODE_AUTO || modes[i] == OD_MODE_SUSTAINED;
            TEST_ASSERT_EQUAL(reports ? 1 : 0, orgasm_events);
            TEST_ASSERT_EQUAL(
                reports ? OD_STATE_DETECTED : OD_STATE_SUSTAINED, orgasm_detection_get_state()
            );
        }
    }
}

void test_detection_boost_ends_also_during_a_rhythm(void) {
    // Regular small swings on the raised pressure (a pulse) keep the state at rhythm in series mode.
    for (int episode = 0; episode < 2; episode++) {
        start(episode);
        Config.od_mode = OD_MODE_SERIES;
        Config.od_series_min_rise = 200;
        hold(REST + 300, 1000);
        for (int i = 0; i < 5; i++) contraction(REST + 300, 60, REST + 300, 900);
        TEST_ASSERT_EQUAL(OD_STATE_RHYTHMIC, orgasm_detection_get_state());
        TEST_ASSERT_TRUE(orgasm_detection_boost_active());
        for (int i = 0; i < 5; i++) contraction(REST + 300, 60, REST + 300, 900);
        TEST_ASSERT_EQUAL(OD_STATE_RHYTHMIC, orgasm_detection_get_state());
        TEST_ASSERT_FALSE(orgasm_detection_boost_active());
        // The rhythm stops, the clench stays: the boost does not start again.
        for (int t = 0; t < 10000; t += STEP_MS) {
            hold(REST + 300, STEP_MS);
            TEST_ASSERT_FALSE(orgasm_detection_boost_active());
        }
        TEST_ASSERT_EQUAL(0, orgasm_events);
    }
}

void test_detection_boost_is_back_for_the_next_clench(void) {
    start_series();
    TEST_ASSERT_FALSE(orgasm_detection_boost_active());
    hold(REST + 300, 10000);
    TEST_ASSERT_FALSE(orgasm_detection_boost_active());
    hold(REST, 3000);
    TEST_ASSERT_EQUAL(OD_STATE_IDLE, orgasm_detection_get_state());
    hold(REST + 300, 1000);
    TEST_ASSERT_TRUE(orgasm_detection_boost_active());
}

void test_detection_boost_in_auto_is_the_state(void) {
    // Auto below the gate at 8 s: no report, the state and the boost go on, as always.
    start(false);
    hold(REST + 300, 1000);
    for (int t = 0; t < 20000; t += STEP_MS) {
        clock_us += STEP_MS * 1000;
        orgasm_detection_tick(REST + 300, 0);
    }
    TEST_ASSERT_EQUAL(OD_STATE_SUSTAINED, orgasm_detection_get_state());
    TEST_ASSERT_TRUE(orgasm_detection_boost_active());
}

// ---- od_rhythmic_min_peaks at its lowest value

void test_detection_lowest_min_peaks_needs_a_series(void) {
    // Series mode: single squeezes well apart are no series, two contractions in rhythm are one.
    start_series();
    Config.od_rhythmic_min_peaks = OD_RHYTHMIC_MIN_PEAKS_MIN;
    for (int i = 0; i < 3; i++) contraction(REST, 300, REST, 6000);
    TEST_ASSERT_EQUAL(0, orgasm_events);
    for (int i = 0; i < 2; i++) contraction(REST, 300, REST, 900);
    TEST_ASSERT_EQUAL(1, orgasm_events);

    // The rhythm rule needs three whatever is set: it reports at the same contraction with 2 as
    // with 3.
    int at[2];
    for (int i = 0; i < 2; i++) {
        start(false);
        Config.od_mode = OD_MODE_RHYTHMIC;
        Config.od_rhythmic_min_peaks = OD_RHYTHMIC_MIN_PEAKS_MIN + i;
        for (at[i] = 0; at[i] < 8 && orgasm_events == 0; at[i]++) contraction(REST, 300, REST, 900);
        TEST_ASSERT_EQUAL(1, orgasm_events);
    }
    TEST_ASSERT_EQUAL(at[1], at[0]);
    TEST_ASSERT_GREATER_OR_EQUAL(3, at[0]);
}

void test_detection_highest_min_peaks_still_reports(void) {
    start(false);
    Config.od_mode = OD_MODE_RHYTHMIC;
    Config.od_rhythmic_min_peaks = OD_RHYTHMIC_MIN_PEAKS_MAX;
    for (int i = 0; i < 12; i++) contraction(REST, 300, REST, 900);
    TEST_ASSERT_EQUAL(1, orgasm_events);
}
