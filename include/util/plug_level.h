#ifndef __util__plug_level_h
#define __util__plug_level_h

#include <stdbool.h>
#include <stdint.h>

/**
 * How far the plug symbol of the main screen is squeezed, 0 (at rest) to PLUG_LEVELS (it bursts).
 *
 * It counts from the resting pressure and not from zero: an inflated plug rests at 70 to 80 % of the sensor's
 * range, and a squeeze adds 3 to 10 %. Counted from zero, the symbol stood still for whole sessions.
 *
 * Rest is the lowest pressure of the last PLUG_REST_S seconds: it follows a slow drift, a plug that lets air out
 * at once, and one that was pumped up after that time. The full scale is the hardest squeeze of the last minutes,
 * within limits, so that soft and strong muscles both use all of the pictures.
 *
 * For the eyes only: nothing that controls the motor reads it.
 */

#define PLUG_LEVELS 16
#define PLUG_REST_S 10
#define PLUG_LEARN_MS 2000    // so long after a start the symbol is calm and the pressure of the moment is the rest
#define PLUG_RANGE 4095       // the sensor's range
#define PLUG_FULL 4092        // the reading stands at the end of the range: whatever the rest is, this is the burst
#define PLUG_DEAD 33          // 0.8 %: less than this is noise and breathing
#define PLUG_SCALE_MIN 328    // 8 %: the smallest full scale
#define PLUG_SCALE_MAX 1024   // 25 %: the largest, for the pump's strokes are no squeezes
#define PLUG_SCALE_FADE_S 45  // how fast the full scale goes back to the smallest one

typedef struct {
    bool on;
    uint16_t low[PLUG_REST_S]; // the lowest of each second
    uint32_t second;           // the newest of them
    float scale;
    uint32_t ms, since_ms;
    uint8_t level;
} plug_level_t;

/** pressure: 0 to PLUG_RANGE, below 0 without a reading: a sensor fault, or none yet (level 0, and it starts anew). */
static inline uint8_t plug_level_update(plug_level_t* p, int pressure, uint32_t now_ms) {
    if (pressure < 0) {
        *p = (plug_level_t){ 0 };
        return 0;
    }
    const uint32_t second = now_ms / 1000;
    // Not drawn for that long (another page, a dark screen), or the clock ran over: what it knew is too old.
    if (!p->on || second - p->second >= PLUG_REST_S) {
        *p = (plug_level_t){ .on = true, .second = second, .scale = PLUG_SCALE_MIN, .ms = now_ms, .since_ms = now_ms };
    }
    if (now_ms - p->since_ms < PLUG_LEARN_MS) {
        for (int i = 0; i < PLUG_REST_S; i++) p->low[i] = (uint16_t)pressure;
        p->second = second;
        p->ms = now_ms;
        return 0;
    }
    while (p->second != second) p->low[++p->second % PLUG_REST_S] = (uint16_t)pressure;
    uint16_t* low = &p->low[second % PLUG_REST_S];
    if (pressure < *low) *low = (uint16_t)pressure;

    int rest = pressure;
    for (int i = 0; i < PLUG_REST_S; i++) {
        if (p->low[i] < rest) rest = p->low[i];
    }
    const int rise = pressure - rest;

    const float gone = (float)(now_ms - p->ms) / (1000.0f * PLUG_SCALE_FADE_S);
    p->ms = now_ms;
    p->scale -= (p->scale - PLUG_SCALE_MIN) * (gone < 1.0f ? gone : 1.0f);
    if (rise > p->scale) p->scale = rise < PLUG_SCALE_MAX ? (float)rise : (float)PLUG_SCALE_MAX;

    float at = (float)(rise - PLUG_DEAD) * PLUG_LEVELS / (p->scale - PLUG_DEAD);
    if (pressure >= PLUG_FULL || at > PLUG_LEVELS) at = PLUG_LEVELS;
    // Up at once; down only when it is clearly lower, so that it does not flicker between two pictures.
    if (at >= p->level + 1) p->level = (uint8_t)at;
    else if (at < p->level - 0.7f) p->level = at > 0 ? (uint8_t)at : 0;
    return p->level;
}

#endif
