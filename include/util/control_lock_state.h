#ifndef __util__control_lock_state_h
#define __util__control_lock_state_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
    // Goes up on every change (each engage, each release that unlocked): a report of the state
    // (lock_changed) can tell whether it is still the latest.
    uint32_t seq;
} control_lock_state_t;

/** What is reported of the state: copied under the caller's lock, reported outside it. */
typedef struct {
    bool locked;
    char reason[CONTROL_LOCK_REASON_MAX];
    uint32_t seq;
} control_lock_snapshot_t;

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

/** Whether the plugin `owner` holds the lock (was the last to engage it). Compared as above. */
bool control_lock_state_held_by(const control_lock_state_t* s, const char* owner);

void control_lock_state_snapshot(const control_lock_state_t* s, control_lock_snapshot_t* out);

/**
 * Reports `snap` with send(), then, as long as the state has changed since (seq_now() differs
 * from the reported seq), takes the state again with take() and reports that. Reports made from
 * several tasks can interleave: one task's report of an older state may go out after another's of
 * the newer. The task that made it then sees the change and reports again, so the last report
 * out always matches the state. seq_now() and take() read the state under the caller's lock;
 * send() runs outside it.
 */
void control_lock_publish(
    control_lock_snapshot_t* snap,
    uint32_t (*seq_now)(void* ctx),
    void (*take)(control_lock_snapshot_t* out, void* ctx),
    void (*send)(const control_lock_snapshot_t* snap, void* ctx),
    void* ctx
);

#ifdef __cplusplus
}
#endif

#endif
