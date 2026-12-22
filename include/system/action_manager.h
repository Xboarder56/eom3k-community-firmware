#ifndef __system__action_manager_c
#define __system__action_manager_c

#ifdef __cplusplus
extern "C" {
#endif

#include "mt_actions.h"
#include "util/plugin_about.h"
#include "util/plugin_live.h"
#include <stdbool.h>
#include <stddef.h>

void action_manager_init(void);
void action_manager_load_plugin(const char* filename);
void action_manager_load_all_plugins(void);
void action_manager_dispatch_event(const char* event, int val);

size_t action_manager_get_plugin_count(void);
mta_plugin_t* action_manager_get_plugin(size_t index);
/**
 * @brief The version of a loaded plugin and the number of its warning, from its file; both "" for a
 * file the loader had to read whole. Never NULL. Valid as long as the plugin is (see
 * action_manager_read_begin).
 */
const plugin_about_t* action_manager_get_plugin_about(const mta_plugin_t* plugin);

/**
 * @brief Notes that the file of loaded plugin `name` (ignoring case) was turned off (pluginRemove),
 * or is back (installed again). It runs on either way; an updater must leave a removed one alone.
 * Does nothing if no such plugin is loaded. Within a read section, or on the main task.
 */
void action_manager_note_removed(const char* name, bool removed);
bool action_manager_plugin_removed(const mta_plugin_t* plugin);
mta_plugin_t* action_manager_find_plugin(const char* name);
/**
 * @brief The file a loaded plugin came from, e.g. "/sdcard/plugins/foo/plugin.json".
 *
 * The name is compared ignoring case, as FAT compares file names: "Foo" finds plugin "foo".
 *
 * @return NULL if no plugin of that name is loaded. Valid until the plugin is replaced
 * (action_manager_live_load): on a task other than the main task, use it between
 * action_manager_read_begin() and _end().
 */
const char* action_manager_get_plugin_path(const char* name);

/**
 * Plugin `name` (ignoring case, as action_manager_get_plugin_path) is going: if it holds the
 * controls lock (lock_controls, the last to lock them), unlocks. A lock someone else engaged
 * stays. Returns whether it unlocked. Any task.
 */
bool action_manager_release_lock_of(const char* name);

/**
 * Plugin `name` (as above) is going: if it has the motor, or pulses it, the motor stops as when the
 * plugin is turned off (plugin_config_off_stops_motor): as by the WebSocket "stop", reported as a
 * user's.
 * Returns whether it did. Any task.
 */
bool action_manager_stop_motor_of(const char* name);

/**
 * @brief The plugin file the start-up guard did not load at this boot, because the last boot
 * ended while loading it (e.g. "/sdcard/plugins/foo/plugin.json").
 *
 * @param reason     "crash" (panic or watchdog) or "powerOff" (switched off twice while loading)
 * @param turned_off true if it was renamed to .off; false if the rename failed: it is then
 *                   skipped, and the rename tried again, at every start until it works
 * @return NULL if none.
 */
const char* action_manager_get_skipped_plugin(const char** reason, bool* turned_off);

/**
 * @brief Around every walk of the loaded plugins, and every use of a plugin pointer got from
 * here, on a task other than the main task. A plugin replaced by action_manager_live_load() is
 * freed only once no task is between the two. They nest; they never wait.
 */
void action_manager_read_begin(void);
void action_manager_read_end(void);

/**
 * @brief Loads a plugin that pluginInstall has put on the card, without a restart: added, or
 * replacing the running plugin of that name once the new one has loaded (one that does not load
 * leaves the old one running). The main task loads it (action_manager_poll); this waits for that,
 * so call it from the web server task, never from the main task.
 *
 * Refused, and left for the next restart, when the free heap is below the floor
 * (util/plugin_live.h), a session or a firmware update started meanwhile, or the running plugin
 * cannot be unloaded now (it drives a connected device, or it has locked the controls).
 *
 * @param job    the file, and what to call once the load has ended (job->announce)
 * @param report what happened
 */
void action_manager_live_load(const plugin_live_job_t* job, plugin_live_report_t* report);

/**
 * @brief The load itself, for the main task when it has put the file there: with the motor off and
 * nothing running, that is in update mode (menus/plugin_update_menu.c). Refused as above if memory is
 * short or the running plugin is in use; job->announce is not called.
 */
void action_manager_load_here(const plugin_live_job_t* job, plugin_live_report_t* report);

/** @brief A live load is under way: the plugin files must not be changed. */
bool action_manager_live_busy(void);

/** @brief Main loop: runs a live load that was asked for, and frees a replaced plugin. */
void action_manager_poll(void);

/**
 * @brief Invoke one event on one loaded feature plugin, with that plugin's own scope.
 *
 * @return -2 if the plugin is not loaded (or is a ble_driver plugin, whose events go to driver
 * instances), otherwise the mt-actions result (-1 when the plugin has no handler for the event).
 */
int action_manager_invoke_plugin_event(mta_plugin_t* plugin, const char* event, int arg);

/**
 * @brief Save plugin config to disk
 *
 * The save handler of mt-actions (mta_set_config_save_handler: a plugin saving its settings) and
 * of the plugin settings menu.
 *
 * Serializes plugin config on the calling task and queues it to be written to
 * /plugincfg/<name>.json by the SD writer's task (system/sd_writer.h), so the control loop does
 * not wait for the card. A failed write is shown as "Save failed" afterwards.
 *
 * @param plugin Plugin instance
 * @param user_data Opaque pointer that can be assigned during the callback registration.
 * @return true if queued, false if it could not be (no memory, the queue is full)
 */
bool action_manager_save_plugin_config(mta_plugin_t* plugin, void* user_data);

/**
 * As action_manager_save_plugin_config, for settings serialized already (cJSON_PrintUnformatted
 * of the plugin's settings): queues `json_str` to be written to /plugincfg/<name>.json. For a
 * caller that serialized them under the plugin's lock (system/plugin_lock.h).
 *
 * @return true if queued, false if it could not be (no memory, the queue is full)
 */
bool action_manager_save_plugin_config_text(mta_plugin_t* plugin, const char* json_str);

#ifdef __cplusplus
}
#endif

#endif
