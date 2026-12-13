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
 * Main task. Adds each setting of `plugin` to the array `settings`: key, label, type, value,
 * default, and description, min, max (the range plugin_config_int_range gives) or maxLength where
 * they apply. False if memory ran out (the array may then hold some).
 */
bool plugin_config_describe(mta_plugin_t* plugin, cJSON* settings);

/**
 * Main task. Checks every member of `values` against the settings of `plugin` and counts those
 * that would change (report->changed). Changes nothing. report->result is PLUGIN_CONFIG_OK or why
 * the request is refused, with report->key the first setting refused.
 */
void plugin_config_check(
    mta_plugin_t* plugin, const cJSON* values, bool locked, plugin_config_report_t* report
);

/**
 * Main task, after plugin_config_check passed. Sets the values that change and queues the save
 * (action_manager_save_plugin_config). If a value does not take (memory) or the save cannot be
 * queued, the settings are put back as they were and report->result says why.
 */
void plugin_config_apply(mta_plugin_t* plugin, const cJSON* values, plugin_config_report_t* report);

/**
 * Web server task: has the main task read or change the settings of plugin job->name, and waits
 * for that (normally one pass of the main loop). A request the main task has not taken within 2 s
 * is withdrawn and never carried out (PLUGIN_CONFIG_BUSY); one it has taken but not finished
 * within 2 s more is left to it (PLUGIN_CONFIG_TIMEOUT). Never call it from the main task.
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
