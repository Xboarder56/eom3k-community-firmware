#include "api/broadcast.h"
#include "cJSON.h"
#include "config_defs.h"
#include "eom-hal.h"
#include "orgasm_control.h"
#include "orgasm_detection.h"
#include "system/event_manager.h"
#include "system/motor_output.h"
#include "system/phone_link.h"
#include "system/websocket_handler.h"
#include "ui/knob_light.h"
#include "util/json_text.h"
#include "wifi_manager.h"
#include <ctype.h>
#include <esp_timer.h>
#include <string.h>

// Denials counted since boot (or since "Reset Denial Count"), as shown on the device screen.
extern uint16_t edging_stats_page_get_denial_count(void);

static void _config_list_text(json_text_t* text, void* arg) {
    json_text_open(text);
    json_text_name(text, "configList");
    json_text_open(text);
    config_text_write(text, &Config);
    const char* not_saved = config_not_saved();
    if (not_saved != NULL) json_text_string(text, "notSaved", not_saved);
    json_text_close(text);
    json_text_close(text);
}

void api_broadcast_config(void) {
    websocket_broadcast_text(
        _config_list_text, NULL, WS_BROADCAST_SYSTEM | WS_BROADCAST_NOT_PHONE
    );
}

// What a readings frame says, read once: the text is made in two passes, the first to measure it.
typedef struct {
    uint16_t pressure, average, arousal, denials;
    uint16_t pulse_bpm; // a plugin's pulses of the motor, 0 for none
    uint8_t motor;
    int64_t millis;
    const char *run_mode, *detect_state;
    bool stop_latched, rhythmic;
    uint8_t peaks;
    long baseline, sustained_ms;
    uint16_t interval_ms;
    orgasm_control_sample_info_t sample;
} readings_t;

static void _readings_text(json_text_t* text, void* arg) {
    const readings_t* r = (const readings_t*)arg;
    json_text_open(text);
    json_text_name(text, "readings");
    json_text_open(text);

    json_text_int(text, "pressure", r->pressure);
    json_text_int(text, "pavg", r->average);
    json_text_int(text, "motor", r->motor);
    if (r->pulse_bpm > 0) json_text_int(text, "motorPulse", r->pulse_bpm);
    json_text_int(text, "arousal", r->arousal);
    json_text_int(text, "denials", r->denials);
    json_text_int(text, "millis", r->millis);

    // Everything around this is deprecated and should be moved into its own broadcast.
    json_text_string(text, "runMode", r->run_mode);
    // A stop holds (2.1.1-dev.15; the device's STOP button too since 2.1.3).
    json_text_bool(text, "stopLatched", r->stop_latched);

    // Orgasm detection state
    json_text_string(text, "detectState", r->detect_state);
    json_text_int(text, "detectBaseline", r->baseline);
    json_text_int(text, "detectPeakCount", r->peaks);
    json_text_int(text, "detectSustainedMs", r->sustained_ms);
    json_text_int(text, "detectLastIntervalMs", r->interval_ms);

    // The rest of what a recording row holds, and which control sample this is (2.1.1).
    json_text_int(text, "threshold", r->sample.threshold);
    json_text_string(text, "detectMode", r->rhythmic ? "R" : "S");
    json_text_int(text, "seq", r->sample.seq);
    json_text_int(text, "sampleMs", r->sample.sample_ms);
    json_text_string(text, "ctl", r->sample.ctl);
    json_text_int(text, "ctlLeftMs", r->sample.ctl_left_ms);
    json_text_int(text, "trough", r->sample.trough);

    json_text_close(text);
    json_text_close(text);
}

void api_broadcast_readings(void) {
    readings_t readings = {
        .pressure = orgasm_control_get_last_pressure(),
        .average = orgasm_control_get_average_pressure(),
        .pulse_bpm = motor_output_pulse().bpm,
        .motor = motor_output_speed(),
        .arousal = orgasm_control_get_arousal(),
        .denials = edging_stats_page_get_denial_count(),
        .millis = esp_timer_get_time() / 1000,
        .run_mode = orgasm_control_get_output_mode_str(),
        .stop_latched = orgasm_control_stop_latched(),
        .detect_state = orgasm_detection_get_state_str(),
        .baseline = orgasm_detection_get_baseline(),
        .peaks = orgasm_detection_get_peak_count(),
        .sustained_ms = orgasm_detection_get_sustained_ms(),
        .interval_ms = orgasm_detection_get_last_interval_ms(),
        .rhythmic = orgasm_detection_last_was_rhythmic(),
    };
    // The sample's number, time, limit, low point and control state are one snapshot.
    orgasm_control_get_sample_info(&readings.sample);

    // Short of memory, this reading is skipped; the next one follows shortly.
    websocket_broadcast_text(_readings_text, &readings, WS_BROADCAST_READINGS);
}

static bool _add_number(cJSON* object, const char* name, double value) {
    return cJSON_AddNumberToObject(object, name, value) != NULL;
}

static bool _add_string(cJSON* object, const char* name, const char* value) {
    return cJSON_AddStringToObject(object, name, value) != NULL;
}

void api_add_storage_status(cJSON* root) {
    long long size = eom_hal_get_sd_size_bytes();
    if (size < 0) size = 0;

    // size in MB as documented; sizeBytes added for exact values.
    cJSON_AddNumberToObject(root, "size", (double)(size / 1000000LL));
    cJSON_AddNumberToObject(root, "sizeBytes", (double)size);
    cJSON_AddStringToObject(root, "type", "");
}

void api_add_network_status(cJSON* root) {
    bool connected = wifi_manager_get_status() == WIFI_MANAGER_CONNECTED;

    cJSON_AddStringToObject(root, "ssid", Config.wifi_ssid);
    // ip "" and rssi -1 when not connected (the values every earlier version always sent).
    cJSON_AddStringToObject(root, "ip", connected ? wifi_manager_get_local_ip() : "");
    cJSON_AddNumberToObject(root, "rssi", connected ? wifi_manager_get_rssi() : -1);
    cJSON_AddBoolToObject(root, "connected", connected);
}

void api_broadcast_network_status(void) {
    cJSON* payload = cJSON_CreateObject();
    cJSON* root = cJSON_AddObjectToObject(payload, "wifiStatus");
    api_add_network_status(root);

    websocket_broadcast(payload, WS_BROADCAST_SYSTEM);
    cJSON_Delete(payload);
}

/**
 * Event names on the wire match the plugin event names: "EVT_ORGASM_DENIAL" -> "orgasm_denial".
 */
static void _on_device_event(
    const char* event, EVENT_HANDLER_ARG_TYPE event_arg_ptr, int event_arg_int,
    EVENT_HANDLER_ARG_TYPE handler_arg
) {
    char name[32];
    size_t i = 0;
    const char* src = strncmp(event, "EVT_", 4) ? event : event + 4;

    for (; src[i] != '\0' && i < sizeof(name) - 1; i++) {
        name[i] = tolower((unsigned char)src[i]);
    }
    name[i] = '\0';

    cJSON* payload = cJSON_CreateObject();
    cJSON* root = cJSON_AddObjectToObject(payload, "event");
    cJSON_AddStringToObject(root, "name", name);
    cJSON_AddNumberToObject(root, "value", event_arg_int);
    cJSON_AddNumberToObject(root, "millis", esp_timer_get_time() / 1000);

    if (!strcmp(event, EVT_MODE_SET)) {
        cJSON_AddStringToObject(root, "runMode", orgasm_control_get_output_mode_str());
    } else if (!strcmp(event, EVT_ORGASM_DENIAL)) {
        // Set only while the control loop dispatches its denial, which is when this runs.
        const char* reason = orgasm_control_get_denial_reason();
        if (reason != NULL) cJSON_AddStringToObject(root, "reason", reason);
    } else if (!strcmp(event, EVT_ORGASM_START)) {
        // Which rule reported: set only while the detector dispatches, which is when this runs.
        const char* source = orgasm_detection_get_report_source();
        if (source != NULL) cJSON_AddStringToObject(root, "source", source);
    } else if (!strcmp(event, EVT_CONFIG_CHANGED)) {
        // Sent after the save, whatever came of it.
        const char* not_saved = config_not_saved();
        if (not_saved != NULL) cJSON_AddStringToObject(root, "notSaved", not_saved);
    } else if (!strcmp(event, EVT_USER_STOP)) {
        cJSON_AddStringToObject(root, "source", event_arg_ptr ? (const char*)event_arg_ptr : "");
    } else if (!strcmp(event, EVT_LOCK_CHANGED)) {
        cJSON_AddBoolToObject(root, "locked", event_arg_int != 0);
        cJSON_AddStringToObject(root, "reason", event_arg_ptr ? (const char*)event_arg_ptr : "");
    }

    websocket_broadcast(payload, WS_BROADCAST_EVENTS);
    cJSON_Delete(payload);
}

void api_broadcast_events_init(void) {
    event_manager_register_handler(EVT_ORGASM_DENIAL, _on_device_event, NULL);
    event_manager_register_handler(EVT_ORGASM_PERMIT, _on_device_event, NULL);
    event_manager_register_handler(EVT_ORGASM_START, _on_device_event, NULL);
    event_manager_register_handler(EVT_EDGE_START, _on_device_event, NULL);
    event_manager_register_handler(EVT_LOCK_CHANGED, _on_device_event, NULL);
    event_manager_register_handler(EVT_CONFIG_CHANGED, _on_device_event, NULL);
    event_manager_register_handler(EVT_MODE_SET, _on_device_event, NULL);
    event_manager_register_handler(EVT_USER_STOP, _on_device_event, NULL);
    event_manager_register_handler(EVT_SENSOR_FAULT, _on_device_event, NULL);
}

/**
 * device_connect / device_disconnect go straight to WebSocket clients, not through the event
 * manager: they fire from inside driver connect/release (main and plugin tasks), and plugin
 * handlers must not be re-entered from there.
 */
void api_broadcast_device_event(const char* name, const char* plugin, bool connected) {
    cJSON* payload = cJSON_CreateObject();
    if (payload == NULL) return;
    cJSON* root = cJSON_AddObjectToObject(payload, "event");
    cJSON_AddStringToObject(root, "name", connected ? "device_connect" : "device_disconnect");
    cJSON_AddNumberToObject(root, "value", connected ? 1 : 0);
    cJSON_AddNumberToObject(root, "millis", esp_timer_get_time() / 1000);
    cJSON_AddStringToObject(root, "device", name ? name : "");
    cJSON_AddStringToObject(root, "plugin", plugin ? plugin : "");

    websocket_broadcast(payload, WS_BROADCAST_EVENTS);
    cJSON_Delete(payload);
}

void api_broadcast_knob_light(void) {
    static knob_light_report_t report;
    uint32_t colour = knob_light_get();
    // Nobody to tell: the colour is reported to the next client in getState, and as an event from
    // its first change after that. This runs on the main loop, so it reads the session counter:
    // the client list is the httpd task's alone (it frees a client when its session closes). A
    // plain HTTP session counts too; the event then just finds no subscriber.
    if (websocket_session_count() <= 0 && phone_link_client() == NULL) {
        report.sent_any = true;
        report.sent = colour;
        return;
    }
    // In automatic mode the colour changes at every step. Only one report waits for a busy server
    // or a phone; more would take the places of events such as a denial. The colour is looked at
    // again at the next pass, so the latest always follows.
    if (!websocket_knob_light_wanted() || !phone_link_knob_light_wanted()) return;
    if (!knob_light_report_due(&report, colour, (uint32_t)(esp_timer_get_time() / 1000))) return;

    char text[8];
    knob_light_format(colour, text);
    cJSON* payload = cJSON_CreateObject();
    if (payload == NULL) return;
    cJSON* root = cJSON_AddObjectToObject(payload, "event");
    bool ok = root != NULL;
    ok = ok && cJSON_AddStringToObject(root, "name", "knob_light") != NULL;
    ok = ok && cJSON_AddNumberToObject(root, "value", (double)colour) != NULL;
    ok = ok && cJSON_AddNumberToObject(root, "millis", esp_timer_get_time() / 1000) != NULL;
    ok = ok && cJSON_AddStringToObject(root, "knobLight", text) != NULL;
    if (ok) {
        websocket_broadcast(payload, WS_BROADCAST_EVENTS | WS_BROADCAST_KNOB_LIGHT);
    } else {
        // Short of memory: not sent. A value no colour has (bit 24), so it counts as changed and
        // is tried again after KNOB_LIGHT_REPORT_MIN_MS, not at every pass of the loop.
        report.sent = colour | 0x1000000u;
    }
    cJSON_Delete(payload);
}

/**
 * Marks (data_logger_mark) also go straight to WebSocket clients: they annotate recordings and are
 * not a device event for plugins to act on. Called from the main task (knob) and the httpd task
 * ("mark" command).
 */
void api_broadcast_mark(int id, bool recording) {
    cJSON* payload = cJSON_CreateObject();
    if (payload == NULL) return;
    cJSON* root = cJSON_AddObjectToObject(payload, "event");
    cJSON_AddStringToObject(root, "name", "mark");
    cJSON_AddNumberToObject(root, "value", id);
    cJSON_AddNumberToObject(root, "millis", esp_timer_get_time() / 1000);
    cJSON_AddBoolToObject(root, "recording", recording);

    websocket_broadcast(payload, WS_BROADCAST_EVENTS);
    cJSON_Delete(payload);
}

/**
 * Straight to WebSocket clients as well: a file arriving on the card is nothing for plugins to
 * act on. Called from the httpd task.
 */
void api_broadcast_plugin_installed(
    const char* plugin, const char* version, uint32_t size, bool loaded
) {
    cJSON* payload = cJSON_CreateObject();
    if (payload == NULL) return;
    cJSON* root = cJSON_AddObjectToObject(payload, "event");

    // Short of memory, no event rather than one with fields missing.
    bool ok = root != NULL;
    ok = ok && _add_string(root, "name", "plugin_installed");
    ok = ok && _add_number(root, "value", size);
    ok = ok && _add_number(root, "millis", esp_timer_get_time() / 1000);
    ok = ok && _add_string(root, "plugin", plugin);
    ok = ok && _add_string(root, "version", version);
    ok = ok && cJSON_AddBoolToObject(root, "loaded", loaded) != NULL;

    if (ok) websocket_broadcast(payload, WS_BROADCAST_EVENTS);
    cJSON_Delete(payload);
}
