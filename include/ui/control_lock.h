#ifndef __ui__control_lock_h
#define __ui__control_lock_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * @brief General-purpose input lock: while engaged, all button/encoder input
 * is suppressed at the UI dispatch layer (see ui.c's handle_button/handle_encoder).
 */

void control_lock_init(void);
/** Locks with no owner (setLock): control_lock_release_if_owner() never releases it. */
void control_lock_engage(const char* reason);
/**
 * Locks for the plugin `owner` (lock_controls). The last engager wins: a later engage, with or
 * without an owner, replaces the owner.
 */
void control_lock_engage_owned(const char* reason, const char* owner);
/** Unlocks, whoever locked (unlock_controls, setLock, the escape hatch); forgets the owner. */
void control_lock_release(void);
/**
 * Unlocks only if the plugin `owner` was the last to engage the lock (a plugin turned off,
 * plugin_config_change()). Returns whether it unlocked; reported as any unlock (lock_changed).
 */
bool control_lock_release_if_owner(const char* owner);
bool control_lock_is_locked(void);
const char* control_lock_get_reason(void);

/**
 * @brief Poll for the BACK+OK escape-hatch hold combo.
 *
 * Must be called unconditionally on every UI tick (locked or not) so the
 * escape hatch itself can never be locked out.
 */
void control_lock_tick(void);

#ifdef __cplusplus
}
#endif

#endif
