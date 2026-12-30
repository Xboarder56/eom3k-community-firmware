/**
 * Accessories over the WebSocket (2.1.3), as in the device's menus: "bluetoothScan", "bluetoothConnect"
 * and "bluetoothDisconnect" for toys that a driver plugin knows, "accessoryScan", "accessoryConnect" and
 * "accessoryList" for the accessory port. doc/WebSocket.md.
 *
 * Every command replies at once. Searches and connections are only asked for here; the main task
 * carries them out (system/accessory_link.h), and the two scan commands' "status" says how it goes.
 */
#include "api/index.h"
#include "drivers/plugin_driver.h"
#include "system/accessory_link.h"
#include "system/websocket_handler.h"
#include "util/accessory_remote.h"
#include <string.h>

_Static_assert(ACCESSORY_ADDRESS_LEN == PLUGIN_DRIVER_ADDRESS_LEN, "one form of address");

static command_err_t _fail(cJSON* response, const char* message, const char* code) {
    websocket_add_error(response, message, code);
    return CMD_FAIL;
}

static command_err_t _refused(cJSON* response, accessory_code_t why) {
    switch (why) {
    case ACCESSORY_UPDATING: return _fail(response, "Not during a firmware update", "updating");
    case ACCESSORY_LOCKED: return _fail(response, "The controls are locked", "locked");
    case ACCESSORY_SESSION_ACTIVE:
        return _fail(
            response, "Not while automatic or plugin mode is running or the motor is on", "session_active"
        );
    case ACCESSORY_BLUETOOTH_OFF: return _fail(response, "Bluetooth is off", "bluetooth_off");
    case ACCESSORY_BUSY:
        return _fail(response, "The device is busy with an accessory, a plugin or a calibration", "busy");
    case ACCESSORY_NOT_FOUND:
        return _fail(response, "The last search did not find this address", "not_found");
    case ACCESSORY_PHONE_SLOT:
        return _fail(response, "Bluetooth Remote keeps a link free: two toys at most", "phone_slot");
    default: return _fail(response, "Out of memory", "no_memory");
    }
}

/** {"name", "address"} at the end of `array`; NULL without memory. */
static cJSON* _add_item(cJSON* array, const accessory_remote_t* r, const accessory_found_t* found) {
    char address[ACCESSORY_ADDRESS_LEN];
    accessory_remote_address(r, found, address);
    cJSON* item = cJSON_CreateObject();
    if (item == NULL || !cJSON_AddItemToArray(array, item)) {
        cJSON_Delete(item);
        return NULL;
    }
    if (cJSON_AddStringToObject(item, "name", found->name) == NULL ||
        cJSON_AddStringToObject(item, "address", address) == NULL) {
        return NULL;
    }
    return item;
}

static command_err_t _status(cJSON* response, bool wired) {
    accessory_remote_t now;
    accessory_link_status(wired, &now);

    cJSON_AddBoolToObject(response, "scanning", now.search != ACCESSORY_IDLE);
    if (now.search_end != ACCESSORY_NONE) {
        cJSON_AddStringToObject(response, "ended", accessory_code_name(now.search_end));
    } else {
        cJSON_AddNullToObject(response, "ended");
    }

    cJSON* devices = cJSON_AddArrayToObject(response, "devices");
    bool ok = devices != NULL;
    accessory_found_t found;
    for (size_t i = 0; ok && accessory_link_found(wired, i, &found); i++) {
        ok = _add_item(devices, &now, &found) != NULL;
    }

    // The connection under way, or how the last one ended.
    bool connecting = now.connect != ACCESSORY_IDLE;
    if (connecting || now.result != ACCESSORY_NONE) {
        char address[ACCESSORY_ADDRESS_LEN];
        accessory_remote_address(&now, &now.target, address);
        cJSON* connection = cJSON_AddObjectToObject(response, "connection");
        ok = ok && connection != NULL &&
             cJSON_AddStringToObject(connection, "name", now.target.name) != NULL &&
             cJSON_AddStringToObject(connection, "address", address) != NULL &&
             cJSON_AddStringToObject(
                 connection, "state",
                 accessory_code_name(connecting ? ACCESSORY_CONNECTING : now.result)
             ) != NULL;
    } else {
        cJSON_AddNullToObject(response, "connection");
    }
    if (ok) return CMD_OK;
    cJSON_DeleteItemFromObject(response, "devices");
    return _fail(response, "Out of memory", "no_memory");
}

static const char* _text(const cJSON* command, const char* name) {
    const cJSON* item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, name) : NULL;
    return cJSON_IsString(item) ? item->valuestring : NULL;
}

static command_err_t _scan(cJSON* command, cJSON* response, bool wired) {
    const char* action = _text(command, "action");
    if (action != NULL && !strcmp(action, "start")) {
        accessory_code_t why = accessory_link_search(wired);
        if (why != ACCESSORY_NONE) return _refused(response, why);
    } else if (action != NULL && !wired && !strcmp(action, "stop")) {
        accessory_link_search_stop();
    } else if (action == NULL || strcmp(action, "status") != 0) {
        return _fail(
            response, wired ? "action must be start or status" : "action must be start, stop or status",
            "invalid_argument"
        );
    }
    return _status(response, wired);
}

static command_err_t _connect(cJSON* command, cJSON* response, bool wired) {
    const char* address = _text(command, "address");
    if (address == NULL) return _fail(response, "address must be a text", "invalid_argument");
    accessory_code_t why = accessory_link_connect(wired, address);
    if (why != ACCESSORY_NONE) return _refused(response, why);
    cJSON_AddBoolToObject(response, "connecting", true);
    return CMD_OK;
}

/** {"bluetoothScan": {"action": "start" | "stop" | "status"}} */
static command_err_t cmd_bluetooth_scan(cJSON* command, cJSON* response, websocket_client_t* client) {
    return _scan(command, response, false);
}

/** {"bluetoothConnect": {"address": "aa:bb:cc:dd:ee:ff"}}: one that the last search found. */
static command_err_t
cmd_bluetooth_connect(cJSON* command, cJSON* response, websocket_client_t* client) {
    return _connect(command, response, false);
}

/** {"bluetoothDisconnect": {"address": "aa:bb:cc:dd:ee:ff"}}: one of getDevices. At any time. */
static command_err_t
cmd_bluetooth_disconnect(cJSON* command, cJSON* response, websocket_client_t* client) {
    const char* address = _text(command, "address");
    if (address == NULL) return _fail(response, "address must be a text", "invalid_argument");
    // The plugin task does it: ending a link can wait for the radio.
    if (!plugin_driver_request_disconnect(address)) {
        return _fail(response, "No connected device has this address", "not_found");
    }
    cJSON_AddBoolToObject(response, "disconnecting", true);
    return CMD_OK;
}

/** {"accessoryScan": {"action": "start" | "status"}} */
static command_err_t cmd_accessory_scan(cJSON* command, cJSON* response, websocket_client_t* client) {
    return _scan(command, response, true);
}

/** {"accessoryConnect": {"address": "50"}}: one that the last search found. */
static command_err_t
cmd_accessory_connect(cJSON* command, cJSON* response, websocket_client_t* client) {
    return _connect(command, response, true);
}

/**
 * {"accessoryList": {}}: the wired accessories in use, with whether each answered when it was last
 * asked. Has them asked again, for the next reply.
 */
static command_err_t cmd_accessory_list(cJSON* command, cJSON* response, websocket_client_t* client) {
    accessory_link_check();
    accessory_remote_t port;
    accessory_link_status(true, &port);
    cJSON* devices = cJSON_AddArrayToObject(response, "devices");
    bool ok = devices != NULL;
    accessory_found_t found;
    bool answers;
    for (size_t i = 0; ok && accessory_link_registered(i, &found, &answers); i++) {
        cJSON* item = _add_item(devices, &port, &found);
        ok = item != NULL && cJSON_AddBoolToObject(item, "answers", answers) != NULL;
    }
    if (ok) return CMD_OK;
    cJSON_DeleteItemFromObject(response, "devices");
    return _fail(response, "Out of memory", "no_memory");
}

static const websocket_command_t cmd_bluetooth_scan_s = {
    .command = "bluetoothScan",
    .func = &cmd_bluetooth_scan,
};
static const websocket_command_t cmd_bluetooth_connect_s = {
    .command = "bluetoothConnect",
    .func = &cmd_bluetooth_connect,
};
static const websocket_command_t cmd_bluetooth_disconnect_s = {
    .command = "bluetoothDisconnect",
    .func = &cmd_bluetooth_disconnect,
};
static const websocket_command_t cmd_accessory_scan_s = {
    .command = "accessoryScan",
    .func = &cmd_accessory_scan,
};
static const websocket_command_t cmd_accessory_connect_s = {
    .command = "accessoryConnect",
    .func = &cmd_accessory_connect,
};
static const websocket_command_t cmd_accessory_list_s = {
    .command = "accessoryList",
    .func = &cmd_accessory_list,
};

void api_register_accessories(void) {
    websocket_register_command(&cmd_bluetooth_scan_s);
    websocket_register_command(&cmd_bluetooth_connect_s);
    websocket_register_command(&cmd_bluetooth_disconnect_s);
    websocket_register_command(&cmd_accessory_scan_s);
    websocket_register_command(&cmd_accessory_connect_s);
    websocket_register_command(&cmd_accessory_list_s);
}
