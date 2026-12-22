#ifndef __util__motor_holders_h
#define __util__motor_holders_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

/**
 * Which plugins have had the motor (2.1.3), to tell one that lost it from one that never asked.
 * set_motor_speed of a plugin without the motor raises an error, which puts a message on the
 * screen, and a message takes the next button press. A plugin that has lost the motor may go on
 * calling it on every "tick": it gets the error once, then none until it has set a speed as the
 * holder again. (Not until it has taken the motor again: two plugins that keep taking it from each
 * other would then get one each time.)
 *
 * A holder is an address that is only compared: a toy's connection for a driver plugin, else the
 * plugin. Header only, no device dependencies; the caller locks.
 */
#define MOTOR_HOLDERS_MAX 8

typedef struct {
    struct {
        const void* holder; // NULL: free
        bool told;          // it has had its error
    } had[MOTOR_HOLDERS_MAX];
    size_t next; // the entry given away when all are in use
} motor_holders_t;

/** `holder` has taken the motor. */
static inline void motor_holders_took(motor_holders_t* m, const void* holder) {
    if (holder == NULL) return;
    size_t slot = MOTOR_HOLDERS_MAX;
    for (size_t i = 0; i < MOTOR_HOLDERS_MAX; i++) {
        if (m->had[i].holder == holder) return;
        if (m->had[i].holder == NULL && slot == MOTOR_HOLDERS_MAX) slot = i;
    }
    if (slot == MOTOR_HOLDERS_MAX) {
        slot = m->next;
        m->next = (m->next + 1) % MOTOR_HOLDERS_MAX;
    }
    m->had[slot].holder = holder;
    m->had[slot].told = false;
}

/** `holder` has set a speed: should it lose the motor, it gets an error again. */
static inline void motor_holders_drove(motor_holders_t* m, const void* holder) {
    for (size_t i = 0; i < MOTOR_HOLDERS_MAX; i++) {
        if (m->had[i].holder == holder) m->had[i].told = false;
    }
}

/** `caller` does not have the motor and set a speed. @return true if it gets the error. */
static inline bool motor_holders_refuse(motor_holders_t* m, const void* caller) {
    for (size_t i = 0; caller != NULL && i < MOTOR_HOLDERS_MAX; i++) {
        if (m->had[i].holder != caller) continue;
        bool first = !m->had[i].told;
        m->had[i].told = true;
        return first;
    }
    return true; // it never had the motor: an error every time, as always
}

/** `holder` is gone; its address may be used again for another. */
static inline void motor_holders_gone(motor_holders_t* m, const void* holder) {
    for (size_t i = 0; i < MOTOR_HOLDERS_MAX; i++) {
        if (m->had[i].holder == holder) m->had[i].holder = NULL;
    }
}

#ifdef __cplusplus
}
#endif

#endif
