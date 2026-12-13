#ifndef __system__plugin_config_remote_h
#define __system__plugin_config_remote_h

#ifdef __cplusplus
extern "C" {
#endif

#include "cJSON.h"
#include "mt_actions.h"
#include "util/plugin_config.h"
#include "util/transfer.h"
#include <stdbool.h>

/**
 * A plugin's settings read and changed over the WebSocket (pluginConfig and pluginConfigSet in
 * src/api/plugins.c). The web server task asks; the main task, which also runs the device's Plugin
 * Settings menu, reads or changes the settings (plugin_config_request), so the two never
 * change one plugin's settings at the same time. The menu's rules apply: the same types, the same
 * ranges (plugin_config_int_range), the same save (action_manager_save_plugin_config).
 */

// The longest setting name the reply names when a setting is refused.
#define PLUGIN_CONFIG_KEY_MAX 63

typedef struct {
    plugin_config_result_t result;
    char key[PLUGIN_CONFIG_KEY_MAX + 1]; // the setting refused, "" if none
    int lo, hi;                          // its range (PLUGIN_CONFIG_OUT_OF_RANGE)
    unsigned changed;                    // settings whose value changed (pluginConfigSet)
} plugin_config_report_t;

typedef struct {
    bool set;                                // pluginConfigSet; otherwise pluginConfig
    char name[TRANSFER_PLUGIN_NAME_MAX + 1]; // the plugin's "name" (exact)
    cJSON* values;                           // set: the new values, owned by the job
    cJSON* reply;                            // get: built by the main task, owned by the job
    plugin_config_report_t report;
} plugin_config_job_t;

/** Frees a job and what it owns. NULL is allowed. */
void plugin_config_job_free(plugin_config_job_t* job);

/**
 * Main task, with the plugin's lock held (system/plugin_lock.h). Adds each setting of `plugin` to
 * the array `settings`: key, label, type, value, default, and description, min, max (the range
 * plugin_config_int_range gives) or maxLength where they apply. False if memory ran out (the array
 * may then hold some).
 */
bool plugin_config_describe(mta_plugin_t* plugin, cJSON* settings);

/**
 * Main task, with the plugin's lock held. Checks every member of `values` against the settings of
 * `plugin` and counts those that would change (report->changed). Changes nothing. report->result
 * is PLUGIN_CONFIG_OK or why the request is refused, with report->key the first setting refused.
 */
void plugin_config_check(
    mta_plugin_t* plugin, const cJSON* values, bool locked, plugin_config_report_t* report
);

/**
 * Main task: pluginConfigSet and the device's Plugin Settings menu. Takes the plugin's lock (the
 * one its handlers run under, so a handler never sees a setting half changed), checks `values`
 * (plugin_config_check), sets those that change and gives the lock back, then queues the save
 * (action_manager_save_plugin_config_text). All or nothing: if a value does not take (memory) or
 * the save cannot be queued, the settings tree from before is put back whole (no memory needed)
 * and report->result says why. PLUGIN_CONFIG_BUSY if a handler of the plugin held its lock for
 * longer than 100 ms: nothing was changed.
 *
 * Turning off ("enabled" true to false) the plugin that has the motor (request_motor_control)
 * then stops the motor as the WebSocket "stop" does (orgasm_control_stop;
 * plugin_config_off_stops_motor). Turning off a plugin whose lock_controls was the last to lock
 * the controls unlocks them (control_lock_release_if_owner); a setLock lock stays.
 *
 * @param locked  the controls are locked (plugin_config_lock_allows)
 * @param need_sd refuse a change with no SD card (PLUGIN_CONFIG_NO_SD)
 */
void plugin_config_change(
    mta_plugin_t* plugin, const cJSON* values, bool locked, bool need_sd,
    plugin_config_report_t* report
);

/**
 * Main task: one setting's value, read under the plugin's lock. A text's value is not kept
 * (string_value NULL): the tree it lives in may be replaced once the lock is given back. False if
 * there is no such setting or the lock was not free within 100 ms.
 */
bool plugin_config_read_value(mta_plugin_t* plugin, const char* key, mta_config_value_t* out);

/**
 * Main task: mta_plugin_iterate_config_fields under the plugin's lock (the iterator must not keep
 * the texts it is given, nor take a lock). False if the lock was not free within 100 ms.
 */
bool plugin_config_iterate(
    mta_plugin_t* plugin, mta_config_field_iterator_t iterator, void* user_data
);

/**
 * Web server task: has the main task read or change the settings of plugin job->name, and waits
 * for that (normally one pass of the main loop). A request the main task has not taken within
 * 500 ms is withdrawn and never carried out (PLUGIN_CONFIG_BUSY); one it has taken but not
 * finished within 500 ms more is left to it (PLUGIN_CONFIG_TIMEOUT). 1 s at most in all, as a
 * WebSocket "stop" queued behind it waits that long. Never call it from the main task.
 *
 * @param job    heap; taken over: freed here, or by the main task if this stops waiting first
 * @param report what happened
 * @param reply  pluginConfig: the reply's members (the caller owns them), otherwise NULL
 */
void plugin_config_request(plugin_config_job_t* job, plugin_config_report_t* report, cJSON** reply);

/** Main loop (action_manager_poll): carries out a request that is waiting. */
void plugin_config_poll(void);

#ifdef __cplusplus
}
#endif

#endif
