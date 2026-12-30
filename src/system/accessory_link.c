#include "system/accessory_link.h"
#include "accessory_driver.h"
#include "actions/http.h"
#include "api/index.h"
#include "calibration.h"
#include "drivers/plugin_driver.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "menus/common.h"
#include "orgasm_control.h"
#include "system/action_manager.h"
#include "system/stop_report.h"
#include "system/wifi_setup.h"
#include "ui/control_lock.h"
#include "ui/toast.h"
#include "update_mode.h"
#include "util/i18n.h"
#include <stdlib.h>
#include <string.h>

static const char* TAG = "accessory_link";

// Both under _lock, which is held for a copy or a comparison only.
static portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
static accessory_remote_t _bluetooth, _port = { .wired = true };

// Written by the main task only.
static volatile bool _waits;         // it is held up here
static volatile bool _menu_searches; // the Bluetooth search is the device's menu's
static bool _radio;                  // the Bluetooth search is a client's
static bool _port_found_by_menu;     // whose maus_bus's list of what it found is

// The registered wired accessories, for the web server: maus_bus's own list is the main task's.
#define REGISTERED_MAX 8
typedef struct {
    accessory_found_t item;
    bool answers;
} registered_t;
static registered_t* _registered; // under _lock
static size_t _registered_count;  // under _lock
static volatile bool _check_asked;
#define CHECK_EVERY_MS 2000u

static uint32_t now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static accessory_remote_t* remote(bool wired) {
    return wired ? &_port : &_bluetooth;
}

/* ---- Shared with the menus ---- */

/** From here to wait_ends() no control step runs, and nothing starts the motor. */
static void wait_begins(void) {
    _waits = true;
    orgasm_control_hold_starts(true);
    // Something started or stopped between the caller's stop and the hold.
    if (orgasm_control_session_running() || orgasm_control_stop_due()) stop_report_before_wait();
}

static void wait_ends(void) {
    orgasm_control_hold_starts(false);
    _waits = false;
}

static void end_client_search(accessory_code_t why) {
    portENTER_CRITICAL(&_lock);
    accessory_remote_end_search(&_bluetooth, why, now_ms());
    portEXIT_CRITICAL(&_lock);
}

typedef struct {
    const ble_addr_t* addr;
    bool found;
} bound_find_t;

// Called within the driver instance walk, which pins the peer.
static void find_bound_cb(peer_t* peer, void* arg) {
    bound_find_t* f = (bound_find_t*)arg;
    if (ble_addr_cmp(&peer->addr, f->addr) == 0) f->found = true;
}

// Whether a driver plugin holds a live connection to this address.
static bool is_bound(const ble_addr_t* addr) {
    bound_find_t f = { .addr = addr, .found = false };
    plugin_driver_enumerate(find_bound_cb, &f);
    return f.found;
}

peer_t* accessory_link_peer(const ble_addr_t* address, const char* name) {
    peer_t* peer = (peer_t*)calloc(1, sizeof(peer_t));
    if (peer == NULL) {
        ESP_LOGE(TAG, "No memory for a connection attempt");
        return NULL;
    }
    peer->addr = *address;
    strncpy(peer->name, name, sizeof(peer->name) - 1);
    peer->conn_handle = BLE_HS_CONN_HANDLE_NONE;
    return peer;
}

accessory_code_t accessory_link_pair(peer_t* peer, int* error) {
    *error = 0;
    wait_begins();
    // bluetooth_manager_connect() ends the search, whoever's it is.
    end_client_search(ACCESSORY_CONNECTING);
    _menu_searches = false;

    // Connecting and discovering services need memory; an HTTPS request can take most of it.
    // Keep new HTTPS requests from starting and let a running one finish first.
    action_http_hold_tls(true);
    if (!action_http_wait_tls_idle(HTTP_REQUEST_MAX_MS)) {
        ESP_LOGW(TAG, "HTTPS request still running; connecting anyway");
    }

    // The link can drop as soon as it is up; keep the plugin task from freeing peer until the
    // claim is done. Ended on every path below before peer is freed or let go.
    plugin_driver_claim_begin(peer);
    int rc = bluetooth_manager_connect(peer);
    accessory_code_t result;

    if (rc == 0) {
        bool claimed = plugin_driver_try_claim(peer);
        plugin_driver_claim_end(); // peer may be freed from here on
        // Not claimed: try_claim has already dropped the link; the peer is freed once it is down.
        result = claimed ? ACCESSORY_CONNECTED : ACCESSORY_NO_DRIVER;
    } else {
        plugin_driver_claim_end();
        if (rc == BLE_HS_EDONE) {
            // NimBLE still has a link to this address: either a driver has it, or it is a link that
            // is being dropped (e.g. no driver matched it a moment ago).
            result = is_bound(&peer->addr) ? ACCESSORY_ALREADY_CONNECTED : ACCESSORY_STILL_DISCONNECTING;
        } else if (rc == BLUETOOTH_CONNECT_PHONE_SLOT) {
            result = ACCESSORY_PHONE_SLOT;
        } else {
            result = ACCESSORY_FAILED;
            ESP_LOGE(TAG, "Failed to connect: %d", rc);
            if (rc != BLUETOOTH_CONNECT_NO_RESULT) *error = rc;
        }
        // No GAP events come for it: it is ours to free. Only without a result NimBLE may still
        // reference it; bluetooth_manager owns it then, and frees it when the result arrives or
        // Bluetooth stops.
        if (rc != BLUETOOTH_CONNECT_NO_RESULT) free(peer);
    }

    action_http_hold_tls(false);
    wait_ends();
    return result;
}

void accessory_link_pair_toast(accessory_code_t result, int error) {
    switch (result) {
    case ACCESSORY_CONNECTED: ui_toast("%s", _("Connected!")); break;
    case ACCESSORY_NO_DRIVER: ui_toast("%s", _("Unable to find suitable driver.")); break;
    case ACCESSORY_ALREADY_CONNECTED: ui_toast("%s", _("Already connected.")); break;
    case ACCESSORY_STILL_DISCONNECTING: ui_toast("%s", _("Still disconnecting. Try again.")); break;
    case ACCESSORY_PHONE_SLOT:
        // Phone Link keeps one link free for the phone (doc/BLE.md 13.5).
        ui_toast("%s", _("Bluetooth Remote\nkeeps a link free:\ntwo toys at most."));
        break;
    default:
        if (error != 0) {
            ui_toast(_("Failed to connect: %d"), error);
        } else {
            ui_toast("%s", _("Failed to connect."));
        }
        break;
    }
}

void accessory_link_menu_search(bluetooth_manager_scan_callback_t on_result, void* arg) {
    // The radio leaves out what it has reported already: the menu needs a search of its own.
    end_client_search(ACCESSORY_DEVICE_MENU);
    if (_radio) bluetooth_manager_stop_scan();
    _radio = false;
    _menu_searches = true;
    bluetooth_manager_start_scan(on_result, arg);
}

void accessory_link_menu_search_stop(void) {
    _menu_searches = false;
    if (!_radio) bluetooth_manager_stop_scan();
}

void accessory_link_port_menu_begin(void) {
    portENTER_CRITICAL(&_lock);
    accessory_found_t* list = accessory_remote_forget(&_port, true, now_ms());
    if (list != NULL) _port.search_end = ACCESSORY_DEVICE_MENU;
    portEXIT_CRITICAL(&_lock);
    free(list);
    maus_bus_free_device_scan();
    _port_found_by_menu = true;
}

void accessory_link_port_menu_close(void) {
    if (_port_found_by_menu) maus_bus_free_device_scan();
    _port_found_by_menu = false;
}

typedef struct {
    registered_t* list;
    size_t count;
} collect_t;

static void collect_cb(const char* name, const uint8_t* address, bool answers, void* arg) {
    collect_t* c = arg;
    if (c->count >= REGISTERED_MAX) return;
    registered_t* r = &c->list[c->count++];
    strncpy(r->item.name, name, ACCESSORY_NAME_MAX);
    // At most five hops and the 0 that ends them; today it is always one.
    for (size_t i = 0; i < sizeof(r->item.address) - 1 && address[i] != 0; i++) r->item.address[i] = address[i];
    r->answers = answers;
}

/** Asks every registered accessory. A few probes on the bus; on one that hangs about 0.15 s each. */
static void check_registered(void) {
    _check_asked = false;
    collect_t c = { .list = calloc(REGISTERED_MAX, sizeof(registered_t)) };
    if (c.list == NULL) return; // the old list stays
    accessory_driver_each(collect_cb, &c);
    if (c.count == 0) {
        free(c.list);
        c.list = NULL;
    } else {
        registered_t* fitted = realloc(c.list, c.count * sizeof(registered_t));
        if (fitted != NULL) c.list = fitted;
    }
    portENTER_CRITICAL(&_lock);
    registered_t* old = _registered;
    _registered = c.list;
    _registered_count = c.count;
    portEXIT_CRITICAL(&_lock);
    free(old);
}

/**
 * The device's own chip on the port's bus: the one that sets Sensor Sensitivity, at 0x2F or, on some boards,
 * 0x2E. It answers every search and is no accessory.
 */
static bool own_chip(maus_bus_address_t path) {
    return path != NULL && (path[0] == 0x2E || path[0] == 0x2F) && path[1] == 0;
}

typedef struct {
    maus_bus_scan_callback_t on_result;
    void* arg;
} port_search_t;

static void on_port_result(maus_bus_device_t* device, maus_bus_address_t path, void* arg) {
    const port_search_t* search = arg;
    if (!own_chip(path)) search->on_result(device, path, search->arg);
}

void accessory_link_port_search(maus_bus_scan_callback_t on_result, void* arg) {
    port_search_t search = { on_result, arg };
    wait_begins();
    maus_bus_scan_bus_full(on_port_result, &search);
    wait_ends();
}

maus_bus_err_t accessory_link_port_connect(maus_bus_address_t address) {
    maus_bus_err_t err = maus_bus_register_device(address);
    if (err != MAUS_BUS_OK) return err;
    orgasm_control_report_speed(); // it may be running still, from before
    check_registered();
    return MAUS_BUS_OK;
}

/* ---- Clients: the web server's side ---- */

static bool calibrating(void) {
    calibration_status_t st;
    calibration_get_status(&st);
    return st.phase == CALIBRATE_REST || st.phase == CALIBRATE_SQUEEZE ||
           st.phase == CALIBRATE_MOTOR_ASK || st.phase == CALIBRATE_MOTOR_RUN;
}

/** What stands against a new search or connection now. Any task. */
static accessory_code_t refusal(accessory_action_t action, bool others_wait) {
    bool on_bluetooth = action == ACCESSORY_BT_SEARCH || action == ACCESSORY_BT_CONNECT;
    accessory_device_t device = {
        .updating = update_mode_active(),
        .locked = control_lock_is_locked(),
        .session = orgasm_control_session_running(),
        .bluetooth_running = bluetooth_manager_is_running(),
        .phone_slot = bluetooth_manager_phone_slot_only(),
        // A plugin being installed waits for the main task, and its last step loads drivers. A
        // calibration would lose its readings, and WiFi Setup's page would stand still.
        .busy = others_wait || (on_bluetooth && _menu_searches) || api_plugin_install_active() ||
                action_manager_live_busy() || calibrating() || wifi_setup_active(),
    };
    return accessory_remote_refusal(action, &device);
}

bool accessory_link_waits(void) {
    portENTER_CRITICAL(&_lock);
    bool soon = _bluetooth.connect != ACCESSORY_IDLE || _port.connect != ACCESSORY_IDLE ||
                _port.search != ACCESSORY_IDLE;
    portEXIT_CRITICAL(&_lock);
    return soon || _waits;
}

accessory_code_t accessory_link_search(bool wired) {
    portENTER_CRITICAL(&_lock);
    bool runs = remote(wired)->search != ACCESSORY_IDLE;
    portEXIT_CRITICAL(&_lock);
    if (runs) return ACCESSORY_NONE; // another client's: this one sees its results

    accessory_code_t why =
        refusal(wired ? ACCESSORY_PORT_SEARCH : ACCESSORY_BT_SEARCH, accessory_link_waits());
    if (why != ACCESSORY_NONE) return why;
    accessory_found_t* list = calloc(ACCESSORY_FOUND_MAX, sizeof(accessory_found_t));
    if (list == NULL) return ACCESSORY_NO_MEMORY;

    portENTER_CRITICAL(&_lock);
    list = accessory_remote_ask_search(remote(wired), list, now_ms());
    portEXIT_CRITICAL(&_lock);
    free(list);
    return ACCESSORY_NONE;
}

void accessory_link_search_stop(void) {
    // Nothing found from here on gets into the list; the main task switches the radio's search off.
    end_client_search(ACCESSORY_STOPPED);
}

accessory_code_t accessory_link_connect(bool wired, const char* address) {
    accessory_code_t why =
        refusal(wired ? ACCESSORY_PORT_CONNECT : ACCESSORY_BT_CONNECT, accessory_link_waits());
    if (why != ACCESSORY_NONE) return why;
    portENTER_CRITICAL(&_lock);
    why = accessory_remote_ask_connect(remote(wired), address, now_ms());
    portEXIT_CRITICAL(&_lock);
    return why;
}

void accessory_link_status(bool wired, accessory_remote_t* out) {
    portENTER_CRITICAL(&_lock);
    *out = *remote(wired);
    portEXIT_CRITICAL(&_lock);
}

bool accessory_link_found(bool wired, size_t i, accessory_found_t* out) {
    portENTER_CRITICAL(&_lock);
    const accessory_remote_t* r = remote(wired);
    bool there = r->found != NULL && i < r->count;
    if (there) *out = r->found[i];
    portEXIT_CRITICAL(&_lock);
    return there;
}

bool accessory_link_registered(size_t i, accessory_found_t* out, bool* answers) {
    portENTER_CRITICAL(&_lock);
    bool there = i < _registered_count;
    if (there) {
        *out = _registered[i].item;
        *answers = _registered[i].answers;
    }
    portEXIT_CRITICAL(&_lock);
    return there;
}

void accessory_link_check(void) {
    _check_asked = true;
}

/* ---- Clients: the main task's side ---- */

// Bluetooth task, also for a moment after the search was stopped.
static void on_toy_found(peer_t* peer, void* arg) {
    (void)arg;
    // As the menu: only what a loaded driver plugin takes gets into the list.
    bool wanted = plugin_driver_can_handle_name(peer->name);
    uint8_t address[6];
    for (int i = 0; i < 6; i++) address[i] = peer->addr.val[5 - i];
    portENTER_CRITICAL(&_lock);
    accessory_remote_heard(
        &_bluetooth, peer->name, peer->name_shortened, wanted, address, peer->addr.type
    );
    portEXIT_CRITICAL(&_lock);
}

static void on_device_found(maus_bus_device_t* device, maus_bus_address_t path, void* arg) {
    (void)arg;
    if (path == NULL) return; // no memory for it
    uint8_t address[6] = { 0 };
    for (size_t i = 0; i < sizeof(address) - 1 && path[i] != 0; i++) address[i] = path[i];
    portENTER_CRITICAL(&_lock);
    accessory_remote_add(&_port, device->product_name, address, 0);
    portEXIT_CRITICAL(&_lock);
}

static bool take(accessory_take_t (*next)(accessory_remote_t*, uint32_t), accessory_remote_t* r) {
    portENTER_CRITICAL(&_lock);
    accessory_take_t taken = next(r, now_ms());
    portEXIT_CRITICAL(&_lock);
    return taken == ACCESSORY_TAKE_IT;
}

static void end_search(accessory_remote_t* r, accessory_code_t why) {
    portENTER_CRITICAL(&_lock);
    accessory_remote_end_search(r, why, now_ms());
    portEXIT_CRITICAL(&_lock);
    ESP_LOGI(TAG, "Search for a client ended: %s", accessory_code_name(why));
}

static void end_connect(accessory_remote_t* r, accessory_code_t result) {
    portENTER_CRITICAL(&_lock);
    accessory_remote_end_connect(r, result);
    portEXIT_CRITICAL(&_lock);
    ESP_LOGI(TAG, "Connection for a client: %s", accessory_code_name(result));
}

/**
 * Before what blocks: nothing can start any more, and then the last look at whether it may begin. Toys
 * and wired accessories are sent their 0 again: a motor that was set to 0 only just now has not been
 * told to them yet. On ACCESSORY_NONE wait_ends() has to follow.
 */
static accessory_code_t begin_blocking(accessory_action_t action, const char* text) {
    orgasm_control_hold_starts(true);
    accessory_code_t why = refusal(action, false);
    if (why != ACCESSORY_NONE) {
        orgasm_control_hold_starts(false);
        return why;
    }
    _waits = true;
    menu_stop_before_wait();
    ui_toast_blocking("%s", text);
    return ACCESSORY_NONE;
}

static void poll_bluetooth_search(void) {
    accessory_device_t device = {
        .updating = update_mode_active(),
        .session = orgasm_control_session_running(),
        .bluetooth_running = bluetooth_manager_is_running(),
    };
    portENTER_CRITICAL(&_lock);
    accessory_code_t why = accessory_remote_search_over(&_bluetooth, &device, now_ms());
    if (why != ACCESSORY_NONE) accessory_remote_end_search(&_bluetooth, why, now_ms());
    bool runs = _bluetooth.search == ACCESSORY_RUNS;
    portEXIT_CRITICAL(&_lock);

    if (_radio && !runs) {
        _radio = false;
        // Turned off meanwhile, Bluetooth has ended the search itself.
        if (device.bluetooth_running) bluetooth_manager_stop_scan();
    }
    if (!take(accessory_remote_take_search, &_bluetooth)) return;

    why = refusal(ACCESSORY_BT_SEARCH, false);
    if (why == ACCESSORY_NONE) {
        bluetooth_manager_stop_scan(); // one that nobody owns any more
        _radio = bluetooth_manager_start_scan(on_toy_found, NULL) == 0;
        if (!_radio) why = ACCESSORY_FAILED;
    }
    if (why != ACCESSORY_NONE) end_search(&_bluetooth, why);
}

static void poll_bluetooth_connect(void) {
    if (!take(accessory_remote_take_connect, &_bluetooth)) return;
    accessory_code_t result = begin_blocking(ACCESSORY_BT_CONNECT, _("Connecting..."));
    if (result == ACCESSORY_NONE) {
        const accessory_found_t* target = &_bluetooth.target; // changes only while nothing connects
        ble_addr_t address = { .type = target->type };
        for (int i = 0; i < 6; i++) address.val[i] = target->address[5 - i];
        int error = 0;
        peer_t* peer = accessory_link_peer(&address, target->name);
        if (peer != NULL) {
            result = accessory_link_pair(peer, &error);
        } else {
            wait_ends();
            result = ACCESSORY_NO_MEMORY;
        }
        accessory_link_pair_toast(result, error);
    }
    end_connect(&_bluetooth, result);
}

static void poll_port_search(void) {
    if (!take(accessory_remote_take_search, &_port)) return;
    accessory_code_t why = begin_blocking(ACCESSORY_PORT_SEARCH, _("Scanning for devices..."));
    if (why == ACCESSORY_NONE) {
        maus_bus_free_device_scan();
        _port_found_by_menu = false;
        accessory_link_port_search(on_device_found, NULL);
        ui_toast_clear();
        why = ACCESSORY_DONE;
    }
    end_search(&_port, why);
}

static void poll_port_connect(void) {
    if (!take(accessory_remote_take_connect, &_port)) return;
    accessory_code_t result = refusal(ACCESSORY_PORT_CONNECT, false);
    if (result == ACCESSORY_NONE) {
        switch (accessory_link_port_connect(_port.target.address)) {
        case MAUS_BUS_OK:
            result = ACCESSORY_CONNECTED;
            ui_toast("Connected to: %s", _port.target.name);
            break;
        case MAUS_BUS_NOT_SUPPORTED: result = ACCESSORY_UNSUPPORTED; break;
        case MAUS_BUS_NO_MEMORY: result = ACCESSORY_NO_MEMORY; break;
        default: result = ACCESSORY_FAILED; break;
        }
    }
    end_connect(&_port, result);
}

void accessory_link_poll(void) {
    static uint32_t checked_ms;
    uint32_t now = now_ms();
    if (_check_asked && now - checked_ms >= CHECK_EVERY_MS && !update_mode_active() &&
        !orgasm_control_session_running()) {
        checked_ms = now;
        check_registered();
    }

    // Plain reads: nothing to do on nearly every pass. What is asked for just now is seen on the next.
    if (_radio || _bluetooth.search != ACCESSORY_IDLE) poll_bluetooth_search();
    if (_bluetooth.connect != ACCESSORY_IDLE) poll_bluetooth_connect();
    if (_port.search != ACCESSORY_IDLE) poll_port_search();
    if (_port.connect != ACCESSORY_IDLE) poll_port_connect();

    if (_bluetooth.found == NULL && _port.found == NULL) return;
    portENTER_CRITICAL(&_lock);
    now = now_ms(); // not from before a search that ended just now
    accessory_found_t* toys = accessory_remote_forget(&_bluetooth, false, now);
    accessory_found_t* devices = accessory_remote_forget(&_port, false, now);
    portEXIT_CRITICAL(&_lock);
    free(toys);
    if (devices != NULL) {
        free(devices);
        if (!_port_found_by_menu) maus_bus_free_device_scan();
    }
}
