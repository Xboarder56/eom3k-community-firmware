#ifndef __util__control_lock_state_h
#define __util__control_lock_state_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * The control lock's state (ui/control_lock.h) as plain data, so the native tests can run it
 * (test_control_lock_state.c). The caller serialises access (control_lock.c: a critical section).
 */

#define CONTROL_LOCK_REASON_MAX 64
// Who engaged the lock: a plugin's name, cut to this many bytes (with the end) on both sides of
// the comparison; "" when it was not a plugin (setLock).
#define CONTROL_LOCK_OWNER_MAX 33

typedef struct {
    bool locked;
    char reason[CONTROL_LOCK_REASON_MAX];
    char owner[CONTROL_LOCK_OWNER_MAX];
} control_lock_state_t;

void control_lock_state_init(control_lock_state_t* s);

/** Locks, or relocks: the last engager wins. owner NULL or "": not a plugin. */
void control_lock_state_engage(control_lock_state_t* s, const char* reason, const char* owner);

/** Unlocks and forgets the owner. Returns whether it was locked. */
bool control_lock_state_release(control_lock_state_t* s);

/**
 * Unlocks only if the plugin `owner` engaged the lock (the last engager). A lock with no owner
 * (setLock) is never released here; nor is anything for a NULL or "" owner. Returns whether it
 * unlocked.
 */
bool control_lock_state_release_if_owner(control_lock_state_t* s, const char* owner);

#ifdef __cplusplus
}
#endif

#endif
