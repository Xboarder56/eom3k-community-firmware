#ifndef __util__double_stop_h
#define __util__double_stop_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * STOP pressed twice, quickly: the second press also ends an automatic recording (ui_stop_button in
 * src/ui/ui.c). This only looks at presses that have done their stop already; nothing waits for it.
 *
 * The HAL reads the buttons once a pass of the main loop and does not filter a bouncing contact: a DOWN
 * may follow the release of a long push at once. So a press counts only if the button was up for
 * DOUBLE_STOP_UP_MS before it. One that does not count changes nothing here.
 *
 * Main task; header only, so the native tests use it as it is (test_double_stop.c).
 */

// From the first press going down to the second. Two quick presses are 0.2 to 0.5 s apart; a full second
// also takes a first one that was held a little, as one in a hurry is. Pressing STOP again later, to be
// sure, ends no recording.
#define DOUBLE_STOP_WINDOW_MS 1000u
// Contacts settle within a few ms, but that is seen only from one pass to the next (10 to 40 ms). A finger
// that lets go and presses again takes longer.
#define DOUBLE_STOP_UP_MS 60u

typedef struct {
    bool first;         // there was a first press, at first_ms
    uint32_t first_ms;  // when it went down
    uint32_t down_ms;   // when the button was last seen down
} double_stop_t;

/**
 * STOP goes down. now_ms may wrap.
 * @return true for the second press of two. The next press is then a first one again.
 */
static inline bool double_stop_down(double_stop_t* d, uint32_t now_ms) {
    bool bounce = d->first && now_ms - d->down_ms < DOUBLE_STOP_UP_MS;
    bool second = d->first && !bounce && now_ms - d->first_ms <= DOUBLE_STOP_WINDOW_MS;
    d->down_ms = now_ms;
    if (bounce) return false;
    d->first = !second;
    d->first_ms = now_ms;
    return second;
}

/** Every pass, after the button events. down: the button is down now. */
static inline void double_stop_tick(double_stop_t* d, bool down, uint32_t now_ms) {
    if (down) {
        d->down_ms = now_ms;
    } else if (now_ms - d->down_ms >= DOUBLE_STOP_UP_MS && now_ms - d->first_ms > DOUBLE_STOP_WINDOW_MS) {
        d->first = false; // over: must not count again when the clock has gone round
    }
}

#ifdef __cplusplus
}
#endif

#endif
