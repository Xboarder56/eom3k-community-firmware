/**
 * A plugin's settings over the WebSocket, the main task's side (system/plugin_config_remote.h).
 */
#include "system/plugin_config_remote.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mt_actions_internal.h"
#include "orgasm_control.h"
#include "system/action_manager.h"
#include "system/plugin_lock.h"
#include "ui/control_lock.h"
#include "update_mode.h"
#include "util/name_cut.h"
#include "util/plugin_title.h"
#include "util/plugin_live.h"
#include <stdlib.h>
#include <string.h>

static const char* TAG = "plugin_config";

void plugin_config_job_free(plugin_config_job_t* job) {
    if (job == NULL) return;
    cJSON_Delete(job->values);
    cJSON_Delete(job->reply);
    free(job);
}

static const char* type_name(mta_config_type_t type) {
    switch (type) {
    case MTA_CONFIG_TYPE_BOOL: return "bool";
    case MTA_CONFIG_TYPE_INT: return "int";
    case MTA_CONFIG_TYPE_STRING: return "string";
    }
    return "?";
}

static void int_range(const mta_config_field_info_t* f, int* lo, int* hi) {
    plugin_config_int_range(
        f->has_min, f->min, f->has_max, f->max, f->default_value.value.int_value,
        f->current_value.value.int_value, lo, hi
    );
}

static bool add_value(cJSON* to, const char* name, const mta_config_value_t* v) {
    switch (v->type) {
    case MTA_CONFIG_TYPE_BOOL: return cJSON_AddBoolToObject(to, name, v->value.bool_value) != NULL;
    case MTA_CONFIG_TYPE_INT:
        return cJSON_AddNumberToObject(to, name, (double)v->value.int_value) != NULL;
    case MTA_CONFIG_TYPE_STRING:
        return cJSON_AddStringToObject(
                   to, name, v->value.string_value != NULL ? v->value.string_value : ""
               ) != NULL;
    }
    return false;
}

typedef struct {
    cJSON* settings;
    bool ok;
} describe_ctx_t;

static void describe_field(const mta_config_field_info_t* f, void* arg) {
    describe_ctx_t* ctx = (describe_ctx_t*)arg;
    if (!ctx->ok) return;

    cJSON* item = cJSON_CreateObject();
    if (item == NULL || !cJSON_AddItemToArray(ctx->settings, item)) {
        cJSON_Delete(item);
        ctx->ok = false;
        return;
    }
    bool ok = cJSON_AddStringToObject(item, "key", f->field_name) != NULL &&
              cJSON_AddStringToObject(item, "label", f->label ? f->label : f->field_name) &&
              cJSON_AddStringToObject(item, "type", type_name(f->type)) &&
              add_value(item, "value", &f->current_value) &&
              add_value(item, "default", &f->default_value);
    if (ok && f->description != NULL) {
        ok = cJSON_AddStringToObject(item, "description", f->description) != NULL;
    }
    if (ok && f->type == MTA_CONFIG_TYPE_INT) {
        // As the menu's number field: an undeclared end stays open (and is left out).
        int lo, hi;
        int_range(f, &lo, &hi);
        if (f->has_min) ok = cJSON_AddNumberToObject(item, "min", lo) != NULL;
        if (ok && f->has_max) ok = cJSON_AddNumberToObject(item, "max", hi) != NULL;
    }
    if (ok && f->type == MTA_CONFIG_TYPE_STRING) {
        ok = cJSON_AddNumberToObject(item, "maxLength", PLUGIN_CONFIG_TEXT_MAX) != NULL;
    }
    if (!ok) ctx->ok = false;
}

bool plugin_config_describe(mta_plugin_t* plugin, cJSON* settings) {
    describe_ctx_t ctx = { .settings = settings, .ok = true };
    mta_plugin_iterate_config_fields(plugin, describe_field, &ctx);
    return ctx.ok;
}

// ---- Checking a request ----

typedef struct {
    const char* key;
    mta_config_field_info_t info;
    bool found;
} find_ctx_t;

static void find_field(const mta_config_field_info_t* f, void* arg) {
    find_ctx_t* ctx = (find_ctx_t*)arg;
    // The exact name: the settings file and the plugin's get_config would ignore case, but a
    // second spelling of one setting would then be saved next to the first.
    if (ctx->found || strcmp(f->field_name, ctx->key) != 0) return;
    ctx->info = *f;
    ctx->found = true;
}

static plugin_config_result_t refuse(
    plugin_config_report_t* report, plugin_config_result_t result, const char* key
) {
    report->result = result;
    strncpy(report->key, key != NULL ? key : "", sizeof(report->key) - 1);
    report->key[sizeof(report->key) - 1] = '\0';
    return result;
}

/** One member: is it acceptable, and would it change the setting? */
static plugin_config_result_t check_member(
    mta_plugin_t* plugin, const cJSON* member, bool locked, bool* changed,
    plugin_config_report_t* report
) {
    const char* key = member->string;
    find_ctx_t find = { .key = key, .found = false };
    mta_plugin_iterate_config_fields(plugin, find_field, &find);
    if (!find.found) return refuse(report, PLUGIN_CONFIG_UNKNOWN_KEY, key);

    const mta_config_field_info_t* f = &find.info;
    bool bool_value = false;

    switch (f->type) {
    case MTA_CONFIG_TYPE_BOOL:
        if (!cJSON_IsBool(member)) return refuse(report, PLUGIN_CONFIG_WRONG_TYPE, key);
        bool_value = cJSON_IsTrue(member) != 0;
        *changed = bool_value != f->current_value.value.bool_value;
        break;

    case MTA_CONFIG_TYPE_INT: {
        int value, lo, hi;
        if (!cJSON_IsNumber(member) || !plugin_config_whole(member->valuedouble, &value)) {
            return refuse(report, PLUGIN_CONFIG_WRONG_TYPE, key);
        }
        int_range(f, &lo, &hi);
        if (value < lo || value > hi) {
            report->lo = lo;
            report->hi = hi;
            return refuse(report, PLUGIN_CONFIG_OUT_OF_RANGE, key);
        }
        *changed = value != f->current_value.value.int_value;
        break;
    }

    case MTA_CONFIG_TYPE_STRING: {
        if (!cJSON_IsString(member) || member->valuestring == NULL) {
            return refuse(report, PLUGIN_CONFIG_WRONG_TYPE, key);
        }
        if (strlen(member->valuestring) > PLUGIN_CONFIG_TEXT_MAX) {
            return refuse(report, PLUGIN_CONFIG_TOO_LONG, key);
        }
        const char* cur = f->current_value.value.string_value;
        *changed = strcmp(member->valuestring, cur != NULL ? cur : "") != 0;
        break;
    }

    default: return refuse(report, PLUGIN_CONFIG_WRONG_TYPE, key);
    }

    if (locked &&
        !plugin_config_lock_allows(key, f->type == MTA_CONFIG_TYPE_BOOL, bool_value, *changed)) {
        return refuse(report, PLUGIN_CONFIG_LOCKED, key);
    }
    return PLUGIN_CONFIG_OK;
}

void plugin_config_check(
    mta_plugin_t* plugin, const cJSON* values, bool locked, plugin_config_report_t* report
) {
    report->result = PLUGIN_CONFIG_OK;
    report->key[0] = '\0';
    report->changed = 0;

    if (!mta_plugin_has_config_schema(plugin)) {
        refuse(report, PLUGIN_CONFIG_NO_SETTINGS, NULL);
        return;
    }

    for (const cJSON* member = values->child; member != NULL; member = member->next) {
        if (member->string == NULL) {
            refuse(report, PLUGIN_CONFIG_UNKNOWN_KEY, NULL);
            return;
        }
        // The same name twice: which one would win is not for the client to guess.
        for (const cJSON* before = values->child; before != member; before = before->next) {
            if (strcmp(before->string, member->string) == 0) {
                refuse(report, PLUGIN_CONFIG_DUPLICATE, member->string);
                return;
            }
        }
        bool changed = false;
        if (check_member(plugin, member, locked, &changed, report) != PLUGIN_CONFIG_OK) {
            report->changed = 0;
            return;
        }
        if (changed) report->changed++;
    }
}

// ---- Applying it ----

static bool to_value(const cJSON* member, mta_config_value_t* v) {
    if (cJSON_IsBool(member)) {
        v->type = MTA_CONFIG_TYPE_BOOL;
        v->value.bool_value = cJSON_IsTrue(member) != 0;
    } else if (cJSON_IsNumber(member)) {
        int whole;
        if (!plugin_config_whole(member->valuedouble, &whole)) return false;
        v->type = MTA_CONFIG_TYPE_INT;
        v->value.int_value = whole;
    } else if (cJSON_IsString(member) && member->valuestring != NULL) {
        v->type = MTA_CONFIG_TYPE_STRING;
        v->value.string_value = member->valuestring;
    } else {
        return false;
    }
    return true;
}

static bool same_value(const mta_config_value_t* a, const mta_config_value_t* b) {
    if (a->type != b->type) return false;
    switch (a->type) {
    case MTA_CONFIG_TYPE_BOOL: return a->value.bool_value == b->value.bool_value;
    case MTA_CONFIG_TYPE_INT: return a->value.int_value == b->value.int_value;
    case MTA_CONFIG_TYPE_STRING:
        return a->value.string_value != NULL && b->value.string_value != NULL &&
               strcmp(a->value.string_value, b->value.string_value) == 0;
    }
    return false;
}

// How long the main task waits for the plugin's lock (system/plugin_lock.h), held while one of
// the plugin's handlers runs: normally a few milliseconds; a handler that waits (delay(), a
// Bluetooth write) can hold it longer, and the request is then refused (busy) rather than holding
// up the main loop.
#define PLUGIN_LOCK_WAIT_MS 100
// To put the settings back after the save could not be queued (rare: the card writer full or out
// of memory). Longer, as the change is already in use; with PLUGIN_LOCK_WAIT_MS still within
// CONFIG_RUN_MS.
#define PLUGIN_RESTORE_WAIT_MS 300

static bool enabled_on(mta_plugin_t* plugin) {
    mta_config_value_t v;
    return mta_plugin_get_config_value(plugin, PLUGIN_CONFIG_ENABLED_KEY, &v) &&
           v.type == MTA_CONFIG_TYPE_BOOL && v.value.bool_value;
}

/** Under the plugin's lock: puts `config` in as the plugin's settings and returns the old ones. */
static cJSON* swap_config(mta_plugin_t* plugin, cJSON* config) {
    cJSON* old = plugin->config;
    plugin->config = config;
    return old;
}

/**
 * Under the plugin's lock: sets the members of `values` that change. False if one did not take
 * (memory), with report->result and report->key saying so; the settings are then half changed.
 */
static bool set_values(mta_plugin_t* plugin, const cJSON* values, plugin_config_report_t* report) {
    for (const cJSON* member = values->child; member != NULL; member = member->next) {
        mta_config_value_t v, now;
        if (!to_value(member, &v)) {
            refuse(report, PLUGIN_CONFIG_WRONG_TYPE, member->string);
            return false;
        }
        // Only what changes: an unchanged setting keeps its place in the file.
        if (mta_plugin_get_config_value(plugin, member->string, &now) && same_value(&now, &v)) {
            continue;
        }
        // mt-actions removes the old value before it adds the new one and does not say if the
        // add failed (memory): read it back.
        if (!mta_plugin_set_config_value(plugin, member->string, &v) ||
            !mta_plugin_get_config_value(plugin, member->string, &now) || !same_value(&now, &v)) {
            refuse(report, PLUGIN_CONFIG_NO_MEMORY, member->string);
            return false;
        }
    }
    return true;
}

/** Under the plugin's lock: the settings as the save writes them, NULL if memory ran out. */
static char* settings_text(mta_plugin_t* plugin) {
    cJSON* config = mta_plugin_serialize_config(plugin);
    char* text = config != NULL ? cJSON_PrintUnformatted(config) : NULL;
    cJSON_Delete(config);
    return text;
}

void plugin_config_change(
    mta_plugin_t* plugin, const cJSON* values, bool locked, bool need_sd,
    plugin_config_report_t* report
) {
    report->result = PLUGIN_CONFIG_OK;
    report->key[0] = '\0';
    report->changed = 0;

    // Everything that reads or changes the settings tree, under the plugin's lock: a handler of
    // the plugin (on the plugin task for a Bluetooth driver) reads its settings as it runs, and
    // may change them itself (set_config).
    if (!plugin_lock_take(plugin, PLUGIN_LOCK_WAIT_MS)) {
        refuse(report, PLUGIN_CONFIG_BUSY, NULL);
        return;
    }

    plugin_config_check(plugin, values, locked, report);
    // The new values would be lost at the next restart.
    if (report->result == PLUGIN_CONFIG_OK && report->changed > 0 && need_sd &&
        eom_hal_get_sd_size_bytes() <= 0) {
        refuse(report, PLUGIN_CONFIG_NO_SD, NULL);
    }
    if (report->result != PLUGIN_CONFIG_OK || report->changed == 0) {
        if (report->result != PLUGIN_CONFIG_OK) report->changed = 0;
        plugin_lock_give(plugin);
        return; // nothing to set, nothing to save
    }

    bool was_on = enabled_on(plugin), now_on = was_on;
    // The settings as they are, to put back if the change cannot be completed: a whole tree, so
    // putting it back needs no memory and leaves nothing half done.
    cJSON* before = mta_plugin_serialize_config(plugin);
    char* text = NULL;
    if (before == NULL) {
        refuse(report, PLUGIN_CONFIG_NO_MEMORY, NULL);
    } else if (set_values(plugin, values, report) && (text = settings_text(plugin)) == NULL) {
        refuse(report, PLUGIN_CONFIG_NO_MEMORY, NULL);
    }
    if (report->result == PLUGIN_CONFIG_OK) {
        now_on = enabled_on(plugin);
    } else if (before != NULL) {
        before = swap_config(plugin, before); // now the half-changed tree, deleted below
    }
    plugin_lock_give(plugin);

    // The save is queued with the lock given back (the card is written later by its own task).
    if (report->result == PLUGIN_CONFIG_OK && !action_manager_save_plugin_config_text(plugin, text)) {
        refuse(report, PLUGIN_CONFIG_SAVE_FAILED, NULL);
        if (plugin_lock_take(plugin, PLUGIN_RESTORE_WAIT_MS)) {
            before = swap_config(plugin, before);
            plugin_lock_give(plugin);
            now_on = was_on;
        } else {
            // The plugin held its lock all that time: the new values stay in use, unsaved, until
            // the next restart.
            ESP_LOGE(TAG, "Settings of '%s' could not be put back", mta_plugin_get_name(plugin));
        }
    }
    free(text);
    cJSON_Delete(before);

    if (report->result != PLUGIN_CONFIG_OK) {
        ESP_LOGW(
            TAG, "Settings of '%s' not changed (%d)", mta_plugin_get_name(plugin), report->result
        );
        report->changed = 0;
        return;
    }
    ESP_LOGI(TAG, "Settings of '%s' changed: %u", mta_plugin_get_name(plugin), report->changed);

    // Turned off while it has the motor, or pulses it (set_motor_pulse): stopped as by the WebSocket
    // "stop", with no lock held.
    char name[NAME_CUT_PLUGIN_MAX + 1], owner[NAME_CUT_PLUGIN_MAX + 1];
    name_cut(name, sizeof(name), mta_plugin_get_name(plugin));
    orgasm_control_get_plugin_owner(owner, sizeof(owner));
    if (plugin_config_off_stops_motor(name, was_on, now_on, owner) ||
        (was_on && !now_on && orgasm_control_pulsed_by(name))) {
        ESP_LOGI(TAG, "'%s' turned off while it had the motor: stopped", name);
        orgasm_control_stop();
    }
    if (was_on && !now_on) orgasm_control_drop_motor_scale(name);
    // Turned off while its lock_controls holds the controls: unlocked (only if it was the last to
    // lock them; a setLock lock stays). Outside the plugin's lock, as the stop.
    if (was_on && !now_on && control_lock_release_if_owner(mta_plugin_get_name(plugin))) {
        ESP_LOGI(TAG, "'%s' turned off while it held the control lock: unlocked", name);
    }
}

bool plugin_config_read_value(mta_plugin_t* plugin, const char* key, mta_config_value_t* out) {
    if (!plugin_lock_take(plugin, PLUGIN_LOCK_WAIT_MS)) return false;
    bool found = mta_plugin_get_config_value(plugin, key, out);
    plugin_lock_give(plugin);
    // The text lives in the settings tree, which may be replaced once the lock is given.
    if (found && out->type == MTA_CONFIG_TYPE_STRING) out->value.string_value = NULL;
    return found;
}

bool plugin_config_iterate(
    mta_plugin_t* plugin, mta_config_field_iterator_t iterator, void* user_data
) {
    if (!plugin_lock_take(plugin, PLUGIN_LOCK_WAIT_MS)) return false;
    mta_plugin_iterate_config_fields(plugin, iterator, user_data);
    plugin_lock_give(plugin);
    return true;
}

// ---- Plugin settings over the WebSocket: the web server asks, the main task reads or changes ----

// How long the web server waits for the main task to take a request, and then for its answer.
// The web server runs one command at a time, so a WebSocket "stop" sent meanwhile waits too: both
// together stay within 1 s. The main task takes a request at its next pass, every 30 ms or so
// in automatic mode with the screen on (a slow card or a menu can hold a pass up longer); 500 ms
// is well over ten passes. Reading or changing the settings takes well under a millisecond, plus
// at most PLUGIN_LOCK_WAIT_MS for the plugin's lock (and PLUGIN_RESTORE_WAIT_MS to put the
// settings back after a failed save); the card is written later.
#define CONFIG_TAKE_MS 500
#define CONFIG_RUN_MS 500
#define CONFIG_POLL_MS 10

// The same one-at-a-time hand-over as a live load (util/plugin_live.h), in a box of its own. The
// job belongs to the web server until it is posted, then to whichever side ends the request:
// the web server once it has collected or withdrawn it, the main task if the web server stopped
// waiting first.
static portMUX_TYPE _config_lock = portMUX_INITIALIZER_UNLOCKED;
static plugin_live_box_t _config_box = PLUGIN_LIVE_BOX_INIT;
static plugin_config_job_t* _config_job = NULL; // under _config_lock

static void config_run(plugin_config_job_t* job) {
    plugin_config_report_t* report = &job->report;
    report->result = PLUGIN_CONFIG_OK;

    if (update_mode_active()) {
        report->result = PLUGIN_CONFIG_UPDATING;
        return;
    }
    // The main task's own list: no read section needed, and the plugin stays while this runs.
    mta_plugin_t* plugin = action_manager_find_plugin(job->name);
    if (plugin == NULL) {
        report->result = PLUGIN_CONFIG_NOT_FOUND;
        return;
    }

    if (!job->set) {
        const char* display =
            plugin_title(mta_plugin_get_display_name(plugin), mta_plugin_get_name(plugin));
        cJSON* reply = cJSON_CreateObject();
        cJSON* settings = NULL;
        if (reply != NULL && cJSON_AddStringToObject(reply, "displayName", display)) {
            settings = cJSON_AddArrayToObject(reply, "settings");
        }
        if (settings == NULL) {
            cJSON_Delete(reply);
            report->result = PLUGIN_CONFIG_NO_MEMORY;
            return;
        }
        // The values as a handler of the plugin sees them: under its lock.
        if (!plugin_lock_take(plugin, PLUGIN_LOCK_WAIT_MS)) {
            cJSON_Delete(reply);
            report->result = PLUGIN_CONFIG_BUSY;
            return;
        }
        bool described = plugin_config_describe(plugin, settings);
        plugin_lock_give(plugin);
        if (!described) {
            cJSON_Delete(reply);
            report->result = PLUGIN_CONFIG_NO_MEMORY;
            return;
        }
        job->reply = reply;
        return;
    }

    plugin_config_change(plugin, job->values, control_lock_is_locked(), true, report);
}

void plugin_config_poll(void) {
    portENTER_CRITICAL(&_config_lock);
    bool taken = plugin_live_take(&_config_box);
    plugin_config_job_t* job = _config_job;
    portEXIT_CRITICAL(&_config_lock);
    if (!taken || job == NULL) return;

    config_run(job);

    portENTER_CRITICAL(&_config_lock);
    bool waiting = plugin_live_finish(&_config_box, PLUGIN_LIVE_LOADED);
    if (!waiting) _config_job = NULL;
    portEXIT_CRITICAL(&_config_lock);
    // The web server stopped waiting: nobody else will free it.
    if (!waiting) plugin_config_job_free(job);
}

void plugin_config_request(
    plugin_config_job_t* job, plugin_config_report_t* report, cJSON** reply
) {
    *reply = NULL;
    memset(report, 0, sizeof(*report));
    report->result = PLUGIN_CONFIG_BUSY;

    portENTER_CRITICAL(&_config_lock);
    bool posted = plugin_live_post(&_config_box);
    if (posted) _config_job = job;
    portEXIT_CRITICAL(&_config_lock);

    if (!posted) {
        plugin_config_job_free(job);
        return;
    }

    TickType_t start = xTaskGetTickCount();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_POLL_MS));
        TickType_t waited = xTaskGetTickCount() - start;
        plugin_live_result_t ignored;
        bool done = false, withdrawn = false, abandoned = false;

        portENTER_CRITICAL(&_config_lock);
        if (plugin_live_collect(&_config_box, &ignored)) {
            done = true;
        } else if (waited >= pdMS_TO_TICKS(CONFIG_TAKE_MS) && plugin_live_withdraw(&_config_box)) {
            withdrawn = true;
        } else if (waited >= pdMS_TO_TICKS(CONFIG_TAKE_MS + CONFIG_RUN_MS)) {
            // Taken and still running (anything else was collected or withdrawn above): the main
            // task frees the job when it ends.
            plugin_live_abandon(&_config_box);
            abandoned = true;
        }
        if (done || withdrawn) _config_job = NULL;
        portEXIT_CRITICAL(&_config_lock);

        if (done) {
            *report = job->report;
            *reply = job->reply;
            job->reply = NULL;
            plugin_config_job_free(job);
            return;
        }
        if (withdrawn) {
            ESP_LOGW(
                TAG, "Plugin settings of '%s': the main task did not take the request", job->name
            );
            plugin_config_job_free(job);
            return;
        }
        if (abandoned) {
            // The job is the main task's now and may be gone already: not even its name.
            ESP_LOGW(TAG, "Plugin settings: not waiting any longer for the main task");
            report->result = PLUGIN_CONFIG_TIMEOUT;
            return;
        }
    }
}
