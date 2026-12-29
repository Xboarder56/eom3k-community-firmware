#ifndef __util__accessory_alive_h
#define __util__accessory_alive_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Signs of life to a wired accessory that watches the cable. Header only, no device dependencies, so
 * the native tests use it as it is.
 *
 * On the cable an unplugged, crashed or unpowered EOM is only silence, and an accessory keeps its last
 * speed. One with ACCESSORY_WATCHES_LINK in the feature_flags of its ID block stops by itself: told
 * S900 "<ms>", it stops when it then hears nothing for that long while the cable drives it. The bit is
 * not one of Maus-Tec's. The Mercury 1000's community firmware has it; a stock one sends no ID block
 * and is never told anything new.
 */
#define ACCESSORY_WATCHES_LINK (1u << 16)
#define ACCESSORY_ALIVE_EVERY_MS 1000
#define ACCESSORY_ALIVE_MESSAGE "S900 \"5000\"\n"
// After such a stop it takes no speed from the cable until this has come. It goes out behind a stop in
// manual mode: a user's. An automatic session's stop at an edge must not let the next round start it.
#define ACCESSORY_RELEASE_MESSAGE "S900 \"0\"\n"
// A transfer that takes this long: the bus hangs. Every try would hold up the control step.
#define ACCESSORY_ALIVE_SLOW_MS 200
#define ACCESSORY_ALIVE_PAUSE_MS 10000

typedef struct {
    bool said;
    uint32_t said_ms, wait_ms;
} accessory_alive_t;

/** Is one due now? At the start of a speed above 0, then once a second. None at speed 0. */
static inline bool accessory_alive_due(accessory_alive_t* a, uint8_t speed, uint32_t now_ms) {
    if (speed == 0) {
        a->said = false;
        return false;
    }
    if (a->said && now_ms - a->said_ms < a->wait_ms) return false;
    a->said = true;
    a->said_ms = now_ms;
    a->wait_ms = ACCESSORY_ALIVE_EVERY_MS;
    return true;
}

/** How long it took to send. */
static inline void accessory_alive_took(accessory_alive_t* a, uint32_t ms) {
    if (ms >= ACCESSORY_ALIVE_SLOW_MS) a->wait_ms = ACCESSORY_ALIVE_PAUSE_MS;
}

#ifdef __cplusplus
}
#endif

#endif
