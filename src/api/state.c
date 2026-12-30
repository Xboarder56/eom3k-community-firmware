/**
 * Remote-control WebSocket commands added in 2.1.0-rc.5: device state snapshot, denial counter
 * reset, control lock, plugin listing and plugin remote events, and bound Bluetooth devices.
 */
#include "api/index.h"
#include "bluetooth_manager.h"
#include "calibration.h"
#include "config.h"
#include "data_logger.h"
#include "drivers/plugin_driver.h"
#include "eom-hal.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "orgasm_control.h"
#include "orgasm_detection.h"
#include "system/motor_output.h"
#include "system/sd_card_watch.h"
#include "system/accessory_link.h"
#include "system/action_manager.h"
#include "system/diagnostics.h"
#include "system/phone_link.h"
#include "system/websocket_handler.h"
#include "ui/control_lock.h"
#include "ui/knob_light.h"
#include "update_mode.h"
#include "util/inflation.h"
#include "util/name_cut.h"
#include "util/phone_policy.h"
#include "util/plugin_title.h"
#include "util/wall_clock.h"
#include "version.h"
#include "wifi_manager.h"
#include <ctype.h>
#include <string.h>
#include <time.h>

static const char* TAG = "api/state";

// Owned by the stats page, which counts denials while any page is open.
extern uint16_t edging_stats_page_get_denial_count(void);
extern void edging_stats_page_reset_denial_count(void);

// Plugins opt in to remote triggering by naming a handler with this prefix.
#define REMOTE_EVENT_PREFIX "remote_"
#define REMOTE_EVENT_NAME_MAX 24
// The most plugin names getState lists (plugins).
#define STATE_PLUGINS_MAX 16

/**
 * {"getState": {}}: one snapshot of everything a client needs to resync after connecting.
 * {"getState": {"resetControlGap": true}}: the same, then controlGapMaxMs starts afresh (the
 * reply has the values from before), so that one session can be measured on its own.
 */
static command_err_t cmd_get_state(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON_AddStringToObject(response, "runMode", orgasm_control_get_output_mode_str());
    cJSON_AddNumberToObject(response, "mode", orgasm_control_get_output_mode());
    cJSON_AddNumberToObject(response, "motor", motor_output_speed());
    cJSON_AddNumberToObject(response, "motorMax", Config.motor_max_speed);
    // A plugin's speed scale for automatic mode, percent; `motor` has it applied (2.1.3).
    cJSON_AddNumberToObject(response, "motorScale", orgasm_control_get_motor_scale());
    // A plugin's pulses of the motor output, or null; `motor` is the speed of their time on
    // (2.1.3).
    motor_output_pulse_t pulse = motor_output_pulse();
    cJSON* pulses = pulse.bpm > 0 ? cJSON_AddObjectToObject(response, "motorPulse") : NULL;
    if (pulses != NULL) {
        char by[NAME_CUT_PLUGIN_MAX + 1];
        orgasm_control_get_pulse_owner(by, sizeof(by));
        cJSON_AddNumberToObject(pulses, "bpm", pulse.bpm);
        cJSON_AddNumberToObject(pulses, "duty", pulse.duty);
        cJSON_AddStringToObject(pulses, "by", by);
    } else {
        cJSON_AddNullToObject(response, "motorPulse");
    }
    cJSON_AddNumberToObject(response, "arousal", orgasm_control_get_arousal());
    cJSON_AddNumberToObject(response, "threshold", orgasm_control_get_arousal_threshold_in_force());
    cJSON_AddNumberToObject(response, "pressure", orgasm_control_get_last_pressure());
    cJSON_AddNumberToObject(response, "denials", edging_stats_page_get_denial_count());
    cJSON_AddBoolToObject(response, "pluginControl", orgasm_control_is_plugin_control());
    // The plugins loaded, by name, in load order: at most STATE_PLUGINS_MAX, each cut to
    // NAME_CUT_PLUGIN_MAX bytes (pluginList has them all, whole). Then the one that took the
    // motor, or null (feature statePlugins, 2.1.1).
    cJSON* plugins = cJSON_AddArrayToObject(response, "plugins");
    if (plugins != NULL) {
        char name[NAME_CUT_PLUGIN_MAX + 1];
        // The names are copied into the reply before the read section ends (as pluginList).
        action_manager_read_begin();
        size_t count = action_manager_get_plugin_count();
        size_t added = 0;
        for (size_t i = 0; i < count && added < STATE_PLUGINS_MAX; i++) {
            mta_plugin_t* plugin = action_manager_get_plugin(i);
            if (plugin == NULL) continue;
            name_cut(name, sizeof(name), mta_plugin_get_name(plugin));
            cJSON* item = cJSON_CreateString(name);
            if (item == NULL) break;
            cJSON_AddItemToArray(plugins, item);
            added++;
        }
        action_manager_read_end();
    }
    char owner[NAME_CUT_PLUGIN_MAX + 1];
    if (orgasm_control_get_plugin_owner(owner, sizeof(owner)) > 0) {
        cJSON_AddStringToObject(response, "pluginControlBy", owner);
    } else {
        cJSON_AddNullToObject(response, "pluginControlBy");
    }
    // A stop (a client's, the STOP button) holds: plugins cannot take the motor until a user
    // action (2.1.1-dev.15).
    cJSON_AddBoolToObject(response, "stopLatched", orgasm_control_stop_latched());
    // The pressure sensor gives no readings and the motor was stopped for it (2.1.3).
    cJSON_AddBoolToObject(response, "sensorFault", orgasm_control_sensor_fault());
    cJSON_AddBoolToObject(response, "recording", data_logger_is_recording());
    // Rows the open (or last) recording lost because the card fell behind (2.1.1).
    cJSON_AddNumberToObject(response, "recordingDropped", data_logger_get_dropped());
    // Least free stack of the recording writer since power-on, bytes; 0 before the first (2.1.1).
    cJSON_AddNumberToObject(
        response, "recordingWriterStackMin", data_logger_get_writer_stack_min()
    );
    // An SD card was mounted at power-on (2.1.1-dev.15) and answered when it was last used (2.1.3).
    cJSON_AddBoolToObject(
        response, "sdCard", eom_hal_get_sd_size_bytes() > 0 && !sd_card_watch_gone()
    );
    // The open recording file (also while a stopped one is still being saved) and how long the
    // running one has been recording; null when there is none (2.1.1-dev.15).
    char recording_name[48];
    uint32_t elapsed_ms;
    if (data_logger_get_recording_name(recording_name, sizeof(recording_name))) {
        cJSON_AddStringToObject(response, "recordingName", recording_name);
    } else {
        cJSON_AddNullToObject(response, "recordingName");
    }
    if (data_logger_get_recording_elapsed_ms(&elapsed_ms)) {
        cJSON_AddNumberToObject(response, "recordingElapsedMs", elapsed_ms);
    } else {
        cJSON_AddNullToObject(response, "recordingElapsedMs");
    }
    // The clock: set at all (by a time server or setTime), and by a time server (SNTP).
    cJSON_AddBoolToObject(response, "timeValid", wall_clock_epoch_valid((int64_t)time(NULL)));
    cJSON_AddBoolToObject(response, "timeSynced", wifi_manager_time_synced());

    cJSON* lock = cJSON_AddObjectToObject(response, "lock");
    char lock_reason[CONTROL_LOCK_REASON_MAX];
    bool locked = control_lock_get(lock_reason, sizeof(lock_reason));
    cJSON_AddBoolToObject(lock, "locked", locked);
    cJSON_AddStringToObject(lock, "reason", lock_reason);

    cJSON* detect = cJSON_AddObjectToObject(response, "detection");
    cJSON_AddBoolToObject(detect, "armed", Config.od_detection_armed);
    cJSON_AddStringToObject(detect, "state", orgasm_detection_get_state_str());
    static const char* const OD_MODE_NAMES[] = { "auto", "rhythmic", "sustained", "series" };
    int od_mode = Config.od_mode;
    bool known = od_mode >= 0 && od_mode < (int)(sizeof(OD_MODE_NAMES) / sizeof(OD_MODE_NAMES[0]));
    cJSON_AddStringToObject(detect, "mode", known ? OD_MODE_NAMES[od_mode] : "");
    cJSON_AddStringToObject(detect, "source", orgasm_detection_get_last_source());

    // The last completed Calibrate since power-on, if there was one.
    calibration_summary_t calibration;
    if (calibration_get_summary(&calibration)) {
        cJSON* cal = cJSON_AddObjectToObject(response, "calibration");
        cJSON_AddNumberToObject(cal, "rest", calibration.rest);
        cJSON_AddNumberToObject(cal, "noise", calibration.noise);
        cJSON_AddNumberToObject(cal, "squeeze", calibration.squeeze);
        if (calibration.pickup >= 0) cJSON_AddNumberToObject(cal, "pickup", calibration.pickup);
        cJSON_AddNumberToObject(cal, "suggested", calibration.suggested);
        cJSON_AddBoolToObject(cal, "applied", calibration.applied);
    }

    // The knob light's colour, as the device last set it (ui/knob_light.h).
    char knob[8];
    knob_light_format(knob_light_get(), knob);
    cJSON_AddStringToObject(response, "knobLight", knob);

    // Pressure calibration (Limit Scaling): always present, also when off.
    cJSON* scale = cJSON_AddObjectToObject(response, "calScale");
    cJSON_AddBoolToObject(scale, "enabled", Config.cal_enabled);
    cJSON_AddNumberToObject(scale, "scalePermille", orgasm_control_get_cal_scale_permille());
    cJSON_AddNumberToObject(scale, "clench", Config.cal_clench);
    cJSON_AddNumberToObject(scale, "ref", Config.cal_ref_clench);
    cJSON_AddNumberToObject(scale, "rest", Config.cal_rest);
    cJSON_AddNumberToObject(scale, "noise", Config.cal_noise);

    // Inflation check (util/inflation.h): always present. percent is the last at-rest value (null
    // before the first); status "motor" while the motor runs or has just stopped.
    cJSON* inflation = cJSON_AddObjectToObject(response, "inflation");
    int inflation_percent = orgasm_control_get_inflation_percent();
    if (inflation_percent >= 0) {
        cJSON_AddNumberToObject(inflation, "percent", inflation_percent);
    } else {
        cJSON_AddNullToObject(inflation, "percent");
    }
    cJSON_AddNumberToObject(inflation, "target", Config.inflation_target_percent);
    cJSON_AddStringToObject(
        inflation, "status",
        inflation_status_name((inflation_status_t)orgasm_control_get_inflation_status())
    );

    cJSON_AddBoolToObject(response, "wifiOn", Config.wifi_on);
    cJSON_AddBoolToObject(response, "btOn", Config.bt_on);
    // 2.1.3: whether Bluetooth is actually running. btOn is the setting, which stays on when a
    // start failed (low memory, init error) and while Check for Updates has paused Bluetooth.
    cJSON_AddBoolToObject(response, "btRunning", bluetooth_manager_is_running());
    cJSON_AddNumberToObject(
        response, "freeHeap", heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
    );
    // Health (2.1.1-dev.15): the least free heap since power-on, the largest block one allocation
    // can get (the heap walks its free list for it, under its lock, for some microseconds), the
    // Wi-Fi signal (null unless connected) and why the device last started.
    cJSON_AddNumberToObject(
        response,
        "minFreeHeap",
        heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
    );
    cJSON_AddNumberToObject(
        response,
        "largestFreeBlock",
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
    );
    if (wifi_manager_get_status() == WIFI_MANAGER_CONNECTED) {
        int8_t rssi = wifi_manager_get_rssi();
        // -1 is wifi_manager_get_rssi()'s answer when the link has just dropped.
        if (rssi < 0 && rssi != -1) {
            cJSON_AddNumberToObject(response, "wifiRssi", rssi);
        } else {
            cJSON_AddNullToObject(response, "wifiRssi");
        }
    } else {
        cJSON_AddNullToObject(response, "wifiRssi");
    }
    cJSON_AddStringToObject(response, "resetReason", diagnostics_reset_reason());
    // The longest pause of the control loop since its first step (2.1.1-dev.15).
    uint32_t gap_ms, gap_at_ms;
    diagnostics_control_gap(&gap_ms, &gap_at_ms);
    cJSON_AddNumberToObject(response, "controlGapMaxMs", gap_ms);
    cJSON_AddNumberToObject(response, "controlGapMaxAt", gap_at_ms);
    // The same of the plugin task's passes: how long a toy's write can have waited to be sent (2.1.3).
    diagnostics_plugin_gap(&gap_ms, &gap_at_ms);
    cJSON_AddNumberToObject(response, "pluginGapMaxMs", gap_ms);
    cJSON_AddNumberToObject(response, "pluginGapMaxAt", gap_at_ms);
    // The least free stack since power-on, bytes, per task; null for one not started.
    int32_t main_free, plugin_free, httpd_free;
    diagnostics_stacks(&main_free, &plugin_free, &httpd_free);
    cJSON* stacks = cJSON_AddObjectToObject(response, "stacks");
    if (stacks != NULL) {
        const int32_t values[] = { main_free, plugin_free, httpd_free };
        static const char* const names[] = { "main", "plugin", "httpd" };
        for (size_t i = 0; i < 3; i++) {
            if (values[i] < 0) {
                cJSON_AddNullToObject(stacks, names[i]);
            } else {
                cJSON_AddNumberToObject(stacks, names[i], values[i]);
            }
        }
    }
    // The core each task is bound to (doc/IDF61.md, "Tasks and cores"): main and plugin 1, httpd 0.
    int8_t main_core, plugin_core, httpd_core;
    diagnostics_cores(&main_core, &plugin_core, &httpd_core);
    cJSON* cores = cJSON_AddObjectToObject(response, "cores");
    if (cores != NULL) {
        const int8_t values[] = { main_core, plugin_core, httpd_core };
        static const char* const names[] = { "main", "plugin", "httpd" };
        for (size_t i = 0; i < 3; i++) {
            if (values[i] == DIAGNOSTICS_CORE_NONE) {
                cJSON_AddNullToObject(cores, names[i]);
            } else {
                cJSON_AddNumberToObject(cores, names[i], values[i]);
            }
        }
    }
    // How busy the two cores are, and the two tasks on core 1 (2.1.3); null until it is known.
    cpu_use_t use;
    if (diagnostics_cpu(&use)) {
        cJSON* cpu = cJSON_AddObjectToObject(response, "cpu");
        if (cpu != NULL) {
            static const char* const names[CPU_USE_COUNT][2] = {
                [CPU_USE_CORE0] = { "core0", "core0Max" },
                [CPU_USE_CORE1] = { "core1", "core1Max" },
                [CPU_USE_MAIN] = { "main", "mainMax" },
                [CPU_USE_PLUGIN] = { "plugin", "pluginMax" },
            };
            for (size_t i = 0; i < CPU_USE_COUNT; i++) {
                cJSON_AddNumberToObject(cpu, names[i][0], use.now[i]);
                cJSON_AddNumberToObject(cpu, names[i][1], use.most[i]);
            }
        }
    } else {
        cJSON_AddNullToObject(response, "cpu");
    }
    if (cJSON_IsObject(command) && cJSON_IsTrue(cJSON_GetObjectItem(command, "resetControlGap"))) {
        diagnostics_control_gap_reset();
    }
    // Readings this connection missed because it or the device could not keep up (2.1.1).
    if (client != NULL) cJSON_AddNumberToObject(response, "readingsDropped", client->readings_dropped);
    cJSON_AddNumberToObject(response, "readingsSkipped", websocket_readings_skipped());
    // Who else is here (2.1.1, feature clientList): WebSocket connections and a phone connected
    // over Phone Link, and readings subscribers.
    cJSON_AddNumberToObject(
        response, "clients", websocket_client_count() + (phone_link_connected() ? 1 : 0)
    );
    cJSON_AddNumberToObject(response, "readingsSubscribers", websocket_readings_subscriber_count());
    cJSON_AddStringToObject(response, "fwVersion", EOM_VERSION);
    cJSON_AddNumberToObject(response, "millis", esp_timer_get_time() / 1000);
    // Phone Link (doc/BLE.md 11.1). Read over the link, it clears the broadcast-dropped flag.
    phone_link_add_state(response);
    phone_link_state_read(client);
    return CMD_OK;
}

static const websocket_command_t cmd_get_state_s = {
    .command = "getState",
    .func = &cmd_get_state,
};

/**
 * {"clientList": {}} -> {"clientList": {"clients": [{"id", "you", "ip", "port", "connectedMs",
 * "readingsHz", "events", "readingsDropped", "lastCommandAgoMs"}]}}: every WebSocket connection.
 */
static command_err_t cmd_client_list(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (client == NULL) return CMD_NOT_FOUND;

    cJSON* clients = cJSON_AddArrayToObject(response, "clients");
    if (clients == NULL || !websocket_add_client_list(clients, client)) {
        cJSON_DeleteItemFromObject(response, "clients");
        websocket_add_error(response, "Out of memory", "no_memory");
        return CMD_FAIL;
    }
    return CMD_OK;
}

static const websocket_command_t cmd_client_list_s = {
    .command = "clientList",
    .func = &cmd_client_list,
};

/**
 * {"phoneName": {"name": "Pixel 8"}} -> {"phoneName": {"name": "Pixel 8"}}: what the connected phone is
 * called in Paired Phones if its own name cannot be read. The reply has it as cleaned up, never the name that was read.
 * Phone Link only: a phone names itself.
 */
static command_err_t cmd_phone_name(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (client == NULL || client->transport != WS_TRANSPORT_BLE) {
        websocket_add_error(response, PHONE_ERR_ONLY_OVER_BLE_TEXT, PHONE_ERR_ONLY_OVER_BLE_CODE);
        return CMD_FAIL;
    }
    cJSON* item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "name") : NULL;
    if (!cJSON_IsString(item) || item->valuestring == NULL) return CMD_ARG_ERR;

    char name[PHONE_NAME_MAX + 1];
    phone_policy_name(item->valuestring, name);
    if (!phone_link_set_name(client, name)) return CMD_FAIL;
    cJSON_AddStringToObject(response, "name", name);
    return CMD_OK;
}

static const websocket_command_t cmd_phone_name_s = {
    .command = "phoneName",
    .func = &cmd_phone_name,
};

/**
 * {"resetDenials": {}}: same as "Reset Denial Count" on the device.
 */
static command_err_t
cmd_reset_denials(cJSON* command, cJSON* response, websocket_client_t* client) {
    edging_stats_page_reset_denial_count();
    cJSON_AddNumberToObject(response, "denials", edging_stats_page_get_denial_count());
    return CMD_OK;
}

static const websocket_command_t cmd_reset_denials_s = {
    .command = "resetDenials",
    .func = &cmd_reset_denials,
};

/**
 * {"setLock": {"locked": true, "reason": "Session running"}} or {"setLock": {"locked": false}}.
 * Locks the device buttons and encoder. Holding BACK+OK for 5 seconds always unlocks.
 */
static command_err_t cmd_set_lock(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (!cJSON_IsObject(command)) return CMD_ARG_ERR;

    cJSON* locked = cJSON_GetObjectItem(command, "locked");
    if (!cJSON_IsBool(locked)) return CMD_ARG_ERR;

    // During an update a lock can only be taken off: with it, nobody could leave the Update menu.
    if (cJSON_IsTrue(locked) && update_mode_active()) {
        websocket_add_error(response, "Firmware update in progress", "updating");
        return CMD_FAIL;
    }

    if (cJSON_IsTrue(locked)) {
        cJSON* reason = cJSON_GetObjectItem(command, "reason");
        const char* reason_str =
            (cJSON_IsString(reason) && reason->valuestring) ? reason->valuestring : "Remote lock";
        if (client != NULL && client->transport == WS_TRANSPORT_BLE) {
            // Released when the phone's link is lost (doc/BLE.md 10).
            control_lock_engage_owned(reason_str, PHONE_LINK_LOCK_OWNER);
            phone_link_lock_command(client, true);
        } else {
            control_lock_engage(reason_str);
        }
    } else {
        control_lock_release();
    }

    char lock_reason[CONTROL_LOCK_REASON_MAX];
    bool now_locked = control_lock_get(lock_reason, sizeof(lock_reason));
    cJSON_AddBoolToObject(response, "locked", now_locked);
    cJSON_AddStringToObject(response, "reason", lock_reason);
    return CMD_OK;
}

static const websocket_command_t cmd_set_lock_s = {
    .command = "setLock",
    .func = &cmd_set_lock,
    .during_update = true,
};

/**
 * {"pluginList": {}}: loaded plugins. With {"details": true} also what an updater compares: each
 * plugin's permissions and the number of its warning (util/plugin_about.h). Only on request: over
 * Bluetooth a reply has 4 KB at most.
 */
static command_err_t cmd_plugin_list(cJSON* command, cJSON* response, websocket_client_t* client) {
    bool details = cJSON_IsObject(command) && cJSON_IsTrue(cJSON_GetObjectItem(command, "details"));
    cJSON* plugins = cJSON_AddArrayToObject(response, "plugins");
    if (plugins == NULL) {
        // Nowhere to put them: each entry would stay in memory for good.
        websocket_add_error(response, "Out of memory", "no_memory");
        return CMD_FAIL;
    }
    // The strings are copied into the reply before the read section ends.
    action_manager_read_begin();
    size_t count = action_manager_get_plugin_count();

    for (size_t i = 0; i < count; i++) {
        mta_plugin_t* plugin = action_manager_get_plugin(i);
        if (plugin == NULL) continue;

        const char* name = mta_plugin_get_name(plugin);
        const char* display = plugin_title(mta_plugin_get_display_name(plugin), name);
        const char* type = mta_plugin_get_type(plugin);
        const char* description = mta_plugin_get_description(plugin);

        cJSON* entry = cJSON_CreateObject();
        if (entry == NULL) {
            action_manager_read_end();
            return CMD_FAIL;
        }
        cJSON_AddStringToObject(entry, "name", name ? name : "");
        cJSON_AddStringToObject(entry, "displayName", display);
        const plugin_about_t* about = action_manager_get_plugin_about(plugin);
        cJSON_AddStringToObject(entry, "version", about->version);
        cJSON_AddStringToObject(entry, "type", type ? type : "");
        cJSON_AddStringToObject(entry, "description", description ? description : "");
        // From the plugin's config block, which does not change while it is loaded (its values
        // do, on the main task: pluginConfig reads them there).
        cJSON_AddBoolToObject(entry, "hasSettings", mta_plugin_has_config_schema(plugin));
        if (details) {
            cJSON* permissions = cJSON_Duplicate(mta_plugin_get_permissions(plugin), true);
            if (permissions == NULL) permissions = cJSON_CreateArray();
            if (!cJSON_AddItemToObject(entry, "permissions", permissions)) cJSON_Delete(permissions);
            cJSON_AddStringToObject(entry, "warningId", about->warning_id);
            if (action_manager_plugin_removed(plugin)) cJSON_AddTrueToObject(entry, "removed");
        }
        cJSON_AddItemToArray(plugins, entry);
    }
    action_manager_read_end();

    // The start-up guard's plugin, if it kept one from loading at this boot.
    const char* reason = NULL;
    bool turned_off = false;
    const char* skipped = action_manager_get_skipped_plugin(&reason, &turned_off);
    if (skipped != NULL) {
        cJSON* list = cJSON_AddArrayToObject(response, "skipped");
        cJSON* entry = cJSON_CreateObject();
        if (list == NULL || entry == NULL) {
            cJSON_Delete(entry);
            return CMD_FAIL;
        }
        cJSON_AddStringToObject(entry, "path", skipped + strlen(eom_hal_get_sd_mount_point()));
        cJSON_AddStringToObject(entry, "reason", reason);
        cJSON_AddBoolToObject(entry, "turnedOff", turned_off);
        cJSON_AddItemToArray(list, entry);
    }

    return CMD_OK;
}

static const websocket_command_t cmd_plugin_list_s = {
    .command = "pluginList",
    .func = &cmd_plugin_list,
};

/**
 * {"mark": N}, {"mark": {"id": N}} or {"mark": true}: write mark N (1 to 9, default 1) into the
 * running SD-card recording. Replies {"id": N, "recording": bool}; with no recording open nothing
 * is written and recording is false. Subscribers to streamEvents get a "mark" event either way.
 */
static command_err_t cmd_mark(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* id_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "id") : command;
    int id = 1;

    if (cJSON_IsNumber(id_item)) {
        double value = id_item->valuedouble;
        if (!(value >= 1 && value <= 9) || value != (double)(int)value) return CMD_ARG_ERR;
        id = (int)value;
    } else if (cJSON_IsObject(command) ? id_item != NULL
                                       : !(cJSON_IsTrue(command) || cJSON_IsNull(command))) {
        // An "id" that is not a number, or a bare value that is neither a number, true nor null.
        return CMD_ARG_ERR;
    }

    cJSON_AddNumberToObject(response, "id", id);
    cJSON_AddBoolToObject(response, "recording", data_logger_mark((uint8_t)id));
    return CMD_OK;
}

static const websocket_command_t cmd_mark_s = {
    .command = "mark",
    .func = &cmd_mark,
};

static void add_calibrate_status(cJSON* response) {
    calibration_status_t st;
    calibration_get_status(&st);

    cJSON_AddStringToObject(response, "phase", calibration_phase_name(st.phase));
    cJSON_AddBoolToObject(response, "scaleRun", st.scale_run);
    cJSON_AddBoolToObject(response, "pending", st.request_pending);
    if (st.phase == CALIBRATE_REST || st.phase == CALIBRATE_SQUEEZE) {
        cJSON_AddNumberToObject(response, "squeezes", st.squeezes);
        cJSON_AddNumberToObject(response, "remainingMs", (double)st.remaining_ms);
    }
    if (st.phase == CALIBRATE_SQUEEZE) {
        cJSON_AddNumberToObject(response, "rise", st.rise);
        cJSON_AddNumberToObject(response, "riseNeeded", st.rise_needed);
        static const char* const prompts[] = { "clench", "hold", "relax", "tooFast" };
        if (st.prompt >= 0 && st.prompt < (int)(sizeof(prompts) / sizeof(prompts[0]))) {
            cJSON_AddStringToObject(response, "prompt", prompts[st.prompt]);
        }
    }
    if (st.phase == CALIBRATE_FAILED) {
        cJSON_AddStringToObject(response, "failure", calibration_failure_name(st.failure));
    }
    if (st.phase == CALIBRATE_RESULT) {
        const calibrate_result_t* r = &st.result;
        cJSON* result = cJSON_AddObjectToObject(response, "result");
        cJSON_AddNumberToObject(result, "rest", r->rest);
        cJSON_AddNumberToObject(result, "noise", r->noise_rest);
        cJSON_AddNumberToObject(result, "squeeze", r->squeeze);
        cJSON_AddNumberToObject(result, "smallest", r->smallest);
        cJSON_AddNumberToObject(result, "largest", r->largest);
        cJSON_AddNumberToObject(result, "maxReading", r->max_reading);
        if (st.scale_run) {
            cJSON_AddNumberToObject(result, "scalePermille", r->scale_permille);
            cJSON_AddStringToObject(result, "reject", calibration_reject_name(r->reject));
        } else {
            cJSON_AddNumberToObject(result, "suggested", r->suggested);
            cJSON_AddNumberToObject(result, "limit", orgasm_control_get_arousal_threshold());
            // The "!" lines of the device's result.
            cJSON* warnings = cJSON_AddArrayToObject(result, "warnings");
            const struct {
                bool on;
                const char* name;
            } list[] = {
                { r->not_counted, "not_counted" },
                { r->near_ceiling, "near_ceiling" },
                { r->noise_high, "noise_high" },
                { st.detector_busy, "detector_busy" },
            };
            for (size_t i = 0; warnings != NULL && i < sizeof(list) / sizeof(list[0]); i++) {
                if (list[i].on) cJSON_AddItemToArray(warnings, cJSON_CreateString(list[i].name));
            }
        }
        cJSON_AddBoolToObject(result, "applied", st.applied);
    }
    cJSON_AddBoolToObject(response, "enabled", Config.cal_enabled);
    cJSON_AddNumberToObject(response, "scalePermille", orgasm_control_get_cal_scale_permille());
}

static command_err_t calibrate_refused(cJSON* response, calibrate_failure_t failure) {
    switch (failure) {
    case CALIBRATE_FAIL_UPDATING:
        websocket_add_error(response, "An update is running", "updating");
        break;
    case CALIBRATE_FAIL_NOT_MANUAL:
        websocket_add_error(response, "Switch to manual mode first", "not_manual");
        break;
    case CALIBRATE_FAIL_MOTOR_ON:
        websocket_add_error(response, "Turn the motor off first", "motor_on");
        break;
    case CALIBRATE_FAIL_LOCKED:
        websocket_add_error(response, "The controls are locked", "locked");
        break;
    case CALIBRATE_FAIL_INSTALLING:
        websocket_add_error(response, "A plugin is being installed", "installing");
        break;
    case CALIBRATE_FAIL_NO_READINGS:
        websocket_add_error(response, "The pressure sensor gives no readings", "no_readings");
        break;
    default: websocket_add_error(response, "Cannot calibrate now", "failed"); break;
    }
    return CMD_FAIL;
}

/**
 * {"calibrate": {"action": "start" | "abort" | "apply" | "status" | "setReference"}}: the
 * pressure calibration (Limit Scaling, cal_enabled). With Limit Scaling off, "start" with
 * "plain": true runs the plain Calibrate Limit, and "apply" with "limit": N, the suggestion the
 * client showed, sets it. A client says which one it means, so that a setting changed in between
 * never makes it start or apply the other. start, abort and apply are carried out by
 * the control loop at its next step (calibration.h); the reply does not wait for that and has the
 * state as it was ("pending": true). A client polls "status" (or getState's calScale).
 */
static command_err_t cmd_calibrate(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* action_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "action") : NULL;
    if (!cJSON_IsString(action_item)) return CMD_ARG_ERR;
    const char* action = action_item->valuestring;

    calibration_status_t st;
    calibration_get_status(&st);
    bool measuring = st.phase == CALIBRATE_REST || st.phase == CALIBRATE_SQUEEZE ||
                     st.phase == CALIBRATE_MOTOR_ASK || st.phase == CALIBRATE_MOTOR_RUN;

    if (!strcmp(action, "status")) {
        add_calibrate_status(response);
        return CMD_OK;
    }

    if (!strcmp(action, "abort")) {
        if (st.phase != CALIBRATE_OFF && !calibration_request(CALIBRATION_REQUEST_ABORT)) {
            websocket_add_error(response, "An earlier request is still waiting", "busy");
            return CMD_FAIL;
        }
        add_calibrate_status(response);
        return CMD_OK;
    }

    bool start = !strcmp(action, "start");
    cJSON* limit = !strcmp(action, "apply") ? cJSON_GetObjectItem(command, "limit") : NULL;
    if (limit != NULL && !cJSON_IsNumber(limit)) return CMD_ARG_ERR;
    bool plain = limit != NULL || (start && cJSON_IsTrue(cJSON_GetObjectItem(command, "plain")));

    if (plain && Config.cal_enabled) {
        websocket_add_error(response, "Limit Scaling (cal_enabled) is on", "cal_enabled");
        return CMD_FAIL;
    }
    if (!plain && !Config.cal_enabled) {
        websocket_add_error(response, "Limit Scaling (cal_enabled) is off", "cal_disabled");
        return CMD_FAIL;
    }

    if (start) {
        calibrate_failure_t blocked = calibration_client_blocked(!plain);
        if (blocked != CALIBRATE_FAIL_NONE) return calibrate_refused(response, blocked);
        // It would begin by itself when the wait is over, up to 42 s later.
        if (accessory_link_waits()) {
            websocket_add_error(response, ACCESSORY_LINK_WAITS_TEXT, "busy");
            return CMD_FAIL;
        }
        if (measuring || !calibration_request(
                             plain ? CALIBRATION_REQUEST_START_LIMIT : CALIBRATION_REQUEST_START
                         )) {
            websocket_add_error(response, "A calibration is running", "busy");
            return CMD_FAIL;
        }
    } else if (plain) {
        // As the device's APPLY, which a locked screen does not take.
        if (control_lock_is_locked()) return calibrate_refused(response, CALIBRATE_FAIL_LOCKED);
        if (st.phase != CALIBRATE_RESULT || st.scale_run || st.applied ||
            st.result.suggested != limit->valueint) {
            websocket_add_error(response, "No such result to apply", "no_result");
            return CMD_FAIL;
        }
        if (!calibration_request_limit(limit->valueint)) {
            websocket_add_error(response, "An earlier request is still waiting", "busy");
            return CMD_FAIL;
        }
    } else if (!strcmp(action, "apply")) {
        if (st.phase != CALIBRATE_RESULT || !st.scale_run ||
            st.result.reject != CALIBRATE_REJECT_NONE || st.applied) {
            websocket_add_error(response, "No usable result to apply", "no_result");
            return CMD_FAIL;
        }
        if (!calibration_request(CALIBRATION_REQUEST_APPLY)) {
            websocket_add_error(response, "An earlier request is still waiting", "busy");
            return CMD_FAIL;
        }
    } else if (!strcmp(action, "setReference")) {
        if (!calibration_set_reference()) {
            websocket_add_error(response, "No calibration yet", "no_calibration");
            return CMD_FAIL;
        }
    } else {
        return CMD_ARG_ERR;
    }

    add_calibrate_status(response);
    return CMD_OK;
}

static const websocket_command_t cmd_calibrate_s = {
    .command = "calibrate",
    .func = &cmd_calibrate,
};

// The control task carries a request out at its next step, within a control step. A start then
// waits for the writer to open the file, a stop for it to save, up to 1 s of this.
#define RECORDING_REQUEST_TIMEOUT_MS 3000

/**
 * {"recordingStart": {}} and {"recordingStop": {}}: start or stop the SD-card recording, like
 * "Start Recording" and "Stop Recording" in the Edging Menu but without a message on the screen.
 * Replies {"recording": bool} and the recording's "name": the one now open after a start, the one
 * closed by a stop. Starting while recording, or stopping while not, changes nothing. A stop that
 * closed a recording adds "dropped" and "writerStackFree" once its writer has saved, or else
 * "saving": true. A start whose writer has not opened the file yet (a slow card) has
 * "starting": true and no name.
 */
static command_err_t recording_request(bool start, cJSON* response) {
    // It would wait for the control task in vain, and every client's stop with it.
    if (accessory_link_waits()) {
        websocket_add_error(response, ACCESSORY_LINK_WAITS_TEXT, "busy");
        return CMD_FAIL;
    }
    data_logger_reply_t reply;
    data_logger_result_t result =
        data_logger_request(start, RECORDING_REQUEST_TIMEOUT_MS, &reply);

    // A failed open ends the recording at the control task's next step, maybe after this.
    cJSON_AddBoolToObject(
        response, "recording", data_logger_is_recording() && result != DATA_LOGGER_OPEN_FAILED
    );
    if (reply.name[0] != '\0') cJSON_AddStringToObject(response, "name", reply.name);
    if (reply.starting) cJSON_AddBoolToObject(response, "starting", true);
    if (reply.closed && reply.saving) {
        cJSON_AddBoolToObject(response, "saving", true);
    } else if (reply.closed) {
        // About the recording just closed, now that its writer has ended.
        cJSON_AddNumberToObject(response, "dropped", reply.dropped);
        cJSON_AddNumberToObject(response, "writerStackFree", reply.writer_stack_free);
    }

    switch (result) {
    case DATA_LOGGER_OK: return CMD_OK;
    case DATA_LOGGER_NO_SD: websocket_add_error(response, "No SD card", "no_sd"); break;
    case DATA_LOGGER_OPEN_FAILED:
        websocket_add_error(response, "Cannot open a recording file", "open_failed");
        break;
    case DATA_LOGGER_SAVE_FAILED:
        websocket_add_error(response, "The recording could not be saved completely", "save_failed");
        break;
    case DATA_LOGGER_SAVING:
        websocket_add_error(
            response, "The last recording is still being saved; try again shortly", "saving"
        );
        break;
    case DATA_LOGGER_TIMEOUT:
        websocket_add_error(
            response, "The device did not get to the request in time; it is not carried out",
            "timeout"
        );
        break;
    }
    return CMD_FAIL;
}

static command_err_t
cmd_recording_start(cJSON* command, cJSON* response, websocket_client_t* client) {
    return recording_request(true, response);
}

static const websocket_command_t cmd_recording_start_s = {
    .command = "recordingStart",
    .func = &cmd_recording_start,
};

static command_err_t
cmd_recording_stop(cJSON* command, cJSON* response, websocket_client_t* client) {
    return recording_request(false, response);
}

static const websocket_command_t cmd_recording_stop_s = {
    .command = "recordingStop",
    .func = &cmd_recording_stop,
};

static bool _valid_event_suffix(const char* s) {
    size_t len = strlen(s);
    if (len == 0 || len > REMOTE_EVENT_NAME_MAX) return false;
    for (size_t i = 0; i < len; i++) {
        if (!(islower((unsigned char)s[i]) || isdigit((unsigned char)s[i]) || s[i] == '_')) {
            return false;
        }
    }
    return true;
}

/**
 * {"pluginEvent": {"plugin": "smart-lock", "event": "release", "value": 0}} runs the plugin's
 * "remote_release" handler. Only handlers named remote_* can be triggered, so a plugin decides
 * what is remotely callable. Feature plugins only (not ble_driver plugins).
 */
static command_err_t
cmd_plugin_event(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (!cJSON_IsObject(command)) return CMD_ARG_ERR;

    cJSON* plugin_name = cJSON_GetObjectItem(command, "plugin");
    cJSON* event = cJSON_GetObjectItem(command, "event");
    cJSON* value = cJSON_GetObjectItem(command, "value");

    if (!cJSON_IsString(plugin_name) || !cJSON_IsString(event) || event->valuestring == NULL ||
        !_valid_event_suffix(event->valuestring)) {
        return CMD_ARG_ERR;
    }

    char handler[sizeof(REMOTE_EVENT_PREFIX) + REMOTE_EVENT_NAME_MAX];
    snprintf(handler, sizeof(handler), REMOTE_EVENT_PREFIX "%s", event->valuestring);

    cJSON_AddStringToObject(response, "plugin", plugin_name->valuestring);
    cJSON_AddStringToObject(response, "event", handler);

    int arg = cJSON_IsNumber(value) ? value->valueint : 0;
    // The plugin found must not be freed (replaced by pluginInstall) before its event has run.
    action_manager_read_begin();
    mta_plugin_t* plugin = action_manager_find_plugin(plugin_name->valuestring);
    int rc = plugin != NULL ? action_manager_invoke_plugin_event(plugin, handler, arg) : 0;
    action_manager_read_end();

    if (plugin == NULL) {
        cJSON_AddStringToObject(response, "error", "plugin not loaded");
        return CMD_ARG_ERR;
    }

    ESP_LOGI(TAG, "pluginEvent %s.%s(%d) => %d", plugin_name->valuestring, handler, arg, rc);

    if (rc == -2) {
        cJSON_AddStringToObject(response, "error", "driver plugins cannot take remote events");
        return CMD_ARG_ERR;
    } else if (rc == -1) {
        cJSON_AddStringToObject(response, "error", "plugin has no handler for this event");
        return CMD_ARG_ERR;
    }

    cJSON_AddBoolToObject(response, "handled", true);
    cJSON_AddNumberToObject(response, "status", rc);
    return rc == 0 ? CMD_OK : CMD_FAIL;
}

static const websocket_command_t cmd_plugin_event_s = {
    .command = "pluginEvent",
    .func = &cmd_plugin_event,
};

/**
 * {"getDevices": {}}: Bluetooth devices currently bound to a driver plugin.
 */
static command_err_t cmd_get_devices(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* devices = cJSON_AddArrayToObject(response, "devices");
    plugin_driver_list_devices(devices);
    return CMD_OK;
}

static const websocket_command_t cmd_get_devices_s = {
    .command = "getDevices",
    .func = &cmd_get_devices,
};

void api_register_state(void) {
    websocket_register_command(&cmd_get_state_s);
    websocket_register_command(&cmd_client_list_s);
    websocket_register_command(&cmd_phone_name_s);
    websocket_register_command(&cmd_reset_denials_s);
    websocket_register_command(&cmd_mark_s);
    websocket_register_command(&cmd_calibrate_s);
    websocket_register_command(&cmd_recording_start_s);
    websocket_register_command(&cmd_recording_stop_s);
    websocket_register_command(&cmd_set_lock_s);
    websocket_register_command(&cmd_plugin_list_s);
    websocket_register_command(&cmd_plugin_event_s);
    websocket_register_command(&cmd_get_devices_s);
}
