#ifndef __util__accessory_halt_h
#define __util__accessory_halt_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/**
 * Did every wired accessory get its halt before an update? (2.1.3) Header only, no device
 * dependencies, so the native tests use it as it is.
 *
 * An accessory that was unplugged never answers again. The first time it does not answer the halt
 * is refused, as it could still be running (a bad contact); if it does not answer the next one
 * either, it is taken as unplugged and holds nothing up. A speed above 0 sent since then
 * (accessory_halt_forget) starts this over.
 */
typedef enum {
    ACCESSORY_HALT_OK,
    ACCESSORY_HALT_NO_ANSWER, // at least one did not answer, for the first time
    ACCESSORY_HALT_FAILED,    // one that is there did not take it
} accessory_halt_t;

typedef struct {
    uint8_t no_answer[16]; // a bit for each 7-bit address on the port
} accessory_halt_state_t;

static inline accessory_halt_t
accessory_halt_note(accessory_halt_state_t* s, uint8_t address, bool sent, bool answers) {
    uint8_t* byte = &s->no_answer[(address & 0x7F) / 8];
    uint8_t bit = (uint8_t)(1u << (address % 8));
    if (answers) {
        *byte &= (uint8_t)~bit;
        return sent ? ACCESSORY_HALT_OK : ACCESSORY_HALT_FAILED;
    }
    if (*byte & bit) return ACCESSORY_HALT_OK;
    *byte |= bit;
    return ACCESSORY_HALT_NO_ANSWER;
}

static inline void accessory_halt_forget(accessory_halt_state_t* s) {
    memset(s, 0, sizeof(*s));
}

#ifdef __cplusplus
}
#endif

#endif
