/**
 * Plugin management over the WebSocket (2.1.1): "pluginInstall" puts a plugin's JSON on the SD
 * card, in chunks, and then has the main task load it (action_manager_live_load): added, or in
 * place of the running plugin of that name. If it cannot be loaded now it loads at the next
 * restart, like one copied to the card by hand. "pluginRemove" renames a plugin's file to .off, so
 * that it is not loaded at the next restart.
 *
 * All commands run on the HTTP server task, one at a time, so the upload state needs no lock.
 * Plugins are replaced only while this task waits in action_manager_live_load, so a plugin path
 * got here (action_manager_get_plugin_path) stays valid while a command runs.
 */
#include "api/broadcast.h"
#include "api/index.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "orgasm_control.h"
#include "system/accessory_link.h"
#include "system/action_manager.h"
#include "system/motor_output.h"
#include "system/plugin_config_remote.h"
#include "system/plugin_install.h"
#include "system/websocket_handler.h"
#include "ui/toast.h"
#include "update_mode.h"
#include "util/base64.h"
#include "util/i18n.h"
#include "util/plugin_files.h"
#include "util/plugin_live.h"
#include "util/transfer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char* TAG = "api/plugins";

#define JSON_EXT ".json"

bool api_plugin_install_active(void) {
    return plugin_install_active();
}

static command_err_t _fail(cJSON* response, const char* message, const char* code) {
    websocket_add_error(response, message, code);
    return CMD_FAIL;
}

static bool _exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

/**
 * Nothing is written to the card during a session, and nothing while a firmware update runs.
 * @return true if an error was added to the response.
 */
static bool _refused(cJSON* response) {
    if (update_mode_active()) {
        websocket_add_error(response, "Not during a firmware update", "updating");
        return true;
    }
    if (orgasm_control_get_output_mode() != OC_MANUAL_CONTROL || motor_output_speed() > 0) {
        websocket_add_error(
            response,
            "Not while automatic or plugin mode is running or the motor is on: set manual mode "
            "and motor speed 0 first",
            "session_active"
        );
        return true;
    }
    if (eom_hal_get_sd_size_bytes() <= 0) {
        websocket_add_error(response, "No SD card", "no_sd");
        return true;
    }
    // Its load would wait for the main task, and every client's stop with it.
    if (accessory_link_waits()) {
        websocket_add_error(response, ACCESSORY_LINK_WAITS_TEXT, "busy");
        return true;
    }
    // The main task may still be reading a plugin file it was asked to load (only after a reply
    // that said "pending"): the files stay as they are until it has finished.
    if (action_manager_live_busy()) {
        websocket_add_error(response, "A plugin is still being loaded: try again shortly", "busy");
        return true;
    }
    return false;
}

/** A whole number from 0 to `max` in a JSON number. */
static bool _whole(const cJSON* item, double max, uint32_t* out) {
    if (!cJSON_IsNumber(item)) return false;
    double value = item->valuedouble;
    if (!(value >= 0 && value <= max) || value != (double)(uint32_t)value) return false;
    *out = (uint32_t)value;
    return true;
}

/** The error of the shared install code (system/plugin_install.h), in the words of this command. */
static command_err_t _install_failed(cJSON* response, plugin_install_err_t err) {
    switch (err) {
    case PLUGIN_INSTALL_OK: return CMD_OK;
    case PLUGIN_INSTALL_NO_MEMORY: return _fail(response, "Out of memory", "no_memory");
    case PLUGIN_INSTALL_TOO_LARGE:
        cJSON_AddNumberToObject(response, "maxSize", TRANSFER_PLUGIN_MAX_BYTES);
        return _fail(response, "Plugin file too large", "too_large");
    case PLUGIN_INSTALL_NO_TARGET:
        return _fail(response, "The loaded plugin's file cannot be replaced from here", "failed");
    case PLUGIN_INSTALL_NO_FOLDER:
        return _fail(response, "Cannot create the plugin folder on the SD card", "write_failed");
    case PLUGIN_INSTALL_CARD:
        return _fail(response, "Writing to the SD card failed", "write_failed");
    case PLUGIN_INSTALL_OFFSET:
        return _fail(response, "Not the offset expected next", "bad_offset");
    case PLUGIN_INSTALL_OVERFLOW:
        return _fail(response, "More data than the size announced", "invalid_argument");
    case PLUGIN_INSTALL_CRC: return _fail(response, "Checksum mismatch", "crc_mismatch");
    case PLUGIN_INSTALL_NAME:
        cJSON_AddStringToObject(response, "pluginName", plugin_install_last()->upload.name);
        return _fail(
            response, "The plugin's \"name\" is not the name it is installed under", "name_mismatch"
        );
    default:
        return _fail(
            response,
            "Not a complete JSON object, or a member that counts (such as permissions) is in it twice",
            "invalid_json"
        );
    }
}

/** {"pluginInstall": {"name": "foo", "size": 1234, "crc32": 305419896}} */
static command_err_t _begin(cJSON* command, cJSON* response, const char* name) {
    uint32_t size = 0, crc = 0;
    cJSON* crc_item = cJSON_GetObjectItem(command, "crc32");

    if (!_whole(cJSON_GetObjectItem(command, "size"), 4294967295.0, &size) || size == 0 ||
        (crc_item != NULL && !_whole(crc_item, 4294967295.0, &crc))) {
        return CMD_ARG_ERR;
    }
    plugin_install_err_t err = plugin_install_begin(
        eom_hal_get_sd_mount_point(), name, action_manager_get_plugin_path(name), size,
        crc_item != NULL, crc
    );
    if (err == PLUGIN_INSTALL_CARD) {
        return _fail(response, "Cannot write to the SD card", "write_failed");
    }
    if (err != PLUGIN_INSTALL_OK) return _install_failed(response, err);

    if (cJSON_AddNumberToObject(response, "size", size) == NULL ||
        cJSON_AddNumberToObject(response, "chunk", TRANSFER_CHUNK_MAX) == NULL ||
        cJSON_AddNumberToObject(response, "next", 0) == NULL ||
        cJSON_AddBoolToObject(response, "replaces", plugin_install_last()->replaces) == NULL) {
        plugin_install_abandon();
        return _fail(response, "Out of memory", "no_memory");
    }
    return CMD_OK;
}

/** The message on the device and the plugin_installed event, once the load has ended. */
static void _announce(const plugin_live_job_t* job, const plugin_live_report_t* report) {
    bool loaded = report->result == PLUGIN_LIVE_LOADED;
    const char* how = !loaded                 ? _("Loads at next restart.")
                      : report->unloaded_old ? _("Replaced and running.")
                                              : _("Loaded and running.");
    ui_toast("%s\n%s\n%s", _("Plugin installed:"), job->name, how);
    api_broadcast_plugin_installed(job->name, job->version, job->size, loaded);
}

/** cJSON has no setter for a bool's value in this version: its type is its value. */
static void _set_bool(cJSON* item, bool value) {
    if (item == NULL) return;
    item->type = (item->type & ~0xFF) | (value ? cJSON_True : cJSON_False);
}

/**
 * The load's outcome in the reply: loaded and restartNeeded were added (as false and true) before
 * the file was put in place. Short of memory, loadError and the heap figures are left out; loaded
 * and restartNeeded are always right.
 */
static void _add_load_result(
    cJSON* response, const plugin_live_report_t* report, cJSON* restart_needed, cJSON* loaded
) {
    if (report->result == PLUGIN_LIVE_LOADED) {
        _set_bool(loaded, true);
        _set_bool(restart_needed, false);
        cJSON_AddBoolToObject(response, "unloaded", report->unloaded_old);
        return;
    }
    cJSON_AddStringToObject(response, "loadError", plugin_live_code(report->result));
    if (report->result == PLUGIN_LIVE_LOW_MEMORY) {
        cJSON_AddNumberToObject(response, "freeHeap", report->free_heap);
        cJSON_AddNumberToObject(response, "heapNeeded", report->heap_needed);
    }
}

static command_err_t _finish(cJSON* response) {
    plugin_install_err_t err = plugin_install_check();
    if (err != PLUGIN_INSTALL_OK) return _install_failed(response, err);
    const plugin_install_file_t* file = plugin_install_last();

    // The reply is written before the file is put in place: once it is there, nothing that can
    // fail for lack of memory stands between it and a reply that says so. It says "not loaded,
    // restart needed" until the load below says otherwise.
    static const char* const said[] = { "version", "path", "replaced", "restartNeeded", "installed",
                                        "loaded" };
    const char* shown = file->target + strlen(eom_hal_get_sd_mount_point());
    cJSON* restart_needed = NULL;
    cJSON* loaded = NULL;
    bool ready = cJSON_AddStringToObject(response, said[0], file->upload.version) != NULL &&
                 cJSON_AddStringToObject(response, said[1], shown) != NULL &&
                 cJSON_AddBoolToObject(response, said[2], file->replaces) != NULL &&
                 (restart_needed = cJSON_AddBoolToObject(response, said[3], true)) != NULL &&
                 cJSON_AddBoolToObject(response, said[4], true) != NULL &&
                 (loaded = cJSON_AddBoolToObject(response, said[5], false)) != NULL;
    // The request for the main task, also built before: a path that does not fit is a file that
    // loads at the next restart, not one written to a shortened path.
    plugin_live_job_t* job = plugin_install_job();
    bool placed = ready && plugin_install_place();

    if (!placed) {
        for (size_t i = 0; i < sizeof(said) / sizeof(said[0]); i++) {
            cJSON_DeleteItemFromObject(response, said[i]);
        }
        plugin_install_abandon();
        return ready ? _fail(response, "Writing to the SD card failed", "write_failed")
                     : _fail(response, "Out of memory", "no_memory");
    }
    // If it was removed and still runs, its file is back now, whether the load below works or not.
    action_manager_read_begin();
    action_manager_note_removed(file->name, false);
    action_manager_read_end();

    plugin_live_report_t report = { .result = PLUGIN_LIVE_LOAD_FAILED };
    if (job != NULL) {
        job->announce = _announce;
        action_manager_live_load(job, &report);
    } else {
        _announce(&file->job, &report);
    }
    _add_load_result(response, &report, restart_needed, loaded);
    return CMD_OK;
}

/** {"pluginInstall": {"name": "foo", "offset": 0, "data": "<base64>"}} */
static command_err_t _chunk(cJSON* command, cJSON* response, const char* name) {
    cJSON* data = cJSON_GetObjectItem(command, "data");
    uint32_t offset = 0;

    if (!cJSON_IsString(data) || data->valuestring == NULL ||
        !_whole(cJSON_GetObjectItem(command, "offset"), 4294967295.0, &offset)) {
        return CMD_ARG_ERR;
    }
    const plugin_install_file_t* file = plugin_install_current();
    if (file == NULL || strcmp(file->name, name) != 0) {
        return _fail(response, "No upload of this plugin is in progress: begin again", "no_upload");
    }

    // Decoded in place: the text is not needed again and the bytes are fewer.
    size_t text_len = strlen(data->valuestring);
    int len = text_len > BASE64_ENCODED_LEN(TRANSFER_CHUNK_MAX)
                  ? -1
                  : base64_decode(
                        data->valuestring, text_len, (uint8_t*)data->valuestring, text_len
                    );
    if (len <= 0) {
        cJSON_AddNumberToObject(response, "chunk", TRANSFER_CHUNK_MAX);
        return _fail(response, "data is not base64, is empty or is too long", "invalid_argument");
    }
    // The text limit lets through a little more than TRANSFER_CHUNK_MAX bytes (2732 characters
    // decode to as many as 2049).
    if (len > TRANSFER_CHUNK_MAX) {
        cJSON_AddNumberToObject(response, "chunk", TRANSFER_CHUNK_MAX);
        return _fail(response, "Chunk too large", "invalid_argument");
    }

    plugin_install_err_t err =
        plugin_install_add(offset, (const uint8_t*)data->valuestring, (size_t)len);
    // Without "next" the sender cannot go on, so an upload that cannot say it ends here.
    if (cJSON_AddNumberToObject(response, "next", file->upload.received) == NULL) {
        plugin_install_abandon();
        return _fail(response, "Out of memory", "no_memory");
    }
    if (err == PLUGIN_INSTALL_CONTENT) {
        return _fail(
            response, "Not a JSON object, or nested too deep for the plugin loader", "invalid_json"
        );
    }
    if (err != PLUGIN_INSTALL_OK) return _install_failed(response, err);

    if (file->upload.received < file->upload.size) return CMD_OK;
    return _finish(response);
}

static command_err_t
cmd_plugin_install(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* name_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "name") : NULL;
    const char* name = cJSON_IsString(name_item) ? name_item->valuestring : NULL;

    if (!transfer_valid_plugin_name(name)) {
        return _fail(
            response, "name must be 1 to 32 letters, digits, '-' or '_', as in the plugin's \"name\"",
            "invalid_argument"
        );
    }
    if (cJSON_AddStringToObject(response, "name", name) == NULL) {
        return _fail(response, "Out of memory", "no_memory");
    }

    if (cJSON_IsTrue(cJSON_GetObjectItem(command, "abort"))) {
        const plugin_install_file_t* file = plugin_install_current();
        bool mine = file != NULL && !strcasecmp(file->name, name);
        if (mine) plugin_install_abandon();
        plugin_install_release();
        cJSON_AddBoolToObject(response, "aborted", mine);
        return CMD_OK;
    }

    if (_refused(response)) return CMD_FAIL;

    command_err_t err = cJSON_HasObjectItem(command, "data") ? _chunk(command, response, name)
                                                             : _begin(command, response, name);
    plugin_install_release();
    return err;
}

static const websocket_command_t cmd_plugin_install_s = {
    .command = "pluginInstall",
    .func = &cmd_plugin_install,
};

// pluginRemove's path buffers: on the heap, not on the WebSocket task's stack, under which the
// card's rename path and the log lines (a full vfprintf each) still have to fit.
typedef struct {
    char probe[PLUGIN_FILE_PATH_MAX];
    char files[PLUGIN_FILE_CANDIDATES_MAX][PLUGIN_FILE_PATH_MAX];
    char off[PLUGIN_FILE_PATH_MAX];
    char prev[PLUGIN_FILE_PATH_MAX];
} remove_paths_t;

/**
 * {"pluginRemove": {"name": "foo"}}: turn plugin foo off from the next restart, by renaming its
 * file plugin.json (or <file>.json) to plugin.off. Nothing is deleted but a plugin.prev left by an
 * install, and the plugin's settings in /plugincfg stay. A running plugin is not unloaded: freeing
 * it while its driver instances live is not safe, so it runs until the restart. If it holds the
 * controls lock (lock_controls), that is released. Refused while a plugin has the motor (_refused).
 *
 * Every file the plugin may load from is turned off: the one it was loaded from, and
 * /plugins/<name>/plugin.json and /plugins/<name>.json, of which the loader only takes the first
 * it finds. The reply is built before anything is renamed, so that running short of memory
 * changes nothing; a rename that fails stops there, and sending the command again finishes it.
 */
static command_err_t _plugin_remove(cJSON* response, const char* name, remove_paths_t* p) {
    const char* mount = eom_hal_get_sd_mount_point();
    const char* loaded = action_manager_get_plugin_path(name);
    // A loaded file whose path is too long for the buffers here would be left on and the reply
    // would still say removed: refuse instead.
    if (loaded != NULL &&
        !plugin_file_swap_ext(p->probe, sizeof(p->probe), loaded, JSON_EXT, PLUGIN_FILE_PREV)) {
        return _fail(
            response, "The plugin's file path is too long to change here; rename it on the card",
            "path_too_long"
        );
    }
    char (*files)[PLUGIN_FILE_PATH_MAX] = p->files;
    size_t count = plugin_file_candidates(p->files, mount, name, loaded);
    bool rename_it[PLUGIN_FILE_CANDIDATES_MAX] = { false };
    size_t found = 0;

    cJSON* paths = cJSON_AddArrayToObject(response, "paths");
    bool ok = paths != NULL;
    for (size_t i = 0; ok && i < count; i++) {
        char* off = p->off;
        if (!plugin_file_swap_ext(off, sizeof(p->off), files[i], JSON_EXT, PLUGIN_FILE_OFF)) continue;

        plugin_remove_action_t action = plugin_file_remove_action(_exists(files[i]), _exists(off));
        if (action == PLUGIN_REMOVE_NONE) continue;
        rename_it[i] = action == PLUGIN_REMOVE_RENAME;
        found++;
        ok = cJSON_AddItemToArray(paths, cJSON_CreateString(off + strlen(mount)));
    }
    ok = ok && cJSON_AddBoolToObject(response, "removed", found > 0) != NULL &&
         cJSON_AddBoolToObject(response, "restartNeeded", found > 0 && loaded != NULL) != NULL;
    if (!ok) {
        cJSON_DeleteItemFromObject(response, "paths");
        cJSON_DeleteItemFromObject(response, "removed");
        return _fail(response, "Out of memory", "no_memory");
    }
    if (found == 0) {
        cJSON_DeleteItemFromObject(response, "paths");
        cJSON_DeleteItemFromObject(response, "restartNeeded");
        return _fail(response, "No plugin file of this name on the SD card", "not_found");
    }

    // An upload of this plugin would bring the file back when it finishes. Ignoring case, as FAT
    // does: an upload of "foo" writes the file that removing "Foo" turns off.
    const plugin_install_file_t* upload = plugin_install_current();
    if (upload != NULL && !strcasecmp(upload->name, name)) plugin_install_abandon();
    plugin_install_release();

    size_t renamed = 0;
    for (size_t i = 0; i < count; i++) {
        // Gone already: another spelling of a path renamed above.
        if (!rename_it[i] || !_exists(files[i])) continue;
        char* off = p->off;
        char* prev = p->prev;
        plugin_file_swap_ext(off, sizeof(p->off), files[i], JSON_EXT, PLUGIN_FILE_OFF);
        plugin_file_swap_ext(prev, sizeof(p->prev), files[i], JSON_EXT, PLUGIN_FILE_PREV);

        // FAT cannot rename onto a file: a plugin.off from an earlier removal makes way. The
        // plugin.prev goes after the rename; the boot leaves it alone next to a plugin.off.
        unlink(off);
        if (rename(files[i], off) != 0) {
            ESP_LOGE(TAG, "Could not rename %s to %s", files[i], off);
            cJSON_DeleteItemFromObject(response, "paths");
            cJSON_DeleteItemFromObject(response, "removed");
            cJSON_DeleteItemFromObject(response, "restartNeeded");
            return _fail(response, "Writing to the SD card failed", "write_failed");
        }
        unlink(prev);
        renamed++;
        ESP_LOGI(TAG, "Plugin %s removed: %s is now %s", name, files[i], off);
    }

    // It may have taken the motor since the check in _refused(), while the card was written: it runs
    // until the restart, but not the motor. The stop holds until the user does something.
    if (loaded != NULL && action_manager_stop_motor_of(name)) {
        ESP_LOGI(TAG, "Plugin %s had the motor: stopped", name);
    }

    if (loaded != NULL) orgasm_control_plugin_off(name);

    // Removed, it should not keep the controls locked until the restart (it still runs until then,
    // and may lock them again). Only its own lock: a setLock lock or another plugin's stays.
    if (loaded != NULL && action_manager_release_lock_of(name)) {
        ESP_LOGI(TAG, "Plugin %s held the control lock: unlocked", name);
    }

    if (renamed > 0) {
        action_manager_read_begin();
        action_manager_note_removed(name, true);
        action_manager_read_end();
        if (loaded != NULL) {
            ui_toast("%s\n%s\n%s", _("Plugin removed:"), name, _("Restart to unload it."));
        } else {
            ui_toast("%s\n%s", _("Plugin removed:"), name);
        }
    }
    return CMD_OK;
}

static command_err_t
cmd_plugin_remove(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* name_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "name") : NULL;
    const char* name = cJSON_IsString(name_item) ? name_item->valuestring : NULL;

    if (!transfer_valid_plugin_name(name)) {
        return _fail(
            response, "name must be 1 to 32 letters, digits, '-' or '_', as in the plugin's \"name\"",
            "invalid_argument"
        );
    }
    if (cJSON_AddStringToObject(response, "name", name) == NULL) {
        return _fail(response, "Out of memory", "no_memory");
    }
    if (_refused(response)) return CMD_FAIL;

    remove_paths_t* paths = malloc(sizeof(*paths));
    if (paths == NULL) return _fail(response, "Out of memory", "no_memory");
    command_err_t err = _plugin_remove(response, name, paths);
    free(paths);
    return err;
}

static const websocket_command_t cmd_plugin_remove_s = {
    .command = "pluginRemove",
    .func = &cmd_plugin_remove,
};

// ---- Plugin settings (pluginConfig, pluginConfigSet; system/plugin_config_remote.h) ----

/** The plugin named by the command's "name": a text of 1 to 32 bytes, compared exactly. */
static const char* _config_name(const cJSON* command) {
    const cJSON* item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "name") : NULL;
    const char* name = cJSON_IsString(item) ? item->valuestring : NULL;
    if (name == NULL || name[0] == '\0' || strlen(name) > TRANSFER_PLUGIN_NAME_MAX) return NULL;
    return name;
}

static command_err_t _config_refused(cJSON* response, const plugin_config_report_t* report) {
    char message[160];

    if (report->key[0] != '\0') cJSON_AddStringToObject(response, "key", report->key);

    switch (report->result) {
    case PLUGIN_CONFIG_OK: return CMD_OK;
    case PLUGIN_CONFIG_NOT_FOUND:
        return _fail(response, "No plugin of this name is loaded", "not_found");
    case PLUGIN_CONFIG_NO_SETTINGS:
        return _fail(response, "This plugin has no settings", "no_settings");
    case PLUGIN_CONFIG_UNKNOWN_KEY:
        snprintf(message, sizeof(message), "The plugin has no setting %s", report->key);
        return _fail(response, message, "unknown_key");
    case PLUGIN_CONFIG_DUPLICATE:
        snprintf(message, sizeof(message), "%s is given more than once", report->key);
        return _fail(response, message, "duplicate_key");
    case PLUGIN_CONFIG_WRONG_TYPE:
        snprintf(
            message, sizeof(message), "%s: wrong type (true/false, a whole number or a text, as "
            "pluginConfig gives it)", report->key
        );
        return _fail(response, message, "wrong_type");
    case PLUGIN_CONFIG_OUT_OF_RANGE:
        cJSON_AddNumberToObject(response, "min", report->lo);
        cJSON_AddNumberToObject(response, "max", report->hi);
        snprintf(
            message, sizeof(message), "%s must be from %d to %d", report->key, report->lo,
            report->hi
        );
        return _fail(response, message, "out_of_range");
    case PLUGIN_CONFIG_TOO_LONG:
        snprintf(
            message, sizeof(message), "%s: at most %d bytes", report->key, PLUGIN_CONFIG_TEXT_MAX
        );
        return _fail(response, message, "too_long");
    case PLUGIN_CONFIG_LOCKED:
        return _fail(
            response,
            "The controls are locked: only turning the plugin off (enabled false) is allowed",
            "locked"
        );
    case PLUGIN_CONFIG_UPDATING:
        return _fail(response, "Not during a firmware update", "updating");
    case PLUGIN_CONFIG_NO_SD: return _fail(response, "No SD card", "no_sd");
    case PLUGIN_CONFIG_SAVE_FAILED:
        return _fail(
            response, "The settings could not be saved now; nothing was changed", "save_failed"
        );
    case PLUGIN_CONFIG_NO_MEMORY: return _fail(response, "Out of memory", "no_memory");
    case PLUGIN_CONFIG_BUSY:
        return _fail(
            response, "The device did not get to the request in time; it is not carried out",
            "busy"
        );
    case PLUGIN_CONFIG_TIMEOUT:
        return _fail(
            response,
            "The device did not finish the request in time; read the settings to see if it was "
            "carried out",
            "timeout"
        );
    }
    return _fail(response, "Failed", "failed");
}

/** A job for the main task, NULL if out of memory. */
static plugin_config_job_t* _config_job(const char* name, bool set) {
    plugin_config_job_t* job = calloc(1, sizeof(*job));
    if (job == NULL) return NULL;
    job->set = set;
    strncpy(job->name, name, sizeof(job->name) - 1);
    return job;
}

/**
 * {"pluginConfig": {"name": "smart-lock"}}: the plugin's settings, as its "config" block declares
 * them, with their values now. Replies {"name", "displayName", "settings": [{"key", "label",
 * "type": "bool" | "int" | "string", "value", "default", "description"?, "min"?, "max"?,
 * "maxLength"?}]}. Read on the main task (plugin_config_request).
 */
static command_err_t
cmd_plugin_config(cJSON* command, cJSON* response, websocket_client_t* client) {
    const char* name = _config_name(command);
    if (name == NULL) return _fail(response, "name must be a plugin's name", "invalid_argument");
    if (cJSON_AddStringToObject(response, "name", name) == NULL) {
        return _fail(response, "Out of memory", "no_memory");
    }

    if (accessory_link_waits()) return _fail(response, ACCESSORY_LINK_WAITS_TEXT, "busy");
    plugin_config_job_t* job = _config_job(name, false);
    if (job == NULL) return _fail(response, "Out of memory", "no_memory");

    plugin_config_report_t report;
    cJSON* reply = NULL;
    plugin_config_request(job, &report, &reply);
    if (report.result != PLUGIN_CONFIG_OK) {
        cJSON_Delete(reply);
        return _config_refused(response, &report);
    }

    // The main task's members move into the reply. Adding copies the key: if that fails the
    // member is still ours to free.
    while (reply != NULL && reply->child != NULL) {
        cJSON* item = cJSON_DetachItemViaPointer(reply, reply->child);
        if (!cJSON_AddItemToObject(response, item->string, item)) {
            cJSON_Delete(item);
            cJSON_Delete(reply);
            return _fail(response, "Out of memory", "no_memory");
        }
    }
    cJSON_Delete(reply);
    return CMD_OK;
}

static const websocket_command_t cmd_plugin_config_s = {
    .command = "pluginConfig",
    .func = &cmd_plugin_config,
};

/**
 * {"pluginConfigSet": {"name": "smart-lock", "values": {"enabled": false, "host": "timer.lan"}}}:
 * change some of a plugin's settings, as its Plugin Settings menu on the device does, and save
 * them to /plugincfg/<name>.json. All or nothing: if one value is refused, none is set, and the
 * reply names it ("key"). While the controls are locked only turning the plugin off ("enabled"
 * from true to false) is allowed; a value that repeats the one the setting has is no change.
 * Replies {"name", "changed": <settings changed>}.
 */
static command_err_t
cmd_plugin_config_set(cJSON* command, cJSON* response, websocket_client_t* client) {
    const char* name = _config_name(command);
    if (name == NULL) return _fail(response, "name must be a plugin's name", "invalid_argument");
    const cJSON* values = cJSON_GetObjectItem(command, "values");
    if (!cJSON_IsObject(values) || values->child == NULL) {
        return _fail(response, "values must be an object of settings", "invalid_argument");
    }
    if (cJSON_AddStringToObject(response, "name", name) == NULL) {
        return _fail(response, "Out of memory", "no_memory");
    }

    if (accessory_link_waits()) return _fail(response, ACCESSORY_LINK_WAITS_TEXT, "busy");
    plugin_config_job_t* job = _config_job(name, true);
    if (job != NULL) job->values = cJSON_Duplicate(values, true);
    if (job == NULL || job->values == NULL) {
        plugin_config_job_free(job);
        return _fail(response, "Out of memory", "no_memory");
    }

    plugin_config_report_t report;
    cJSON* reply = NULL;
    plugin_config_request(job, &report, &reply);
    cJSON_Delete(reply);
    if (report.result != PLUGIN_CONFIG_OK) return _config_refused(response, &report);

    cJSON_AddNumberToObject(response, "changed", report.changed);
    return CMD_OK;
}

static const websocket_command_t cmd_plugin_config_set_s = {
    .command = "pluginConfigSet",
    .func = &cmd_plugin_config_set,
};

void api_register_plugins(void) {
    websocket_register_command(&cmd_plugin_install_s);
    websocket_register_command(&cmd_plugin_remove_s);
    websocket_register_command(&cmd_plugin_config_s);
    websocket_register_command(&cmd_plugin_config_set_s);
}
