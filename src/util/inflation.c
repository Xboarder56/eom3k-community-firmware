#include "util/inflation.h"

#include <math.h>

uint8_t inflation_percent(uint16_t pressure) {
    if (pressure >= 4095) return 100;
    return (uint8_t)(((uint32_t)pressure * 100u + 2047u) / 4095u);
}

inflation_status_t inflation_status(int percent, int target, bool resting) {
    if (target <= 0) return INFLATION_OFF;
    if (!resting || percent < 0) return INFLATION_MOTOR;
    int diff = percent - target;
    if (diff < -INFLATION_TOLERANCE) return INFLATION_LOW;
    if (diff > INFLATION_TOLERANCE) return INFLATION_HIGH;
    return INFLATION_OK;
}

const char* inflation_status_name(inflation_status_t status) {
    switch (status) {
    case INFLATION_OK: return "ok";
    case INFLATION_LOW: return "low";
    case INFLATION_HIGH: return "high";
    case INFLATION_MOTOR: return "motor";
    case INFLATION_OFF:
    default: return "off";
    }
}

void inflation_update(inflation_t* s, uint32_t now_ms, uint16_t pressure, bool motor_on) {
    uint32_t dt = s->started ? now_ms - s->last_ms : 0;
    s->last_ms = now_ms;
    if (!s->started) {
        s->started = true;
        s->still_since_ms = now_ms;
    }
    if (motor_on) {
        s->resting = false;
        s->still_since_ms = now_ms;
        return;
    }
    if (now_ms - s->still_since_ms < INFLATION_SETTLE_MS) {
        s->resting = false;
        return;
    }
    if (!s->resting || !s->have) {
        // A new rest: start from the reading, not from the last rest (the plug may have been
        // pumped meanwhile).
        s->level = (float)pressure;
        s->have = true;
    } else {
        float alpha = 1.0f - expf(-(float)dt / (float)INFLATION_TAU_MS);
        s->level += alpha * ((float)pressure - s->level);
    }
    s->resting = true;
}

int inflation_get_percent(const inflation_t* s) {
    if (!s->have) return -1;
    float level = s->level;
    if (level < 0.0f) level = 0.0f;
    if (level > 4095.0f) level = 4095.0f;
    return inflation_percent((uint16_t)(level + 0.5f));
}

inflation_status_t inflation_get_status(const inflation_t* s, int target) {
    return inflation_status(inflation_get_percent(s), target, s->resting);
}
