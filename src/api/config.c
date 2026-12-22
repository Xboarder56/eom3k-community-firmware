#include "config.h"
#include "SDHelper.h"
#include "api/index.h"
#include "config_defs.h"
#include "eom-hal.h"
#include "esp_err.h"
#include "system/config_saver.h"
#include "system/http_server.h"
#include "system/websocket_handler.h"
#include "ui/ui.h"
#include "util/config_schema.h"
#include "util/https_setup.h"
#include "util/json_print.h"
#include "util/json_text.h"
#include "util/wall_clock.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// configList's members from the value of "_filename" on.
static void _config_list_text(json_text_t* text, void* arg) {
    json_text_string(text, NULL, Config._filename);
    config_text_write(text, &Config);
}

static command_err_t cmd_config_list(cJSON* command, cJSON* response, websocket_client_t* client) {
    // One block of text, 2 KB, given to the reply as the raw value of its member "_filename", with
    // all the other members behind it. As a member each they would take 5 KB.
    char* text = json_text_build(0, false, _config_list_text, NULL, NULL);
    if (!json_add_owned(response, "_filename", text, true)) {
        websocket_add_error(response, "Out of memory", "no_memory");
        return CMD_FAIL;
    }
    return CMD_OK;
}

static const websocket_command_t cmd_config_list_s = {
    .command = "configList",
    .func = &cmd_config_list,
};

// How long configSave waits for the save. Within the WebSocket task's receive timeout (5 s); a
// card that takes longer is answered save_failed while the save goes on.
#define CONFIG_SAVE_WAIT_MS 4000

/**
 * {"configSave": {}}: write the settings to their file on the card now (Config._filename, the
 * file they were loaded from). configSet already saves by itself, a moment later; this is for a
 * client that wants to know the file is written. Takes no path: the settings go only to the file
 * the device reads them from. Written by the settings saver's task (system/config_saver.h), as
 * every save is, and waited for here: the control loop never waits for the card, and this task's
 * stack never holds the card's write path. No event is sent unless a change was waiting to be
 * saved: the settings did not change.
 *
 * Reply {"saved": true, "path": "/config.json"}; refused with no_sd or save_failed.
 */
static command_err_t cmd_config_save(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (eom_hal_get_sd_size_bytes() <= 0) {
        websocket_add_error(response, "No SD card", "no_sd");
        return CMD_FAIL;
    }
    if (Config._filename[0] == '\0') {
        websocket_add_error(response, "No settings file name", "save_failed");
        return CMD_FAIL;
    }

    esp_err_t err = config_saver_save_and_wait(CONFIG_SAVE_WAIT_MS);
    if (err == ESP_ERR_INVALID_STATE) {
        // config_save_to_sd()'s answer when there is no card.
        websocket_add_error(response, "No SD card", "no_sd");
        return CMD_FAIL;
    }
    if (err != ESP_OK) {
        char message[80];
        snprintf(
            message, sizeof(message), "%s (%s)",
            err == ESP_ERR_TIMEOUT ? "The card did not finish in time; the save goes on"
                                   : "Could not write the settings file",
            esp_err_to_name(err)
        );
        websocket_add_error(response, message, "save_failed");
        return CMD_FAIL;
    }

    // The path on the card, as pluginList and logList give it (without the mount point).
    const char* path = Config._filename;
    size_t mount_len = strlen(eom_hal_get_sd_mount_point());
    if (strncmp(path, eom_hal_get_sd_mount_point(), mount_len) == 0) path += mount_len;
    cJSON_AddBoolToObject(response, "saved", true);
    cJSON_AddStringToObject(response, "path", path);
    return CMD_OK;
}

static const websocket_command_t cmd_config_save_s = {
    .command = "configSave",
    .func = &cmd_config_save,
};

/**
 * The first member of a configSet that would change a setting only someone at the device may
 * change (config_schema_is_local_only), or NULL. Every member is looked at, so a second member
 * of the same name or one in other letter case does not get past. A member that repeats the
 * value the setting already has is not a change: a client that sends back everything configList
 * gave it keeps working.
 */
static const cJSON* _local_only_change(const cJSON* command) {
    for (const cJSON* member = command->child; member != NULL; member = member->next) {
        if (member->string == NULL || !config_schema_is_local_only(member->string)) continue;

        // The settings of this kind are booleans, which read as "true" or "false". Only a JSON
        // true or false can repeat one: a number or a string is refused even where the settings
        // code would take it. (A setting of another type would need its comparison added here.)
        char current[8] = "";
        if (!cJSON_IsBool(member) || !get_config_value(member->string, current, sizeof(current)) ||
            strcmp(current, cJSON_IsTrue(member) ? "true" : "false") != 0) {
            return member;
        }
    }
    return NULL;
}

// Take every member of this name (any letter case) out of the command, and list it as ignored.
static void _drop_member(cJSON* command, const char* key, cJSON* ignored) {
    cJSON* member;
    while ((member = cJSON_GetObjectItem(command, key)) != NULL) {
        cJSON_DetachItemViaPointer(command, member);
        if (ignored != NULL) cJSON_AddItemToArray(ignored, cJSON_CreateString(member->string));
        cJSON_Delete(member);
    }
}

// The file name a setting has after the command: *change is set if it is another one than now.
// NULL and "" are the same, the default name.
static const char* _path_after(cJSON* command, const char* key, const char* now, bool* change) {
    const cJSON* member = cJSON_GetObjectItem(command, key);
    const char* after = now;
    if (cJSON_IsNull(member)) after = NULL;
    if (cJSON_IsString(member)) after = member->valuestring;
    if (strcmp(after != NULL ? after : "", now != NULL ? now : "") != 0) *change = true;
    return after;
}

/**
 * use_ssl without a usable certificate and key would leave no web server at the next start, and
 * then the setting could be undone only in config.json on a computer: leave it out. The files are
 * looked for under the names this same command sets, wherever in it they stand. With use_ssl on
 * already, names of files that cannot be used are left out instead. No card: no files.
 */
static void _drop_unusable_ssl(cJSON* command, cJSON* ignored) {
    const cJSON* member = cJSON_GetObjectItem(command, "use_ssl");
    bool on = Config.use_ssl, change = false;
    if (cJSON_IsBool(member)) on = cJSON_IsTrue(member);
    if (cJSON_IsNumber(member)) on = member->valueint != 0; // as cfg_json_bool() reads it
    const char* cert = _path_after(command, "ssl_cacert_path", Config.ssl_cacert_path, &change);
    const char* key = _path_after(command, "ssl_prvtkey_path", Config.ssl_prvtkey_path, &change);
    if (!https_setup_must_check(Config.use_ssl, on, change)) return;

    bool files_ok = eom_hal_get_sd_size_bytes() > 0 && http_server_ssl_files_ok(cert, key);
    switch (https_setup_check(Config.use_ssl, on, change, files_ok)) {
    case HTTPS_SETUP_DROP_SSL: _drop_member(command, "use_ssl", ignored); break;
    case HTTPS_SETUP_DROP_PATHS:
        _drop_member(command, "ssl_cacert_path", ignored);
        _drop_member(command, "ssl_prvtkey_path", ignored);
        break;
    default: break;
    }
}

/**
 * remote_update_url is where firmware comes from: a web page that is not the device's own may not change it
 * (nor update, api/firmware.c; a paired phone may), or the user's next tap on Update would install what that page chose. Every
 * member of that name goes, in any letter case. One that repeats the value it has is no change, and is
 * not reported: a client may send back all that configList gave.
 */
static void _drop_foreign_update_address(
    cJSON* command, cJSON* response, cJSON* ignored, const websocket_client_t* client
) {
    if (client != NULL && client->own_page) return;
    const char* now = Config.remote_update_url != NULL ? Config.remote_update_url : "";
    bool changes = false;
    for (cJSON *member = command->child, *next; member != NULL; member = next) {
        next = member->next;
        if (!config_schema_is_update_address(member->string)) continue;
        if (!cJSON_IsString(member) || strcmp(member->valuestring, now) != 0) {
            if (!changes) cJSON_AddItemToArray(ignored, cJSON_CreateString(member->string));
            changes = true;
        }
        cJSON_DetachItemViaPointer(command, member);
        cJSON_Delete(member);
    }
    if (!changes) return;

    char address[48];
    api_firmware_own_address(address, sizeof(address));
    cJSON* reasons = cJSON_AddObjectToObject(response, "ignoredReasons");
    if (reasons != NULL) cJSON_AddStringToObject(reasons, "remote_update_url", "not_own_page");
    cJSON_AddStringToObject(response, "address", address);
}

static command_err_t cmd_config_set(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (!cJSON_IsObject(command)) return CMD_ARG_ERR;

    // Nothing of the command is applied if any part of it is refused.
    const cJSON* local = _local_only_change(command);
    if (local != NULL) {
        char message[112];
        snprintf(
            message,
            sizeof(message),
            "%s can be changed only on the device: its menu or config.json on the SD card",
            local->string
        );
        websocket_add_error(response, message, "local_only");
        return CMD_FAIL;
    }
    // From a file the device would fall back to UTC0; a client is told instead.
    const cJSON* tz = cJSON_GetObjectItem(command, "time_zone");
    if (tz != NULL && !(cJSON_IsString(tz) && wall_clock_tz_valid(tz->valuestring))) {
        websocket_add_error(response, "time_zone must be a POSIX TZ string", "invalid_argument");
        return CMD_FAIL;
    }

    cJSON* ignored = cJSON_CreateArray();
    _drop_foreign_update_address(command, response, ignored, client);
    _drop_unusable_ssl(command, ignored);

    // Settings read only at start-up (CFG_RESTART in config.c) are listed when their value
    // changed; the members are left out otherwise. If the list cannot be built for lack of
    // memory, restartNeeded is still given.
    cJSON* restart_keys = cJSON_CreateArray();
    size_t restart = json_to_config_merge(command, &Config, restart_keys);
    // The save itself comes later, on its own task: waiting for the card here would hold up a stop
    // sent next. So no card is said at once; a failed write only if the save before failed too
    // (this one's result comes with the configList message and the config_changed event).
    const char* not_saved = eom_hal_get_sd_size_bytes() <= 0 ? "no_sd" : config_not_saved();
    config_enqueue_save(1);
    ui_redraw_all();

    // Members only when there is something to say, as with restartNeeded.
    config_ignored_keys(command, ignored);
    if (cJSON_GetArraySize(ignored) == 0 || !cJSON_AddItemToObject(response, "ignored", ignored)) {
        cJSON_Delete(ignored);
    }
    if (not_saved != NULL) cJSON_AddStringToObject(response, "notSaved", not_saved);

    if (restart > 0) {
        cJSON_AddBoolToObject(response, "restartNeeded", true);
        if (restart_keys != NULL && cJSON_AddItemToObject(response, "restartKeys", restart_keys)) {
            restart_keys = NULL; // the response owns it now
        }
    }
    cJSON_Delete(restart_keys);

    // json_to_config_merge() validates the values and applies sensor_sensitivity to the hardware.
    return CMD_OK;
}

static const websocket_command_t cmd_config_set_s = {
    .command = "configSet",
    .func = &cmd_config_set,
};

// Most JSON text of setting descriptions in one configSchema reply. The whole schema is about
// 10 KB with help texts, more than is worth holding in memory at once on this device, so it is
// sent in pages: one page costs this much heap twice over for a moment (the page, then the reply
// frame that contains it).
#define CONFIG_SCHEMA_PAGE_BYTES 3072

/**
 * {"configSchema": {}}                 first page of the description of every setting
 * {"configSchema": {"offset": N}}      the page starting at setting number N
 * {"configSchema": {"key": "od_mode"}} one setting
 * {"configSchema": {"help": false}}    leave the help texts out (the whole schema in two pages)
 *
 * Replies {"total", "offset", "count", "items": [...]} and, while settings remain, "next": the
 * offset to ask for. The descriptions come from the config definitions themselves; see
 * util/config_schema.h. Current values are not included (configList has them).
 */
static command_err_t
cmd_config_schema(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* offset_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "offset") : NULL;
    cJSON* key_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "key") : NULL;
    cJSON* help_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "help") : NULL;

    size_t total = config_schema_count();
    size_t offset = 0;

    if (offset_item != NULL) {
        double value = offset_item->valuedouble;
        if (!cJSON_IsNumber(offset_item) || !(value >= 0 && value <= (double)total) ||
            value != (double)(size_t)value) {
            return CMD_ARG_ERR;
        }
        offset = (size_t)value;
    }
    if (key_item != NULL && (!cJSON_IsString(key_item) || key_item->valuestring == NULL)) {
        return CMD_ARG_ERR;
    }
    if (help_item != NULL && !cJSON_IsBool(help_item)) return CMD_ARG_ERR;
    bool with_help = help_item == NULL || cJSON_IsTrue(help_item);

    char* items = malloc(CONFIG_SCHEMA_PAGE_BYTES);
    if (items == NULL) {
        websocket_add_error(response, "Out of memory", "no_memory");
        return CMD_FAIL;
    }

    size_t used = 0, count = 0, index = offset;
    items[used++] = '[';

    for (; index < total; index++) {
        config_schema_item_t item;
        if (!config_schema_get(index, &Config, &item)) {
            free(items);
            websocket_add_error(response, "Out of memory", "no_memory");
            return CMD_FAIL;
        }
        if (key_item != NULL && strcasecmp(key_item->valuestring, item.key) != 0) continue;

        // Room for a separating comma before the item and the closing bracket after it.
        size_t room = CONFIG_SCHEMA_PAGE_BYTES - used - 2;
        int len = config_schema_write_item(items + used + (count > 0), room, &item, with_help);
        if (len < 0) {
            if (count > 0) break; // the page is full: this setting starts the next one
            free(items);
            websocket_add_error(response, "Setting description too large", "failed");
            return CMD_FAIL;
        }
        if (count > 0) items[used++] = ',';
        used += (size_t)len;
        count++;

        if (key_item != NULL) {
            offset = index;
            index = total - 1; // one setting was asked for and found: no "next"
        }
    }

    items[used++] = ']';
    items[used] = '\0';

    if (key_item != NULL && count == 0) {
        free(items);
        websocket_add_error(response, "No such setting", "not_found");
        return CMD_NOT_FOUND;
    }

    // A reply that lost a field to a failed allocation must not pass for a whole one: without
    // "next" a client would take the schema for complete.
    bool added = cJSON_AddNumberToObject(response, "total", total) != NULL &&
                 cJSON_AddNumberToObject(response, "offset", offset) != NULL &&
                 cJSON_AddNumberToObject(response, "count", count) != NULL &&
                 (index >= total || cJSON_AddNumberToObject(response, "next", index) != NULL);

    // The page is already JSON: hand the buffer to the reply as it is (cJSON frees it).
    if (!added) {
        free(items);
    } else if (json_add_owned(response, "items", items, true)) {
        return CMD_OK;
    }

    websocket_add_error(response, "Out of memory", "no_memory");
    return CMD_FAIL;
}

static const websocket_command_t cmd_config_schema_s = {
    .command = "configSchema",
    .func = &cmd_config_schema,
};

void api_register_config(void) {
    websocket_register_command(&cmd_config_schema_s);
    websocket_register_command(&cmd_config_list_s);
    websocket_register_command(&cmd_config_save_s);
    websocket_register_command(&cmd_config_set_s);
}