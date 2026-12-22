/**
 * Vibration modes Tide, Staircase, Heartbeat and Surge: the shapes (src/util/waveform_modes.c) and
 * the controllers (src/vibration_modes/waveform_controller.c), compiled as they are. The shapes
 * are stepped here with the tick length given; the controllers take test_detection.c's
 * orgasm_control_get_tick_seconds() (28 ms).
 */
#include "../../src/util/waveform_modes.c"
#include "../../src/vibration_modes/waveform_controller.c"

#include <math.h>
#include <unity.h>

#define KINDS 4
static const waveform_kind_t ALL_KINDS[KINDS] = {
    WAVEFORM_TIDE, WAVEFORM_STAIRCASE, WAVEFORM_HEARTBEAT, WAVEFORM_SURGE
};

// A fixed random sequence for Surge (xorshift32), restartable with a seed.
static uint32_t lcg_state;
static uint32_t test_draw(void) {
    lcg_state ^= lcg_state << 13;
    lcg_state ^= lcg_state >> 17;
    lcg_state ^= lcg_state << 5;
    return lcg_state & 0x7fffffff;
}

// The draw that gives the longest gap (18 s) and burst (3 s): one less than 12001 x 1501, which
// leaves 12000 and 1500 (the two are coprime).
static uint32_t longest_draw(void) {
    return 12001u * 1501u - 1u;
}

// Mean speed of a shape over n ticks of tick_s after its start.
static float run_mean(
    waveform_kind_t kind,
    uint8_t min,
    uint8_t max,
    int ramp,
    float tick_s,
    int n,
    waveform_draw_t draw
) {
    waveform_state_t s;
    waveform_reset(&s);
    waveform_step(&s, kind, 0.0f, ramp, draw);
    double sum = 0;
    for (int i = 0; i < n; i++) {
        sum += waveform_speed(min, max, waveform_step(&s, kind, tick_s, ramp, draw));
    }
    return (float)(sum / n);
}

void test_waveform_speeds_stay_between_min_and_max(void) {
    static const uint8_t speeds[][2] = {
        { 10, 255 }, { 0, 255 }, { 40, 200 }, { 0, 0 }, { 255, 255 }
    };
    static const int ramps[] = { 0, 1, 60, 100000 };
    for (int k = 0; k < KINDS; k++) {
        for (size_t p = 0; p < sizeof(speeds) / sizeof(speeds[0]); p++) {
            for (size_t r = 0; r < sizeof(ramps) / sizeof(ramps[0]); r++) {
                uint8_t min = speeds[p][0], max = speeds[p][1];
                waveform_state_t s;
                waveform_reset(&s);
                lcg_state = 1;
                for (int i = 0; i < 20000; i++) {
                    float share = waveform_step(&s, ALL_KINDS[k], 0.0288f, ramps[r], test_draw);
                    TEST_ASSERT_TRUE(share >= 0.0f && share <= 1.0f);
                    float v = waveform_speed(min, max, share);
                    TEST_ASSERT_TRUE(v >= (float)min && v <= (float)max);
                }
            }
        }
    }
}

void test_waveform_min_above_max_holds_max(void) {
    // Past the config check (a replay's --set): never above Motor Max Speed, as Ramp/Stop.
    for (int k = 0; k < KINDS; k++) {
        waveform_state_t s;
        waveform_reset(&s);
        for (int i = 0; i < 5000; i++) {
            float share = waveform_step(&s, ALL_KINDS[k], 0.0288f, 60, NULL);
            TEST_ASSERT_EQUAL_FLOAT(100.0f, waveform_speed(150, 100, share));
        }
    }
    TEST_ASSERT_EQUAL_FLOAT(100.0f, waveform_speed(150, 100, NAN));
    TEST_ASSERT_EQUAL_FLOAT(10.0f, waveform_speed(10, 200, NAN));
    TEST_ASSERT_EQUAL_FLOAT(200.0f, waveform_speed(10, 200, 7.0f));
    TEST_ASSERT_EQUAL_FLOAT(10.0f, waveform_speed(10, 200, -1.0f));
}

void test_waveform_ramp_time_0_is_full_height_at_once(void) {
    waveform_state_t s;
    waveform_reset(&s);
    // Tide at the start of both waves: its floor, 40 % of a full ramp.
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.4f, waveform_step(&s, WAVEFORM_TIDE, 0.0f, 0, NULL));
    waveform_reset(&s);
    // Heartbeat starts on a pulse: full height.
    TEST_ASSERT_EQUAL_FLOAT(1.0f, waveform_step(&s, WAVEFORM_HEARTBEAT, 0.0f, 0, NULL));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, s.ramp);
    // Negative ramp times (never written by the range check) count as 0.
    waveform_reset(&s);
    TEST_ASSERT_EQUAL_FLOAT(0.3f, waveform_step(&s, WAVEFORM_SURGE, 0.0288f, -5, NULL));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, waveform_ramp_s(0));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, waveform_ramp_s(-1));
    // With a ramp, the start is at the bottom of it.
    waveform_reset(&s);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, waveform_step(&s, WAVEFORM_TIDE, 0.0f, 60, NULL));
}

void test_waveform_odd_ticks_give_finite_speeds(void) {
    TEST_ASSERT_EQUAL_FLOAT(0.0f, waveform_tick_s(0.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, waveform_tick_s(-0.5f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, waveform_tick_s(NAN));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, waveform_tick_s(INFINITY));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, waveform_tick_s(3600.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0288f, waveform_tick_s(0.0288f));

    static const float ticks[] = { 0.0f, -1.0f, NAN, INFINITY, -INFINITY, 1e30f, 1e-30f, 0.0288f };
    for (int k = 0; k < KINDS; k++) {
        waveform_state_t s;
        waveform_reset(&s);
        lcg_state = 7;
        for (int i = 0; i < 4000; i++) {
            float share = waveform_step(&s, ALL_KINDS[k], ticks[i % 8], 60, test_draw);
            TEST_ASSERT_TRUE(isfinite(share) && share >= 0.0f && share <= 1.0f);
            TEST_ASSERT_TRUE(isfinite(s.ramp) && isfinite(s.tide_a_s) && isfinite(s.tide_b_s));
            TEST_ASSERT_TRUE(isfinite(s.stair_s) && isfinite(s.beat) && isfinite(s.surge_left_s));
        }
    }
}

void test_waveform_staircase_goes_four_up_one_back(void) {
    // The level in each 8 s step, from the start, as twelfths.
    static const int levels[] = {
        1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 7, 8, 9, 10, 11, 10, 11, 12, 12, 12, 12, 12, 12
    };
    waveform_state_t s;
    waveform_reset(&s);
    TEST_ASSERT_EQUAL_FLOAT(1.0f / 12.0f, waveform_step(&s, WAVEFORM_STAIRCASE, 0.0f, 60, NULL));
    // Ticks of 0.5 s are exact in binary: 16 to a step. Look at the middle of each.
    for (size_t step = 0; step < sizeof(levels) / sizeof(levels[0]); step++) {
        float share = 0.0f;
        for (int i = 0; i < 16; i++) {
            share = waveform_step(&s, WAVEFORM_STAIRCASE, 0.5f, 60, NULL);
            if (i == 7) TEST_ASSERT_EQUAL_FLOAT((float)levels[step] / 12.0f, share);
        }
    }
    // Hours later it is still at the top, and the step count has not grown past its cap.
    for (int i = 0; i < 100000; i++) waveform_step(&s, WAVEFORM_STAIRCASE, 1.0f, 60, NULL);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, waveform_step(&s, WAVEFORM_STAIRCASE, 1.0f, 60, NULL));
    TEST_ASSERT_TRUE(s.stair_step <= WAVEFORM_STAIR_STEP_CAP);
}

// Heartbeat with the ramp at the top (ramp time 0): a beat every 0.6 s, pulses 0-0.13 s and
// 0.26-0.39 s into it, at the ramp's height; the rest at 35 %.
void test_waveform_heartbeat_pulses_at_the_top_of_the_ramp(void) {
    waveform_state_t s;
    waveform_reset(&s);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, waveform_step(&s, WAVEFORM_HEARTBEAT, 0.0f, 0, NULL));
    const float tick = 0.001f;
    int pulse_starts = 0;
    bool was_pulse = true;
    for (int i = 1; i <= 60000; i++) { // 60 s
        float share = waveform_step(&s, WAVEFORM_HEARTBEAT, tick, 0, NULL);
        TEST_ASSERT_TRUE(share == 1.0f || fabsf(share - WAVEFORM_BEAT_REST) < 1e-6f);
        bool pulse = share == 1.0f;
        float t = i * tick;
        float in_beat = fmodf(t, 0.6f);
        // Away from the edges (float sums drift by well under 5 ms in 60 s).
        float edges[] = { 0.0f, 0.13f, 0.26f, 0.39f, 0.6f };
        bool near_edge = false;
        for (int e = 0; e < 5; e++) near_edge |= fabsf(in_beat - edges[e]) < 0.005f;
        if (!near_edge) {
            bool expected = in_beat < 0.13f || (in_beat >= 0.26f && in_beat < 0.39f);
            TEST_ASSERT_EQUAL(expected, pulse);
        }
        if (pulse && !was_pulse) pulse_starts++;
        was_pulse = pulse;
    }
    // Two pulses a beat, 100 beats a minute; the very first pulse was already on at the start.
    TEST_ASSERT_INT_WITHIN(1, 199, pulse_starts);
}

// At the bottom of a long ramp the beat takes 1.2 s: 50 a minute.
void test_waveform_heartbeat_is_slow_at_the_bottom_of_the_ramp(void) {
    waveform_state_t s;
    waveform_reset(&s);
    waveform_step(&s, WAVEFORM_HEARTBEAT, 0.0f, 1000000, NULL);
    int pulse_starts = 0;
    bool was_pulse = true;
    float first = -1.0f, second_beat = -1.0f;
    for (int i = 1; i <= 60000; i++) {
        float share = waveform_step(&s, WAVEFORM_HEARTBEAT, 0.001f, 1000000, NULL);
        bool pulse = share > 0.9f * s.ramp;
        if (pulse && !was_pulse) {
            pulse_starts++;
            if (first < 0.0f) first = i * 0.001f;
            else if (pulse_starts == 3 && second_beat < 0.0f) second_beat = i * 0.001f;
        }
        was_pulse = pulse;
    }
    TEST_ASSERT_FLOAT_WITHIN(0.003f, 0.26f, first);       // second pulse of the first beat
    TEST_ASSERT_FLOAT_WITHIN(0.003f, 1.2f + 0.26f, second_beat);
    TEST_ASSERT_INT_WITHIN(1, 99, pulse_starts);
}

// Measures Surge's gaps and bursts over a long run at the top of the ramp.
static void surge_runs(
    waveform_draw_t draw,
    float* gap_min,
    float* gap_max,
    float* burst_min,
    float* burst_max,
    int* bursts
) {
    const float tick = 0.0288f;
    waveform_state_t s;
    waveform_reset(&s);
    bool burst = waveform_step(&s, WAVEFORM_SURGE, 0.0f, 0, draw) == 1.0f;
    TEST_ASSERT_FALSE(burst); // it starts with a gap
    float run = 0.0f;
    *gap_min = *burst_min = 1e9f;
    *gap_max = *burst_max = 0.0f;
    *bursts = 0;
    for (int i = 0; i < 200000; i++) { // 96 minutes
        float share = waveform_step(&s, WAVEFORM_SURGE, tick, 0, draw);
        TEST_ASSERT_TRUE(share == 1.0f || fabsf(share - WAVEFORM_SURGE_HUM) < 1e-6f);
        bool now = share == 1.0f;
        if (now != burst) {
            if (burst) {
                if (run < *burst_min) *burst_min = run;
                if (run > *burst_max) *burst_max = run;
                (*bursts)++;
            } else {
                // The first gap is counted from start(), like the others.
                if (run < *gap_min) *gap_min = run;
                if (run > *gap_max) *gap_max = run;
            }
            burst = now;
            run = 0.0f;
        }
        run += tick;
    }
}

void test_waveform_surge_gaps_and_bursts_within_their_ranges(void) {
    // Measured in whole ticks, a run can come out one tick shorter or longer than drawn.
    const float slack = 0.0289f;
    float gap_min, gap_max, burst_min, burst_max;
    int bursts;
    lcg_state = 12345;
    surge_runs(test_draw, &gap_min, &gap_max, &burst_min, &burst_max, &bursts);
    TEST_ASSERT_TRUE(gap_min >= 6.0f - slack && gap_max <= 18.0f + slack);
    TEST_ASSERT_TRUE(burst_min >= 1.5f - slack && burst_max <= 3.0f + slack);
    // The draws spread over the ranges: 96 minutes give some 400 bursts.
    TEST_ASSERT_TRUE(gap_min < 7.0f && gap_max > 17.0f);
    TEST_ASSERT_TRUE(burst_min < 1.7f && burst_max > 2.8f);
    TEST_ASSERT_INT_WITHIN(60, 5760 / 14, bursts);

    // The ends of the ranges exactly: the shortest (no draw) and the longest.
    surge_runs(NULL, &gap_min, &gap_max, &burst_min, &burst_max, &bursts);
    TEST_ASSERT_FLOAT_WITHIN(slack, 6.0f, gap_min);
    TEST_ASSERT_FLOAT_WITHIN(slack, 6.0f, gap_max);
    TEST_ASSERT_FLOAT_WITHIN(slack, 1.5f, burst_min);
    TEST_ASSERT_FLOAT_WITHIN(slack, 1.5f, burst_max);
    surge_runs(longest_draw, &gap_min, &gap_max, &burst_min, &burst_max, &bursts);
    TEST_ASSERT_FLOAT_WITHIN(slack, 18.0f, gap_min);
    TEST_ASSERT_FLOAT_WITHIN(slack, 18.0f, gap_max);
    TEST_ASSERT_FLOAT_WITHIN(slack, 3.0f, burst_min);
    TEST_ASSERT_FLOAT_WITHIN(slack, 3.0f, burst_max);
}

/*
 * Mean speed over the first 150 s (5210 ticks of 28.8 ms) at min 10, max 255, ramp 60, against
 * the research prototype's: Tide 132, Staircase 154, Heartbeat 116 (the same arithmetic, so within
 * half a speed step). Surge's times are random: its expected mean is about 82 (30 % hum, a burst
 * 2.25 s in every 14.25 s on average, on a ramp whose mean over 150 s is 0.72), the prototype's
 * one run gave 83. The mean over 200 sequences must be within 3 of 83 (it is 81.8), and every
 * run within 12 (they spread from 77 to 89: a 150 s run has only 8 to 12 bursts).
 */
void test_waveform_150_s_means_match_the_research(void) {
    const int n = 5210;
    const float tick = 0.0288f;
    float tide = run_mean(WAVEFORM_TIDE, 10, 255, 60, tick, n, NULL);
    float staircase = run_mean(WAVEFORM_STAIRCASE, 10, 255, 60, tick, n, NULL);
    float heartbeat = run_mean(WAVEFORM_HEARTBEAT, 10, 255, 60, tick, n, NULL);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 132.0f, tide);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 154.0f, staircase);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 116.0f, heartbeat);
    double sum = 0;
    for (uint32_t seed = 1; seed <= 200; seed++) {
        lcg_state = seed * 2654435761u | 1u;
        float mean = run_mean(WAVEFORM_SURGE, 10, 255, 60, tick, n, test_draw);
        TEST_ASSERT_FLOAT_WITHIN(12.0f, 83.0f, mean);
        sum += mean;
    }
    TEST_ASSERT_FLOAT_WITHIN(3.0f, 83.0f, (float)(sum / 200));
}

// The controllers: start() begins again from scratch, stop() gives 0, on_edge() always denies.
static void check_restart(const vibration_mode_controller_t* mode) {
    float first[300];
    TEST_ASSERT_EQUAL_FLOAT(0.0f, mode->on_edge());
    float s0 = mode->start();
    for (int i = 0; i < 300; i++) first[i] = mode->increment();
    for (int i = 0; i < 5000; i++) mode->increment();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, mode->on_edge());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, mode->stop());
    TEST_ASSERT_EQUAL_FLOAT(s0, mode->start());
    for (int i = 0; i < 300; i++) TEST_ASSERT_EQUAL_FLOAT(first[i], mode->increment());
    // Also without a stop in between (a restart from manual or plugin control).
    for (int i = 0; i < 777; i++) mode->increment();
    TEST_ASSERT_EQUAL_FLOAT(s0, mode->start());
    for (int i = 0; i < 300; i++) TEST_ASSERT_EQUAL_FLOAT(first[i], mode->increment());
}

void test_waveform_controllers_start_again_from_scratch(void) {
    Config.motor_min_speed = 10;
    Config.motor_max_speed = 255;
    Config.motor_ramp_time_s = 60;
    check_restart(&TideController);
    check_restart(&StaircaseController);
    check_restart(&HeartbeatController);
    // Surge's times are random, but every start is at the hum at the bottom of the ramp.
    TEST_ASSERT_EQUAL_FLOAT(10.0f, SurgeController.start());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, SurgeController.on_edge());
    for (int i = 0; i < 1000; i++) {
        float v = SurgeController.increment();
        TEST_ASSERT_TRUE(v >= 10.0f && v <= 255.0f);
    }
    TEST_ASSERT_EQUAL_FLOAT(0.0f, SurgeController.stop());
    TEST_ASSERT_EQUAL_FLOAT(10.0f, SurgeController.start());
}

// A mode chosen while another runs carries on without a start: still within the range.
void test_waveform_controllers_switched_while_running_stay_in_range(void) {
    Config.motor_min_speed = 30;
    Config.motor_max_speed = 200;
    Config.motor_ramp_time_s = 10;
    const vibration_mode_controller_t* modes[] = {
        &TideController, &StaircaseController, &HeartbeatController, &SurgeController
    };
    modes[0]->start();
    for (int i = 0; i < 20000; i++) {
        float v = modes[(i / 97) % 4]->increment();
        TEST_ASSERT_TRUE(v >= 30.0f && v <= 200.0f);
    }
    // Settings changed during a run: the range moves with them.
    Config.motor_max_speed = 20;
    for (int i = 0; i < 1000; i++) TEST_ASSERT_EQUAL_FLOAT(20.0f, modes[i % 4]->increment());
    for (int k = 0; k < 4; k++) TEST_ASSERT_EQUAL_FLOAT(0.0f, modes[k]->stop());
}
