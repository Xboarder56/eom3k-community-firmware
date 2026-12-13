#ifndef __system__plugin_lock_h
#define __system__plugin_lock_h

#ifdef __cplusplus
extern "C" {
#endif

#include "mt_actions.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * A plugin's own lock: the mutex mt-actions holds while one of the plugin's handlers runs (on the
 * main task, or on the plugin task for a ble_driver plugin's instances), and so while the plugin
 * reads or writes its settings (get_config, set_config). The main task takes it to read or change
 * those settings from outside the plugin (system/plugin_config_remote.h), so a handler never sees
 * a setting half changed or a settings tree being freed.
 *
 * Hold it only around work on the settings tree: no event, no stop, no save, no other lock while
 * it is held. A handler raised on a task that holds it is queued, not run.
 */

/**
 * Takes the lock, waiting at most `wait_ms`. False if it is not free by then, or if this task
 * holds it already (from inside one of the plugin's own handlers: the mutex is not recursive).
 */
bool plugin_lock_take(mta_plugin_t* plugin, uint32_t wait_ms);

/** Gives back the lock taken with plugin_lock_take. */
void plugin_lock_give(mta_plugin_t* plugin);

#ifdef __cplusplus
}
#endif

#endif
