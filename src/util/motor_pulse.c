#include "util/motor_pulse.h"

static int held(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

void motor_pulse_set(motor_pulse_t* p, int bpm, int duty) {
    p->bpm = (uint16_t)held(bpm, MOTOR_PULSE_BPM_MIN, MOTOR_PULSE_BPM_MAX);
    p->duty = (uint8_t)held(duty, MOTOR_PULSE_DUTY_MIN, MOTOR_PULSE_DUTY_MAX);
}

void motor_pulse_end(motor_pulse_t* p) {
    p->bpm = 0;
    p->duty = 0;
}

static void take_rhythm(motor_pulse_t* p) {
    uint32_t beat = 60000000u / p->bpm;
    p->on_us = beat * p->duty / 100;
    p->off_us = beat - p->on_us;
}

// The output goes on now, for a beat that was due at `due_us`.
static void begin_beat(motor_pulse_t* p, int64_t now_us, int64_t due_us) {
    p->beat_us = now_us - due_us > MOTOR_PULSE_SLACK_US ? now_us : due_us;
    p->edge_us = now_us;
    take_rhythm(p);
    p->phase = MOTOR_PULSE_BEAT;
}

// The output goes off now. All that this beat is late, from its start and at its end, comes off the
// break, or moves the schedule if it is more than the slack.
static void begin_break(motor_pulse_t* p, int64_t now_us) {
    int64_t late = now_us - (p->beat_us + p->on_us);
    if (late > MOTOR_PULSE_SLACK_US) p->beat_us += late;
    p->edge_us = now_us;
    p->phase = MOTOR_PULSE_BREAK;
}

int64_t motor_pulse_due(const motor_pulse_t* p) {
    switch (p->phase) {
    case MOTOR_PULSE_BEAT: return p->bpm != 0 ? p->edge_us + p->on_us : INT64_MAX;
    case MOTOR_PULSE_BREAK:
        // Ended by its plugin in a break: the motor goes on, after the shortest time off.
        return p->bpm != 0 ? p->beat_us + p->on_us + p->off_us
                           : p->edge_us + MOTOR_PULSE_SHORTEST_US;
    default: return INT64_MAX;
    }
}

bool motor_pulse_update(motor_pulse_t* p, int64_t now_us, bool runs) {
    if (!runs) {
        if (p->phase == MOTOR_PULSE_BEAT || p->phase == MOTOR_PULSE_STEADY) p->edge_us = now_us;
        p->phase = MOTOR_PULSE_STILL;
        return false;
    }
    switch (p->phase) {
    case MOTOR_PULSE_STILL:
    default:
        if (p->bpm == 0) {
            p->phase = MOTOR_PULSE_STEADY;
        } else {
            // As a break that is over once the shortest time off is.
            p->on_us = 0;
            p->off_us = MOTOR_PULSE_SHORTEST_US;
            p->beat_us = p->edge_us;
            p->phase = MOTOR_PULSE_BREAK;
            if (now_us >= motor_pulse_due(p)) begin_beat(p, now_us, now_us);
        }
        break;

    case MOTOR_PULSE_STEADY:
        if (p->bpm != 0) {
            take_rhythm(p);
            p->beat_us = now_us - p->on_us; // as if a beat's time on had just ended
            begin_break(p, now_us);
        }
        break;

    case MOTOR_PULSE_BEAT:
        if (p->bpm == 0) {
            p->phase = MOTOR_PULSE_STEADY;
        } else if (now_us >= motor_pulse_due(p)) {
            begin_break(p, now_us);
        }
        break;

    case MOTOR_PULSE_BREAK:
        if (now_us < motor_pulse_due(p)) break;
        if (p->bpm == 0) {
            p->phase = MOTOR_PULSE_STEADY;
        } else {
            begin_beat(p, now_us, motor_pulse_due(p));
        }
        break;
    }
    return p->phase == MOTOR_PULSE_BEAT || p->phase == MOTOR_PULSE_STEADY;
}

uint8_t motor_pulse_average(uint8_t speed, uint8_t duty) {
    if (speed == 0) return 0;
    uint8_t average = (uint8_t)(((unsigned)speed * duty + 50) / 100);
    return average == 0 ? 1 : average;
}
