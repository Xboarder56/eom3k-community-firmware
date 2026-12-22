#include "util/waveform_modes.h"
#include "vibration_mode_controller.h"
#include <math.h>
#include <stddef.h>

#define WAVEFORM_TWO_PI 6.28318530718f

// Staircase reaches the top level for good at step 17 (17 - 2 x 3 + 1 = 12); counting further
// changes nothing.
#define WAVEFORM_STAIR_STEP_CAP 20

void waveform_reset(waveform_state_t* state) {
    state->ramp = 0.0f;
    state->tide_a_s = 0.0f;
    state->tide_b_s = 0.0f;
    state->stair_s = 0.0f;
    state->stair_step = 0;
    state->beat = 0.0f;
    state->surge_drawn = false;
    state->surge_burst = false;
    state->surge_left_s = 0.0f;
}

float waveform_tick_s(float tick_s) {
    // !(x > 0) is also true for NaN.
    if (!(tick_s > 0.0f)) return 0.0f;
    if (tick_s > WAVEFORM_MAX_TICK_S) return WAVEFORM_MAX_TICK_S;
    return tick_s;
}

float waveform_ramp_s(int ramp_time_s) {
    if (ramp_time_s <= 0) return 0.0f;
    return (float)ramp_time_s * OC_LEGACY_TICKS_PER_SETTING_SECOND * OC_LEGACY_TICK_S;
}

// (1 - cos(2 pi t / period)) / 2: 0 at the start of the wave, 1 half way.
static float wave(float t_s, float period_s) {
    return (1.0f - cosf(WAVEFORM_TWO_PI * t_s / period_s)) * 0.5f;
}

// A time drawn between min_ms and max_ms, both included, in seconds.
static float draw_s(waveform_draw_t draw, uint32_t min_ms, uint32_t max_ms) {
    uint32_t value = draw != NULL ? draw() : 0u;
    return (float)(min_ms + value % (max_ms - min_ms + 1u)) / 1000.0f;
}

static float tide(waveform_state_t* s, float tick_s) {
    s->tide_a_s = fmodf(s->tide_a_s + tick_s, WAVEFORM_TIDE_PERIOD_A_S);
    s->tide_b_s = fmodf(s->tide_b_s + tick_s, WAVEFORM_TIDE_PERIOD_B_S);
    float mix = 0.6f * wave(s->tide_a_s, WAVEFORM_TIDE_PERIOD_A_S) +
                0.4f * wave(s->tide_b_s, WAVEFORM_TIDE_PERIOD_B_S);
    return s->ramp * (WAVEFORM_TIDE_FLOOR + (1.0f - WAVEFORM_TIDE_FLOOR) * mix);
}

static float staircase(waveform_state_t* s, float tick_s) {
    s->stair_s += tick_s;
    // A tick is at most a second, so this runs once at most; while keeps it right regardless.
    while (s->stair_s >= WAVEFORM_STAIR_STEP_S) {
        s->stair_s -= WAVEFORM_STAIR_STEP_S;
        if (s->stair_step < WAVEFORM_STAIR_STEP_CAP) s->stair_step++;
    }
    // Four up, one back: every fifth step goes down one instead of up.
    int k = s->stair_step;
    int level = k - 2 * (k / 5) + 1;
    if (level > WAVEFORM_STAIR_LEVELS) level = WAVEFORM_STAIR_LEVELS;
    return (float)level / (float)WAVEFORM_STAIR_LEVELS;
}

static float heartbeat(waveform_state_t* s, float tick_s) {
    float period_s = WAVEFORM_BEAT_SLOW_S - (WAVEFORM_BEAT_SLOW_S - WAVEFORM_BEAT_FAST_S) * s->ramp;
    s->beat = fmodf(s->beat + tick_s / period_s, 1.0f);
    float in_beat_s = s->beat * period_s; // seconds into this beat
    bool pulse = in_beat_s < WAVEFORM_BEAT_PULSE_S || (in_beat_s >= 2.0f * WAVEFORM_BEAT_PULSE_S &&
                                                       in_beat_s < 3.0f * WAVEFORM_BEAT_PULSE_S);
    return s->ramp * (pulse ? 1.0f : WAVEFORM_BEAT_REST);
}

static float surge(waveform_state_t* s, float tick_s, waveform_draw_t draw) {
    // The gaps and bursts take turns. surge_left_s is what is left of the present one; when it
    // runs out the next one starts, its length drawn, and the time it overran is taken off it.
    if (!s->surge_drawn) {
        s->surge_drawn = true;
        s->surge_burst = false;
        s->surge_left_s = draw_s(draw, WAVEFORM_SURGE_GAP_MIN_MS, WAVEFORM_SURGE_GAP_MAX_MS);
    }
    s->surge_left_s -= tick_s;
    // Every gap and burst is at least 1.5 s and a tick at most 1 s: once at most.
    while (s->surge_left_s <= 0.0f) {
        s->surge_burst = !s->surge_burst;
        s->surge_left_s +=
            s->surge_burst
                ? draw_s(draw, WAVEFORM_SURGE_BURST_MIN_MS, WAVEFORM_SURGE_BURST_MAX_MS)
                : draw_s(draw, WAVEFORM_SURGE_GAP_MIN_MS, WAVEFORM_SURGE_GAP_MAX_MS);
    }
    return s->ramp * (s->surge_burst ? 1.0f : WAVEFORM_SURGE_HUM);
}

float waveform_step(
    waveform_state_t* state,
    waveform_kind_t kind,
    float tick_s,
    int ramp_time_s,
    waveform_draw_t draw
) {
    tick_s = waveform_tick_s(tick_s);

    // The ramp moves at the rate of the present ramp time, as Ramp/Stop's does.
    float ramp_s = waveform_ramp_s(ramp_time_s);
    state->ramp = ramp_s > 0.0f ? state->ramp + tick_s / ramp_s : 1.0f;
    if (!(state->ramp >= 0.0f)) state->ramp = 0.0f;
    if (state->ramp > 1.0f) state->ramp = 1.0f;

    switch (kind) {
    case WAVEFORM_TIDE: return tide(state, tick_s);
    case WAVEFORM_STAIRCASE: return staircase(state, tick_s);
    case WAVEFORM_HEARTBEAT: return heartbeat(state, tick_s);
    case WAVEFORM_SURGE: return surge(state, tick_s, draw);
    }
    return 0.0f;
}

float waveform_speed(uint8_t min_speed, uint8_t max_speed, float share) {
    // The config check keeps min <= max; past it, hold the maximum as Ramp/Stop does.
    if (max_speed <= min_speed) return (float)max_speed;
    if (!(share > 0.0f)) share = 0.0f;
    if (share > 1.0f) share = 1.0f;
    float speed = (float)min_speed + (float)(max_speed - min_speed) * share;
    return speed > (float)max_speed ? (float)max_speed : speed;
}
