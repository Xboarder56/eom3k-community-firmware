/**
 * Accessories for a client, whole: src/api/accessories.c and src/system/accessory_link.c as they are, on
 * a pretend device: a radio with toys, an accessory port, the motor with its hold (the real one:
 * test_motor_control.c), the device's scan menu, other clients. What must hold whenever the main task
 * waits: the motor is off, toys have been told so, and nothing can start it.
 */
#define __native_stub_cJSON_h
// The names the real ones have here (test_config_rename.c).
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject
#include "../vendor/cjson/cJSON.h"

// Headers of the firmware that need the device's libraries: what the two files use of them.
#define __edge_o_matic__bluetooth_manager_h
#define __maus_bus_h
#define __drivers__plugin_driver_h
#define __actions__http_h
#define __orgasm_control_h
#define __system__action_manager_c
#define __websocket_handler_h
#define __ui__toast_h
#define __ui__control_lock_h
#define __menus__common_h
#define __util__i_n_h
#define __calibration_h
#define __system__wifi_setup_h
#define __esp_timer_h
#define __system__stop_report_h

#include "util/accessory_remote.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

static int64_t now_us;
#define esp_timer_get_time link_test_time
static int64_t link_test_time(void) { return now_us; }
#define _(text) (text)

// ---- the pretend device ----
static struct {
    int motor, mode; // the device's motor; 0 manual
    int toys_told;   // the speed that toys and wired accessories have
    bool held;       // orgasm_control_hold_starts
    bool locked, updating, installing, loading, setup;
    int calibration;
    char toast[80];
    bool toast_blocks;
    void (*while_waiting)(void); // other tasks, whenever the main task waits
    int waits;                   // how often it did, for a toy or the port
    void (*while_looking)(void); // another task, while the main task looks whether it may begin
    bool stop_due;               // a stop that plugins and toys have not heard of
    bool inputs_marked;          // ui_inputs_wait, in this pass
} dev;

static bool orgasm_control_session_running(void) { return dev.mode != 0 || dev.motor > 0; }
static void orgasm_control_hold_starts(bool hold) { dev.held = hold; }
static void orgasm_control_stop_before_wait(void) { dev.motor = dev.mode = dev.toys_told = 0; }
static void orgasm_control_report_speed(void) { dev.toys_told = dev.motor; }
static bool orgasm_control_stop_due(void) { return dev.stop_due; }
static void stop_report_before_wait(void) {
    orgasm_control_stop_before_wait();
    dev.stop_due = false;
}
static void menu_stop_before_wait(void) { // menus/common.c
    dev.inputs_marked = true;
    stop_report_before_wait();
}
// A client's stop.
static void stop_comes(void) {
    dev.motor = dev.mode = 0;
    dev.stop_due = true;
}
// A client's setMotor or setMode.
static bool start_motor(void) {
    if (dev.held) return false;
    dev.motor = dev.toys_told = 100;
    return true;
}
static bool control_lock_is_locked(void) { return dev.locked; }
#define update_mode_active link_test_updating
static bool link_test_updating(void) { return dev.updating; }
#define api_plugin_install_active link_test_installing
static bool link_test_installing(void) {
    if (dev.while_looking) dev.while_looking();
    return dev.installing;
}
static bool action_manager_live_busy(void) { return dev.loading; }
static bool wifi_setup_active(void) { return dev.setup; }

typedef enum { CALIBRATE_OFF, CALIBRATE_REST, CALIBRATE_SQUEEZE, CALIBRATE_MOTOR_ASK, CALIBRATE_MOTOR_RUN, CALIBRATE_RESULT } calibrate_phase_t;
typedef struct { calibrate_phase_t phase; } calibration_status_t;
static void calibration_get_status(calibration_status_t* st) { st->phase = dev.calibration; }

static void say(bool blocks, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(dev.toast, sizeof(dev.toast), fmt, args);
    va_end(args);
    dev.toast_blocks = blocks;
}
#define ui_toast(...) say(false, __VA_ARGS__)
#define ui_toast_blocking(...) say(true, __VA_ARGS__)
static void ui_toast_clear(void) { dev.toast[0] = '\0'; dev.toast_blocks = false; }

static bool lock_free(void);
static bool (*waits_flag)(void);
/** The main task waits: no control step runs, and other tasks do. */
static void main_waits(void) {
    dev.waits++;
    TEST_ASSERT_TRUE_MESSAGE(lock_free(), "waits with the lock");
    TEST_ASSERT_TRUE_MESSAGE(dev.held, "waits without the hold");
    TEST_ASSERT_TRUE(waits_flag());
    TEST_ASSERT_TRUE_MESSAGE(dev.inputs_marked, "what is turned during the wait counts after it");
    TEST_ASSERT_FALSE_MESSAGE(dev.stop_due, "plugins hear of a stop only after the wait");
    if (dev.while_waiting) dev.while_waiting();
    TEST_ASSERT_FALSE_MESSAGE(start_motor(), "the motor starts while the main task waits");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, dev.motor, "waits with the motor on");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, dev.toys_told, "waits with a toy running");
}

// ---- the radio ----
typedef struct { uint8_t type; uint8_t val[6]; } ble_addr_t;
static int ble_addr_cmp(const ble_addr_t* a, const ble_addr_t* b) { return memcmp(a, b, sizeof(*a)); }
#define BLE_HS_CONN_HANDLE_NONE 0xFFFF
#define BLE_HS_EDONE 14
typedef struct { ble_addr_t addr; char name[31]; bool name_shortened; uint16_t conn_handle; } peer_t;
#define BLUETOOTH_CONNECT_NO_RESULT (-1)
#define BLUETOOTH_CONNECT_PHONE_SLOT (-2)
typedef void (*bluetooth_manager_scan_callback_t)(peer_t* peer, void* arg);
static struct {
    bool off;
    bool searches;
    bool no_search; // the stack refuses one
    int begun, stopped;
    bluetooth_manager_scan_callback_t found;
    void* arg;
    bool phone_slot;
    int connect_result;
    bool no_driver, bound, discovers_long;
    peer_t* claiming;
    peer_t* owned; // a peer that is not the caller's any more
    peer_t last;
    bool tls_held;
} radio;

static bool bluetooth_manager_is_running(void) { return !radio.off; }
static bool bluetooth_manager_phone_slot_only(void) { return radio.phone_slot; }
static int bluetooth_manager_start_scan(bluetooth_manager_scan_callback_t found, void* arg) {
    TEST_ASSERT_FALSE_MESSAGE(radio.off, "a search with Bluetooth off");
    TEST_ASSERT_FALSE_MESSAGE(radio.searches, "a second search: the stack refuses it");
    radio.found = found;
    radio.arg = arg;
    if (radio.no_search) return 3;
    radio.searches = true;
    radio.begun++;
    return 0;
}
static int bluetooth_manager_stop_scan(void) {
    TEST_ASSERT_FALSE_MESSAGE(radio.off, "a call into a stopped stack");
    if (radio.searches) radio.stopped++;
    radio.searches = false;
    return 0;
}
static int bluetooth_manager_connect(peer_t* peer) {
    TEST_ASSERT_EQUAL_PTR(radio.claiming, peer);
    TEST_ASSERT_TRUE(radio.tls_held);
    radio.last = *peer;
    if (radio.connect_result == BLUETOOTH_CONNECT_PHONE_SLOT) return radio.connect_result;
    bluetooth_manager_stop_scan();
    main_waits();
    if (radio.connect_result == 0 || radio.connect_result == BLUETOOTH_CONNECT_NO_RESULT) radio.owned = peer;
    return radio.connect_result;
}
#define HTTP_REQUEST_MAX_MS 12000
static void action_http_hold_tls(bool hold) { radio.tls_held = hold; }
static bool action_http_wait_tls_idle(uint32_t ms) { main_waits(); return true; }

#define PLUGIN_DRIVER_ADDRESS_LEN 18
static void plugin_driver_claim_begin(peer_t* peer) { radio.claiming = peer; }
static void plugin_driver_claim_end(void) { radio.claiming = NULL; }
static bool connect_handler_starts_motor;
static bool plugin_driver_try_claim(peer_t* peer) {
    TEST_ASSERT_EQUAL_PTR(radio.claiming, peer);
    main_waits(); // its services
    if (radio.no_driver) return false;
    orgasm_control_hold_starts(false); // plugin_driver.c, before the plugin's "connect" handler
    if (connect_handler_starts_motor) TEST_ASSERT_TRUE(start_motor());
    return true;
}
static void plugin_driver_enumerate(void (*each)(peer_t*, void*), void* arg) {
    peer_t bound = radio.last;
    if (radio.bound) each(&bound, arg);
}
static bool plugin_driver_can_handle_name(const char* name) { return strncmp(name, "Toy", 3) == 0; }
static char dropped[20];
static bool plugin_driver_request_disconnect(const char* address) {
    snprintf(dropped, sizeof(dropped), "%s", address);
    return radio.bound;
}

static void heard_as(bluetooth_manager_scan_callback_t cb, const char* name, bool shortened, uint8_t last) {
    peer_t peer = { .addr = { .type = 1, .val = { last, 0x44, 0x33, 0x22, 0x11, 0xC0 } } };
    snprintf(peer.name, sizeof(peer.name), "%s", name);
    peer.name_shortened = shortened;
    cb(&peer, NULL);
}
static void heard(bluetooth_manager_scan_callback_t cb, const char* name, uint8_t last) {
    heard_as(cb, name, false, last);
}

// ---- the accessory port (lib/mt-accessory-common) ----
typedef uint8_t* maus_bus_address_t;
typedef struct { char product_name[24]; } maus_bus_device_t;
typedef enum { MAUS_BUS_OK, MAUS_BUS_FAIL, MAUS_BUS_NO_MEMORY, MAUS_BUS_NOT_SUPPORTED } maus_bus_err_t;
typedef void (*maus_bus_scan_callback_t)(maus_bus_device_t*, maus_bus_address_t, void*);
static struct {
    int plugged; // devices on the bus, at 0x50, 0x51, ...
    bool scanned; // the library holds what it found
    maus_bus_err_t register_result;
    int registered;
    bool silent;
    int probes;
} bus;
static void maus_bus_free_device_scan(void) { bus.scanned = false; }
static size_t maus_bus_scan_bus_full(maus_bus_scan_callback_t cb, void* arg) {
    TEST_ASSERT_FALSE_MESSAGE(bus.scanned, "the library adds to its old list");
    bus.scanned = true;
    // The device's own chip answers every search.
    for (uint8_t own = 0x2E; own <= 0x2F; own++) {
        maus_bus_device_t chip = { .product_name = "<Unknown>" };
        uint8_t path[2] = { own, 0 };
        cb(&chip, path, arg);
    }
    for (int i = 0; i < bus.plugged; i++) {
        maus_bus_device_t device;
        snprintf(device.product_name, sizeof(device.product_name), "Device %d", i);
        uint8_t path[2] = { (uint8_t)(0x50 + i), 0 };
        cb(&device, path, arg);
        main_waits();
    }
    now_us += 6000000;
    return (size_t)bus.plugged;
}
static maus_bus_err_t maus_bus_register_device(maus_bus_address_t address) {
    TEST_ASSERT_TRUE_MESSAGE(bus.scanned, "only what the library has found can be registered");
    TEST_ASSERT_TRUE(address[0] >= 0x50 && address[1] == 0);
    if (bus.register_result == MAUS_BUS_OK) bus.registered++;
    return bus.register_result;
}
void accessory_driver_each(void (*each)(const char*, const uint8_t*, bool, void*), void* arg) {
    TEST_ASSERT_FALSE_MESSAGE(orgasm_control_session_running(), "the bus is asked during a session");
    bus.probes++;
    for (int i = 0; i < bus.registered; i++) {
        const uint8_t path[2] = { (uint8_t)(0x50 + i), 0 };
        each("Device", path, !bus.silent, arg);
    }
}

// ---- the WebSocket side ----
typedef struct websocket_client { uint32_t id; } websocket_client_t;
typedef enum { CMD_FAIL = -1, CMD_OK = 0 } command_err_t;
typedef struct {
    const char* command;
    command_err_t (*func)(cJSON*, cJSON*, websocket_client_t*);
} websocket_command_t;
static const websocket_command_t* commands[8];
static int command_count;
static void websocket_register_command(const websocket_command_t* c) { commands[command_count++] = c; }
static void websocket_add_error(cJSON* r, const char* message, const char* code) {
    cJSON_AddStringToObject(r, "error", message);
    cJSON_AddStringToObject(r, "code", code);
}

#define TAG accessory_link_tag
#include "../../src/system/accessory_link.c"
#undef TAG
#include "../../src/api/accessories.c"

static bool lock_free(void) { return _lock == 0; }

static char reply[2048];
/** One command, as the web server runs it. Returns its code, "" for none. */
static const char* send(const char* name, const char* text) {
    static char code[32];
    cJSON* command = cJSON_Parse(text);
    TEST_ASSERT_NOT_NULL(command);
    cJSON* response = cJSON_CreateObject();
    websocket_client_t client = { 1 };
    command_err_t err = CMD_FAIL;
    int found = 0;
    for (int i = 0; i < command_count; i++) {
        if (strcmp(commands[i]->command, name) != 0) continue;
        err = commands[i]->func(command, response, &client);
        found++;
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, found, name);
    TEST_ASSERT_EQUAL_INT(0, _lock);
    cJSON* said = cJSON_GetObjectItem(response, "code");
    snprintf(code, sizeof(code), "%s", said != NULL ? said->valuestring : "");
    TEST_ASSERT_EQUAL_INT(err == CMD_OK, code[0] == '\0');
    TEST_ASSERT_TRUE(cJSON_PrintPreallocated(response, reply, sizeof(reply), false));
    cJSON_Delete(command);
    cJSON_Delete(response);
    return code;
}
#define SEND(want, name, text) TEST_ASSERT_EQUAL_STRING_MESSAGE(want, send(name, text), name)
static void bt_status(void) { SEND("", "bluetoothScan", "{\"action\":\"status\"}"); }
static void port_status(void) { SEND("", "accessoryScan", "{\"action\":\"status\"}"); }
#define HAS(text) TEST_ASSERT_TRUE_MESSAGE(strstr(reply, text) != NULL, reply)
#define HAS_NOT(text) TEST_ASSERT_TRUE_MESSAGE(strstr(reply, text) == NULL, reply)
#define TOY "{\"address\":\"c0:11:22:33:44:5e\"}"

static void pass(int ms) {
    now_us += ms * 1000LL;
    dev.inputs_marked = false;
    accessory_link_poll();
    TEST_ASSERT_FALSE_MESSAGE(dev.held, "the hold outlives the wait");
    TEST_ASSERT_FALSE(_waits);
    TEST_ASSERT_FALSE(radio.tls_held);
    TEST_ASSERT_FALSE_MESSAGE(dev.toast_blocks, "a blocking message stays");
    TEST_ASSERT_EQUAL_INT(0, _lock);
}
static void device(void) {
    free(_bluetooth.found);
    free(_port.found);
    free(_registered);
    _bluetooth = (accessory_remote_t){ 0 };
    _port = (accessory_remote_t){ .wired = true };
    _registered = NULL;
    _registered_count = 0;
    _check_asked = _radio = _menu_searches = _port_found_by_menu = false;
    free(radio.owned);
    memset(&dev, 0, sizeof(dev));
    memset(&radio, 0, sizeof(radio));
    memset(&bus, 0, sizeof(bus));
    connect_handler_starts_motor = false;
    waits_flag = accessory_link_waits;
    now_us += 10000000;
    if (command_count == 0) api_register_accessories();
}
static void search_finds_a_toy(void) {
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    HAS("\"scanning\":true");
    pass(30);
    heard(radio.found, "Toy A", 0x5E);
}

void test_accessory_link_search(void) {
    device();
    bt_status();
    TEST_ASSERT_EQUAL_STRING("{\"scanning\":false,\"ended\":null,\"devices\":[],\"connection\":null}", reply);
    search_finds_a_toy();
    heard(radio.found, "Toy A", 0x5E);
    heard(radio.found, "Lamp", 0x01); // no driver plugin
    heard(radio.found, "Toy B", 0x5F);
    TEST_ASSERT_EQUAL_INT(0, dev.waits); // a search does not hold up the main task
    bt_status();
    TEST_ASSERT_EQUAL_STRING(
        "{\"scanning\":true,\"ended\":null,\"devices\":[{\"name\":\"Toy A\",\"address\":\"c0:11:22:33:44:5e\"},"
        "{\"name\":\"Toy B\",\"address\":\"c0:11:22:33:44:5f\"}],\"connection\":null}",
        reply
    );
    // Another client starts and gets the same search; nobody watches it any more; it ends by itself.
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    HAS("Toy B");
    pass(29900);
    TEST_ASSERT_TRUE(radio.searches);
    pass(200);
    TEST_ASSERT_FALSE(radio.searches);
    TEST_ASSERT_EQUAL_INT(1, radio.begun);
    bt_status();
    HAS("\"scanning\":false,\"ended\":\"done\"");
    HAS("Toy B");
    // A late result, then five minutes.
    heard(radio.found, "Toy C", 0x60);
    pass(299000);
    bt_status();
    HAS("Toy B");
    HAS_NOT("Toy C");
    pass(1000);
    TEST_ASSERT_NULL(_bluetooth.found);
    bt_status();
    HAS("\"devices\":[]");
    device();
}

void test_accessory_link_a_toys_advertisement_and_scan_response(void) {
    device();
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    pass(30);
    heard_as(radio.found, "Toy N", true, 0x5E);
    bt_status();
    HAS("\"devices\":[{\"name\":\"Toy N\",\"address\":\"c0:11:22:33:44:5e\"}]");
    heard(radio.found, "Toy Nova", 0x5E);
    heard_as(radio.found, "Toy N", true, 0x5E); // reported again
    bt_status();
    HAS("\"devices\":[{\"name\":\"Toy Nova\",\"address\":\"c0:11:22:33:44:5e\"}]");
    heard_as(radio.found, "Toy L", true, 0x5F);
    heard(radio.found, "Lamp", 0x5F); // what it really is
    heard_as(radio.found, "Lam", true, 0x60);
    heard(radio.found, "Lamp", 0x60);
    bt_status();
    HAS("\"devices\":[{\"name\":\"Toy Nova\",\"address\":\"c0:11:22:33:44:5e\"}]");
    // It is connected by its whole name, the one that its plugin is chosen by.
    SEND("not_found", "bluetoothConnect", "{\"address\":\"c0:11:22:33:44:5f\"}");
    SEND("", "bluetoothConnect", TOY);
    pass(30);
    TEST_ASSERT_EQUAL_STRING("Toy Nova", radio.last.name);
    device();
}

void test_accessory_link_search_stop_and_start_in_one_pass(void) {
    device();
    search_finds_a_toy();
    SEND("", "bluetoothScan", "{\"action\":\"stop\"}");
    HAS("\"ended\":\"stopped\"");
    heard(radio.found, "Toy B", 0x5F);
    bt_status();
    HAS_NOT("Toy B");
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    HAS("\"devices\":[]");
    pass(30);
    TEST_ASSERT_TRUE(radio.searches); // a new one: the radio reports what it has reported before
    TEST_ASSERT_EQUAL_INT(2, radio.begun);
    SEND("", "bluetoothScan", "{\"action\":\"stop\"}");
    pass(30);
    TEST_ASSERT_FALSE(radio.searches);
    // The stack refuses.
    radio.no_search = true;
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    pass(30);
    bt_status();
    HAS("\"scanning\":false,\"ended\":\"failed\"");
    device();
}

void test_accessory_link_what_ends_a_search(void) {
    device();
    search_finds_a_toy();
    dev.mode = 1; // automatic mode
    pass(30);
    TEST_ASSERT_FALSE(radio.searches);
    bt_status();
    HAS("\"ended\":\"session_active\"");
    TEST_ASSERT_EQUAL_INT(1, dev.mode);
    dev.mode = 0;

    search_finds_a_toy();
    radio.off = true; // turned off in the Networking menu: no call into the stack after that
    radio.searches = false;
    pass(30);
    bt_status();
    HAS("\"ended\":\"bluetooth_off\"");
    radio.off = false;

    search_finds_a_toy();
    dev.updating = radio.off = true;
    radio.searches = false;
    pass(30);
    bt_status();
    HAS("\"ended\":\"updating\"");
    device();
}

void test_accessory_link_the_menus_search(void) {
    device();
    search_finds_a_toy();
    bluetooth_manager_scan_callback_t clients = radio.found;
    // The menu closes without having searched: the client's goes on.
    accessory_link_menu_search_stop();
    TEST_ASSERT_TRUE(radio.searches);
    // It searches: its own search, from the beginning.
    static int menu;
    accessory_link_menu_search(clients, &menu);
    TEST_ASSERT_TRUE(radio.searches);
    TEST_ASSERT_EQUAL_PTR(&menu, radio.arg);
    TEST_ASSERT_EQUAL_INT(2, radio.begun);
    pass(30);
    TEST_ASSERT_TRUE_MESSAGE(radio.searches, "the client's end stops the menu's search");
    bt_status();
    HAS("\"scanning\":false,\"ended\":\"device_menu\"");
    HAS("Toy A");
    SEND("busy", "bluetoothScan", "{\"action\":\"start\"}");
    SEND("busy", "bluetoothConnect", TOY);
    SEND("", "bluetoothScan", "{\"action\":\"stop\"}");
    pass(30);
    TEST_ASSERT_TRUE(radio.searches);
    accessory_link_menu_search_stop();
    TEST_ASSERT_FALSE(radio.searches);
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    pass(30);
    TEST_ASSERT_TRUE(radio.searches);
    // The menu connects one: the client's search ends with it.
    ble_addr_t address = { .val = { 9 } };
    int error;
    menu_stop_before_wait();
    TEST_ASSERT_EQUAL_INT(ACCESSORY_CONNECTED, accessory_link_pair(accessory_link_peer(&address, "Toy M"), &error));
    pass(30);
    bt_status();
    HAS("\"ended\":\"connecting\"");
    HAS("\"connection\":null");
    // The menu's begins between a client's request and the main task's look at it.
    SEND("", "bluetoothScan", "{\"action\":\"start\"}");
    accessory_link_menu_search(clients, &menu);
    pass(30);
    TEST_ASSERT_EQUAL_PTR(&menu, radio.arg);
    TEST_ASSERT_TRUE(radio.searches);
    device();
}

static void client_during_wait(void) {
    // Everything that would have to wait for the main task, or start something, is refused at once.
    SEND("busy", "bluetoothConnect", TOY);
    SEND("busy", "accessoryConnect", "{\"address\":\"50\"}");
    if (_port.search == ACCESSORY_IDLE) SEND("busy", "accessoryScan", "{\"action\":\"start\"}");
    SEND("busy", "bluetoothScan", "{\"action\":\"start\"}");
    SEND("", "accessoryList", "{}");
    bt_status();
}

void test_accessory_link_connect(void) {
    static const struct {
        int stack;
        bool no_driver, bound;
        const char *state, *toast;
    } c[] = {
        { 0, false, false, "connected", "Connected!" },
        { 0, true, false, "no_driver", "Unable to find suitable driver." },
        { BLE_HS_EDONE, false, true, "already_connected", "Already connected." },
        { BLE_HS_EDONE, false, false, "still_disconnecting", "Still disconnecting. Try again." },
        { BLUETOOTH_CONNECT_PHONE_SLOT, false, false, "phone_slot", "Bluetooth Remote\nkeeps a link free:\ntwo toys at most." },
        { BLUETOOTH_CONNECT_NO_RESULT, false, false, "failed", "Failed to connect." },
        { 13, false, false, "failed", "Failed to connect: 13" },
    };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        device();
        SEND("not_found", "bluetoothConnect", TOY);
        search_finds_a_toy();
        radio.connect_result = c[i].stack;
        radio.no_driver = c[i].no_driver;
        radio.bound = c[i].bound;
        dev.while_waiting = client_during_wait;
        dev.toys_told = 80; // the motor was set to 0 only just now
        SEND("", "bluetoothConnect", TOY);
        TEST_ASSERT_EQUAL_STRING("{\"connecting\":true}", reply);
        TEST_ASSERT_EQUAL_INT(0, dev.waits);
        bt_status();
        HAS("\"state\":\"connecting\"");
        SEND("busy", "bluetoothConnect", TOY);
        pass(30);
        TEST_ASSERT_TRUE(dev.waits > 0);
        TEST_ASSERT_EQUAL_STRING(c[i].toast, dev.toast);
        const uint8_t order[6] = { 0x5E, 0x44, 0x33, 0x22, 0x11, 0xC0 };
        TEST_ASSERT_EQUAL_MEMORY(order, radio.last.addr.val, 6);
        TEST_ASSERT_EQUAL_UINT8(1, radio.last.addr.type);
        TEST_ASSERT_EQUAL_STRING("Toy A", radio.last.name);
        bt_status();
        char want[120];
        snprintf(
            want, sizeof(want),
            "\"connection\":{\"name\":\"Toy A\",\"address\":\"c0:11:22:33:44:5e\",\"state\":\"%s\"}", c[i].state
        );
        HAS(want);
        HAS("\"scanning\":false,\"ended\":\"connecting\"");
        pass(30);
        TEST_ASSERT_FALSE(radio.searches);
        TEST_ASSERT_TRUE(start_motor()); // and everything is as before
    }
    device();
}

void test_accessory_link_a_plugin_may_take_the_motor_when_connected(void) {
    device();
    search_finds_a_toy();
    connect_handler_starts_motor = true;
    SEND("", "bluetoothConnect", TOY);
    pass(30);
    bt_status();
    HAS("\"state\":\"connected\"");
    TEST_ASSERT_EQUAL_INT(100, dev.motor);
    device();
}

void test_accessory_link_refused_by_command_and_again_by_the_main_task(void) {
    static const struct {
        const char* why;
        bool* flag;
        bool search_too, port_too;
    } c[] = {
        { "locked", &dev.locked, true, true },
        { "updating", &dev.updating, true, true },
        { "session_active", (bool*)&dev.motor, true, true },
        { "busy", &dev.installing, true, true },
        { "busy", &dev.loading, true, true },
        { "busy", &dev.setup, true, true },
        { "bluetooth_off", &radio.off, true, false },
        { "phone_slot", &radio.phone_slot, false, false },
    };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        device();
        bus.plugged = 1;
        SEND("", "accessoryScan", "{\"action\":\"start\"}");
        pass(30);
        search_finds_a_toy();
        SEND("", "bluetoothScan", "{\"action\":\"stop\"}");
        pass(30);
        int waits = dev.waits, begun = radio.begun;

        *c[i].flag = true;
        SEND(c[i].why, "bluetoothConnect", TOY);
        if (c[i].search_too) SEND(c[i].why, "bluetoothScan", "{\"action\":\"start\"}");
        if (c[i].port_too) SEND(c[i].why, "accessoryScan", "{\"action\":\"start\"}");
        if (c[i].port_too) SEND(c[i].why, "accessoryConnect", "{\"address\":\"50\"}");

        // Accepted, and it comes up before the main task gets to it. One at a time.
        *c[i].flag = false;
        SEND("", "bluetoothConnect", TOY);
        *c[i].flag = true;
        pass(30);
        bt_status();
        char want[40];
        snprintf(want, sizeof(want), "\"state\":\"%s\"", c[i].why);
        HAS(want);
        snprintf(want, sizeof(want), "\"ended\":\"%s\"", c[i].why);
        if (c[i].search_too) {
            *c[i].flag = false;
            SEND("", "bluetoothScan", "{\"action\":\"start\"}");
            *c[i].flag = true;
            pass(30);
            bt_status();
            HAS(want);
        }
        if (c[i].port_too) {
            *c[i].flag = false;
            SEND("", "accessoryScan", "{\"action\":\"start\"}");
            *c[i].flag = true;
            pass(30);
            port_status();
            HAS(want);
        }
        TEST_ASSERT_EQUAL_INT_MESSAGE(waits, dev.waits, c[i].why); // nothing blocked
        TEST_ASSERT_EQUAL_INT(begun, radio.begun);
        TEST_ASSERT_TRUE(*c[i].flag); // and what ran goes on
    }
    device();
    for (int phase = CALIBRATE_OFF; phase <= CALIBRATE_RESULT; phase++) {
        dev.calibration = phase;
        bool measures = phase != CALIBRATE_OFF && phase != CALIBRATE_RESULT;
        SEND(measures ? "busy" : "", "accessoryScan", "{\"action\":\"start\"}");
        pass(30);
    }
    device();
}

static bool slipped_in;
static void client_starts_motor(void) { slipped_in |= start_motor(); }

// The main task's look and its wait are one step for everybody else: a motor that somebody starts is
// either seen (refused, and it runs on) or does not start. It is never stopped for a client's wish.
void test_accessory_link_nothing_slips_in_before_the_wait(void) {
    device();
    bus.plugged = 1;
    search_finds_a_toy();
    slipped_in = false;
    SEND("", "bluetoothConnect", TOY);
    dev.while_looking = client_starts_motor;
    pass(30);
    TEST_ASSERT_FALSE(slipped_in);
    dev.while_looking = NULL;
    SEND("", "accessoryScan", "{\"action\":\"start\"}");
    dev.while_looking = client_starts_motor;
    pass(30);
    TEST_ASSERT_FALSE(slipped_in);
    TEST_ASSERT_TRUE(dev.waits > 0);
    device();
}

// A stop just before the wait, whenever it comes: plugins and toys hear of it first.
void test_accessory_link_a_stop_just_before_the_wait(void) {
    for (int looking = 0; looking < 2; looking++) {
        for (int port = 0; port < 2; port++) {
            device();
            bus.plugged = 1;
            if (port) {
                SEND("", "accessoryScan", "{\"action\":\"start\"}");
            } else {
                search_finds_a_toy();
                SEND("", "bluetoothConnect", TOY);
            }
            dev.motor = 0;
            if (looking) dev.while_looking = stop_comes;
            else stop_comes();
            pass(30);
            TEST_ASSERT_EQUAL_INT(1, dev.waits > 0); // main_waits() has looked
        }
    }
    // The menus: between their stop, which waits for toys, and the hold.
    device();
    ble_addr_t address = { .val = { 9 } };
    int error;
    menu_stop_before_wait();
    stop_comes();
    accessory_link_pair(accessory_link_peer(&address, "Toy M"), &error);
    TEST_ASSERT_TRUE(dev.waits > 0);
    menu_stop_before_wait();
    stop_comes();
    accessory_link_port_search(NULL, NULL);
    device();
}

void test_accessory_link_the_main_task_was_held_up(void) {
    device();
    search_finds_a_toy();
    SEND("", "bluetoothConnect", TOY);
    pass(3100); // a menu held it up: nobody expects this connection any more
    TEST_ASSERT_EQUAL_INT(0, dev.waits);
    bt_status();
    HAS("\"state\":\"busy\"");
    device();
}

void test_accessory_link_port(void) {
    device();
    bus.plugged = 2;
    dev.while_waiting = client_during_wait;
    dev.toys_told = 80;
    SEND("not_found", "accessoryConnect", "{\"address\":\"50\"}");
    SEND("", "accessoryScan", "{\"action\":\"start\"}");
    HAS("\"scanning\":true");
    TEST_ASSERT_EQUAL_INT(0, dev.waits);
    pass(30);
    TEST_ASSERT_TRUE(dev.waits > 0);
    TEST_ASSERT_EQUAL_STRING("", dev.toast);
    port_status();
    TEST_ASSERT_EQUAL_STRING(
        "{\"scanning\":false,\"ended\":\"done\",\"devices\":[{\"name\":\"Device 0\",\"address\":\"50\"},"
        "{\"name\":\"Device 1\",\"address\":\"51\"}],\"connection\":null}",
        reply
    );
    static const struct { maus_bus_err_t err; const char* state; } c[] = {
        { MAUS_BUS_NOT_SUPPORTED, "unsupported" },
        { MAUS_BUS_NO_MEMORY, "no_memory" },
        { MAUS_BUS_FAIL, "failed" },
        { MAUS_BUS_OK, "connected" },
    };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        bus.register_result = c[i].err;
        dev.toys_told = 80; // the accessory ran before
        SEND("", "accessoryConnect", "{\"address\":\"50\"}");
        pass(30);
        port_status();
        char want[40];
        snprintf(want, sizeof(want), "\"state\":\"%s\"", c[i].state);
        HAS(want);
        TEST_ASSERT_EQUAL_INT(c[i].err == MAUS_BUS_OK ? 0 : 80, dev.toys_told);
    }
    SEND("", "accessoryList", "{}");
    TEST_ASSERT_EQUAL_STRING("{\"devices\":[{\"name\":\"Device\",\"address\":\"50\",\"answers\":true}]}", reply);
    // The menu closes: the client's list still counts. Then the menu searches: it does not.
    accessory_link_port_menu_close();
    SEND("", "accessoryConnect", "{\"address\":\"51\"}");
    pass(30);
    accessory_link_port_menu_begin();
    port_status();
    HAS("\"ended\":\"device_menu\",\"devices\":[]");
    SEND("not_found", "accessoryConnect", "{\"address\":\"50\"}");
    menu_stop_before_wait();
    accessory_link_port_search(on_device_found, NULL); // the menu's; nothing of it is the client's
    port_status();
    HAS("\"devices\":[]");
    accessory_link_port_menu_close();
    TEST_ASSERT_FALSE(bus.scanned);
    // Five minutes: the library's list goes with the client's.
    SEND("", "accessoryScan", "{\"action\":\"start\"}");
    pass(30);
    pass(300000);
    TEST_ASSERT_NULL(_port.found);
    TEST_ASSERT_FALSE(bus.scanned);
    device();
}

void test_accessory_link_is_it_still_there(void) {
    device();
    bus.registered = 1;
    SEND("", "accessoryList", "{}");
    pass(3000);
    TEST_ASSERT_EQUAL_INT(1, bus.probes);
    bus.silent = true; // unplugged
    SEND("", "accessoryList", "{}");
    HAS("\"answers\":true"); // as it was; asked again for the next reply
    pass(100);
    TEST_ASSERT_EQUAL_INT(1, bus.probes); // every 2 s at most
    dev.motor = 100;
    pass(5000); // not during a session
    TEST_ASSERT_EQUAL_INT(1, bus.probes);
    dev.motor = 0;
    pass(30);
    SEND("", "accessoryList", "{}");
    HAS("\"answers\":false");
    // Nobody asks: the bus is left alone. More than there is room for: the first eight.
    pass(5000);
    int probes = bus.probes;
    pass(5000);
    TEST_ASSERT_EQUAL_INT(probes, bus.probes);
    bus.registered = 12;
    accessory_link_check();
    pass(3000);
    TEST_ASSERT_EQUAL_size_t(REGISTERED_MAX, _registered_count);
    device();
}

void test_accessory_link_arguments_and_disconnect(void) {
    device();
    static const char* const bad[] = { "{}", "null", "true", "\"start\"", "{\"action\":1}", "{\"action\":\"begin\"}" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        SEND("invalid_argument", "bluetoothScan", bad[i]);
        SEND("invalid_argument", "accessoryScan", bad[i]);
        SEND("invalid_argument", "bluetoothConnect", bad[i]);
        SEND("invalid_argument", "bluetoothDisconnect", bad[i]);
        SEND("invalid_argument", "accessoryConnect", bad[i]);
    }
    SEND("invalid_argument", "accessoryScan", "{\"action\":\"stop\"}"); // it cannot be stopped
    SEND("not_found", "bluetoothDisconnect", TOY);
    // At any time: locked, in a session.
    radio.bound = dev.locked = true;
    dev.motor = 100;
    SEND("", "bluetoothDisconnect", TOY);
    TEST_ASSERT_EQUAL_STRING("c0:11:22:33:44:5e", dropped);
    TEST_ASSERT_EQUAL_INT(100, dev.motor);
    device();
}
