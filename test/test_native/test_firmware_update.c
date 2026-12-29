/**
 * A firmware update from a web page, whole: src/api/firmware.c, src/update_session.c, src/update_mode.c
 * and src/util/firmware_job.c as they are, on a pretend device: two app partitions and the boot record in
 * flash that erases by sector, writes by page and can lose power at each of these steps; a motor, toys, a
 * recording, other clients. What must hold at every step:
 *   - the partition the device starts from holds a whole, undamaged image;
 *   - the running firmware's partition is not touched;
 *   - nothing is written into flash that was not erased, no sector is erased twice or after it was
 *     written, and none past the one the image ends in;
 *   - from the moment update mode is on nothing turns the motor on;
 *   - whatever ends the update, update mode is off soon after, and Bluetooth is back.
 */
#define __native_stub_cJSON_h
// The names the real ones have here (test_config_rename.c).
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject
#include "../vendor/cjson/cJSON.h"

// Headers of the firmware that need the device's libraries: what the two files use of them.
#define __orgasm_control_h
#define __data_logger_h
#define __system__action_manager_c
#define __websocket_handler_h
#define __ui__toast_h
#define __ui__control_lock_h
#define __update_manager_h
#define __edge_o_matic__accessory_port_h
#define __edge_o_matic__bluetooth_manager_h
#define __system__event_manager_h
#define __edge_o_matic__version_h
#define __SEMVER_H
#define __http_server_h
#define __wifi_manager_h
#define __system__accessory_link_h

#include "config.h"
#include "esp_err.h"
#include "util/accessory_halt.h"
#include "util/firmware_job.h"
// The pretend flash has blocks of three sectors where the real one has sixteen: its image of ten sectors
// is then erased in four steps, the last a short one, as the real 1.6 MB are in 26. The real step's sums:
// test_firmware_update_erase_steps_of_the_real_flash.
enum { REAL_ERASE_STEP = FIRMWARE_ERASE_STEP };
#undef FIRMWARE_ERASE_STEP
#define FIRMWARE_ERASE_STEP (3 * 4096u)
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

static int64_t now_us;
#define esp_timer_get_time fw_test_time
static int64_t fw_test_time(void) { return now_us; }
#define __esp_timer_h

// ---- the pretend device ----
#define OC_MANUAL_CONTROL 0
#define OC_AUTOMATIC 1
#define EVT_MODE_SET "EVT_MODE_SET"
static struct {
    int motor, mode;
    bool locked, recording, plugin_install, on_trial;
    bool connecting; // an accessory, or a search for one
    int toys;            // connected
    bool toy_stays;      // will not disconnect
    bool bt;             // Bluetooth runs
    int bt_starts;
    int accessory;       // what the next halts answer
    int mode_events;
    bool feed_newer, feed_bad;
    int online_err;
    const char* toast;
    void (*while_waiting)(void); // another client, while the main task waits for the toys
    void (*in_download)(int step);
} dev;

static bool orgasm_control_session_running(void) { return dev.motor > 0 || dev.mode != 0; }
static int orgasm_control_get_output_mode(void) { return dev.mode; }
static void orgasm_control_set_motor_speed(int speed);
static void orgasm_control_set_output_mode(int mode);
static bool data_logger_file_open(void) { return dev.recording; }
static void data_logger_stop_recording(void) { dev.recording = false; }
static bool action_manager_live_busy(void) { return false; }
bool api_plugin_install_active(void) { return dev.plugin_install; }
static bool accessory_link_waits(void) { return dev.connecting; }
#define ACCESSORY_LINK_WAITS_TEXT "connecting"
static bool control_lock_is_locked(void) { return dev.locked; }
static void event_manager_dispatch(const char* event, void* p, int arg) { dev.mode_events++; }

static accessory_halt_t accessory_driver_halt(void) { return (accessory_halt_t)dev.accessory; }

static bool bluetooth_manager_has_connections(void) { return dev.toys > 0; }
static bool bluetooth_manager_is_running(void) { return dev.bt; }
static bool bluetooth_manager_deinit(void) { dev.bt = false; return true; }
static bool bluetooth_manager_start(void) { dev.bt = true; dev.bt_starts++; return true; }

#define ui_toast(fmt, text) (dev.toast = (text))
#define ui_toast_blocking(fmt, text) (dev.toast = (text))
#define ui_toast_set_progress(done, total) ((void)(done), (void)(total))

#define __menus__common_h
static void menu_stop_before_wait(void) { dev.motor = 0; dev.mode = 0; }
static void menu_toast_bluetooth_start_failed(void) {}
static bool menu_disconnect_accessories(void) {
    if (dev.while_waiting) dev.while_waiting();
    if (dev.toys > 0 && !dev.toy_stays) dev.toys = 0;
    return dev.toys == 0;
}

typedef struct { int major, minor, patch; } semver_t;
static const char* EOM_VERSION = "2.1.3";
static semver_t EOM_PARSED_VERSION = { 2, 1, 3 };
static bool EOM_VERSION_VALID = true;
static int semver_parse(const char* s, semver_t* v) { return sscanf(s, "%d.%d.%d", &v->major, &v->minor, &v->patch) == 3 ? 0 : -1; }
static int semver_compare(semver_t a, semver_t b) {
    int x = a.major * 10000 + a.minor * 100 + a.patch, y = b.major * 10000 + b.minor * 100 + b.patch;
    return x < y ? -1 : x > y;
}
static void semver_free(semver_t* v) {}

typedef enum { UM_UPDATE_NOT_CHECKED, UM_UPDATE_AVAILABLE, UM_UPDATE_NOT_AVAILABLE } um_update_status_t;
typedef enum { UM_PROG_PREFLIGHT_DATA, UM_PROG_PREFLIGHT_DONE, UM_PROG_PREFLIGHT_ERROR, UM_PROG_PAYLOAD_DATA, UM_PROG_PAYLOAD_DONE } um_progress_event_t;
typedef void um_progress_callback_t(um_progress_event_t, int, int, void*);
typedef bool um_stop_callback_t(void*);
static const char* update_manager_project_name(void) { return "edge-o-matic-3000"; }
static um_update_status_t update_manager_check_online_updates(void) {
    return dev.feed_bad ? UM_UPDATE_NOT_CHECKED : dev.feed_newer ? UM_UPDATE_AVAILABLE : UM_UPDATE_NOT_AVAILABLE;
}
static esp_err_t update_manager_update_from_web(um_progress_callback_t* progress, um_stop_callback_t* stop, void* arg);

// The WebSocket side: the commands as they are registered, and their errors.
typedef struct websocket_client { uint32_t id; bool own_page; } websocket_client_t;
typedef enum { CMD_FAIL = -1, CMD_OK = 0, CMD_NOT_FOUND = 255 } command_err_t;
typedef struct {
    const char* command;
    command_err_t (*func)(cJSON*, cJSON*, websocket_client_t*);
    bool during_update;
} websocket_command_t;
#define WS_MAX_INBOUND_FRAME 4096
static const websocket_command_t* commands[4];
static int command_count;
static void websocket_register_command(const websocket_command_t* c) { commands[command_count++] = c; }
static void websocket_add_error(cJSON* r, const char* message, const char* code) {
    cJSON_AddStringToObject(r, "error", message);
    cJSON_AddStringToObject(r, "code", code);
}
static uint16_t dev_port = 80;
static void http_server_get_address(bool* https, uint16_t* port) { *https = false; *port = dev_port; }
static const char* wifi_manager_get_local_ip(void) { return "192.168.1.20"; }
static bool websocket_close_all(uint32_t ms) { return true; }

// The lock: taking it twice would hang the device.
static int lock_held;
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return &lock_held; }
int xSemaphoreTake(SemaphoreHandle_t m, TickType_t t) { TEST_ASSERT_EQUAL_INT_MESSAGE(0, lock_held, "lock taken twice"); return lock_held = 1; }
int xSemaphoreGive(SemaphoreHandle_t m) { TEST_ASSERT_EQUAL_INT(1, lock_held); lock_held = 0; return 1; }
TickType_t xTaskGetTickCount(void) { return (TickType_t)(now_us / 10000); }
static bool drain_starts_motor;
static int draining; // passes until the background work under way has ended
void vTaskDelay(TickType_t ticks);

static jmp_buf power, restart_to;
#define esp_restart() longjmp(restart_to, 1)
#define config_flush_for_restart(ms) ((void)0)

#include "../../src/update_mode.c"
#include "../../src/update_session.c"
#include "../../src/util/firmware_job.c"
#include "../../src/api/firmware.c"
#include "firmware_heads.h"

void vTaskDelay(TickType_t ticks) {
    now_us += ticks * 10000LL;
    if (draining > 0 && --draining == 0) {
        if (drain_starts_motor) dev.motor = 90; // its last act; the gate let it in before the update
        update_mode_end_work();
    }
}
static void orgasm_control_set_motor_speed(int speed) { if (speed == 0 || !update_mode_active()) dev.motor = speed; }
static void orgasm_control_set_output_mode(int mode) { if (mode == 0 || !update_mode_active()) dev.mode = mode; }

// ---- the pretend flash ----
#define SLOT (48 * 1024)
#define SECTOR 4096
#define PAGE 256
static uint8_t slot[2][SLOT], slot0_before[SLOT];
static const esp_partition_t part[2] = { { 0x10000, SLOT, "app0" }, { 0x1F0000, SLOT, "app1" } };
static struct { uint32_t seq; bool valid; } otadata[2]; // the record of each slot; the highest valid one is started
// erased: slot 1 is erased from its beginning up to here, since the update was begun.
static struct { bool open; uint32_t wrote, erased; int handle; } ota;
static int steps, cut_at, fail_erase_at, fail_write_at; // -1: never
static int erases, writes, erase_calls; // sectors, pages and erase requests since power-on
static bool fail_begin, fail_boot;
static uint8_t file[SLOT]; // what the page sends
static uint32_t file_size;

static bool _whole_image(const uint8_t* s);
static int _boot_slot(void) {
    if (!otadata[0].valid) return otadata[1].valid ? 1 : -1;
    return otadata[1].valid && otadata[1].seq > otadata[0].seq ? 1 : 0;
}
static void _invariant(void) {
    int boot = _boot_slot();
    TEST_ASSERT_TRUE_MESSAGE(boot >= 0, "nothing to start from");
    TEST_ASSERT_TRUE_MESSAGE(_whole_image(slot[boot]), "starts from a damaged image");
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(slot0_before, slot[0], SLOT, "the running firmware was changed");
}
/** One step of the flash; the power may go right after it. */
static void _step(void) {
    _invariant();
    if (steps++ == cut_at) longjmp(power, 1);
}
static void _hash(const uint8_t* s, uint32_t n, uint8_t* out) {
    uint64_t h = 14695981039346656037ull;
    for (uint32_t i = 0; i < n; i++) h = (h ^ s[i]) * 1099511628211ull;
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(h >> (i % 8 * 8)) ^ i;
}
static uint32_t _le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
/** As esp_image_verify: walks the segments, then the hash behind them. */
static bool _whole_image(const uint8_t* s) {
    if (s[0] != 0xE9 || s[1] == 0 || s[1] > 16) return false;
    uint32_t at = 24;
    for (int i = 0; i < s[1]; i++) {
        if (at + 8 > SLOT) return false;
        uint32_t len = _le32(s + at + 4);
        if (len > SLOT - at - 8) return false;
        at += 8 + len;
    }
    at = (at + 16) & ~15u;
    uint8_t hash[32];
    if (at + 32 > SLOT) return false;
    _hash(s, at, hash);
    return memcmp(hash, s + at, 32) == 0;
}

const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t* from) { return &part[1]; }
const esp_partition_t* esp_ota_get_running_partition(void) { return &part[0]; }
esp_err_t esp_ota_get_state_partition(const esp_partition_t* p, esp_ota_img_states_t* state) {
    *state = dev.on_trial ? ESP_OTA_IMG_PENDING_VERIFY : ESP_OTA_IMG_VALID;
    return ESP_OK;
}
/** Erases sectors of the free partition, each a step of the flash: the next ones, of the image, once. */
static esp_err_t _erase(uint32_t offset, uint32_t size) {
    erase_calls++;
    TEST_ASSERT_TRUE(update_mode_active());
    TEST_ASSERT_TRUE_MESSAGE(size > 0 && offset % SECTOR == 0 && size % SECTOR == 0, "whole sectors");
    TEST_ASSERT_TRUE_MESSAGE(size <= FIRMWARE_ERASE_STEP, "more than a step: every task waits for that long");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(ota.erased, offset, "not where the last erase ended: a sector twice, or one left out");
    TEST_ASSERT_TRUE_MESSAGE(offset + size <= (file_size + SECTOR - 1) / SECTOR * SECTOR, "past the image's last sector");
    for (uint32_t at = offset; at < offset + size; at += SECTOR) {
        if (erases++ == fail_erase_at) return ESP_FAIL;
        memset(slot[1] + at, 0xFF, SECTOR);
        ota.erased = at + SECTOR;
        _step();
    }
    return ESP_OK;
}
/** With a size, as the upload begins it: that much is erased now, and esp_ota_write erases nothing. */
esp_err_t esp_ota_begin(const esp_partition_t* p, size_t size, esp_ota_handle_t* handle) {
    TEST_ASSERT_EQUAL_PTR(&part[1], p);
    TEST_ASSERT_FALSE_MESSAGE(ota.open, "the last update was not closed");
    TEST_ASSERT_TRUE(update_mode_active());
    if (fail_begin) return ESP_FAIL;
    // As ESP-IDF 6.1: the handle is there before the erase, and stays when the erase fails.
    ota.open = true;
    ota.wrote = ota.erased = 0;
    *handle = ++ota.handle;
    if (_erase(0, (uint32_t)size) != ESP_OK) return ESP_FAIL;
    otadata[1].valid = false; // as ESP-IDF: what is overwritten is not started any more
    _step();
    return ESP_OK;
}
/** As ESP-IDF: nothing past the partition's end. */
esp_err_t esp_partition_erase_range(const esp_partition_t* p, size_t offset, size_t size) {
    TEST_ASSERT_EQUAL_PTR_MESSAGE(&part[1], p, "another partition than the free one is erased");
    TEST_ASSERT_TRUE(ota.open);
    TEST_ASSERT_TRUE_MESSAGE(offset <= SLOT && size <= SLOT - offset, "erased past the partition's end");
    return _erase((uint32_t)offset, (uint32_t)size);
}
esp_err_t esp_ota_write(esp_ota_handle_t handle, const void* data, size_t size) {
    TEST_ASSERT_TRUE(ota.open && handle == (esp_ota_handle_t)ota.handle);
    TEST_ASSERT_TRUE(update_mode_active());
    TEST_ASSERT_TRUE_MESSAGE(ota.wrote + size <= ota.erased, "written into flash that was not erased");
    const uint8_t* bytes = data;
    for (size_t i = 0; i < size;) {
        size_t n = PAGE - (ota.wrote + i) % PAGE;
        if (n > size - i) n = size - i;
        if (writes++ == fail_write_at) return ESP_FAIL;
        for (size_t k = 0; k < n; k++) slot[1][ota.wrote + i + k] &= bytes[i + k];
        i += n;
        _step();
    }
    ota.wrote += size;
    return ESP_OK;
}
esp_err_t esp_ota_end(esp_ota_handle_t handle) {
    TEST_ASSERT_TRUE(ota.open);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, lock_held, "the web server would wait for the check");
    ota.open = false;
    return _whole_image(slot[1]) ? ESP_OK : ESP_ERR_OTA_VALIDATE_FAILED;
}
esp_err_t esp_ota_abort(esp_ota_handle_t handle) {
    if (handle == 0) return ESP_FAIL; // as ESP-IDF: there is no such update
    TEST_ASSERT_TRUE(ota.open && handle == (esp_ota_handle_t)ota.handle);
    ota.open = false;
    return ESP_OK;
}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t* p) {
    TEST_ASSERT_TRUE_MESSAGE(_whole_image(slot[1]), "boot partition set to a damaged image");
    if (fail_boot) return ESP_FAIL;
    otadata[1].valid = false;
    _step();
    otadata[1].seq = otadata[0].seq + 1;
    otadata[1].valid = true;
    _step();
    return ESP_OK;
}

// ---- the file, and what a page does ----
static void _make_image(uint8_t* out, uint32_t* size, uint8_t fill) {
    static const uint32_t lengths[3] = { 20004, 9000, 11012 };
    memcpy(out, real_app61.head, 288);
    memcpy(out + 48, "2.1.4\0", 6);
    out[1] = 3;
    uint32_t at = 24;
    for (int i = 0; i < 3; i++) {
        if (i > 0) memset(out + at, 0x40, 4);
        for (int k = 0; k < 4; k++) out[at + 4 + k] = (uint8_t)(lengths[i] >> (8 * k));
        for (uint32_t k = i == 0 ? 288 - 32 : 0; k < lengths[i]; k++) out[at + 8 + k] = (uint8_t)(k * 7 + fill);
        at += 8 + lengths[i];
    }
    uint32_t end = (at + 16) & ~15u;
    memset(out + at, 0, end - at);
    _hash(out, end, out + end);
    *size = end + 32;
}

static websocket_client_t page = { 7, true }, other = { 9, true };
static cJSON* reply;
static const char* _text(const char* key) {
    cJSON* i = cJSON_GetObjectItem(reply, key);
    return cJSON_IsString(i) ? i->valuestring : "";
}
#define CODE(want) TEST_ASSERT_EQUAL_STRING(want, _text("code"))
static void _send(websocket_client_t* from, const char* command, cJSON* arg) {
    cJSON_Delete(reply);
    reply = cJSON_CreateObject();
    int i = 0;
    while (strcmp(commands[i]->command, command)) i++;
    TEST_ASSERT_TRUE(commands[i]->during_update);
    commands[i]->func(arg, reply, from);
    cJSON_Delete(arg);
    TEST_ASSERT_EQUAL_INT(0, lock_held);
}
static cJSON* _about_file(bool check) {
    char head[BASE64_ENCODED_LEN(288) + 1];
    base64_encode(file, 288, head);
    cJSON* arg = cJSON_CreateObject();
    cJSON_AddNumberToObject(arg, "size", file_size);
    cJSON_AddStringToObject(arg, "head", head);
    cJSON* segments = cJSON_AddArrayToObject(arg, "segments");
    for (uint32_t at = 24, i = 0; i < file[1]; i++, at += 8 + _le32(file + at + 4)) {
        cJSON_AddItemToArray(segments, cJSON_CreateNumber(_le32(file + at + 4)));
    }
    if (check) cJSON_AddTrueToObject(arg, "check");
    return arg;
}
static void _abort_from(websocket_client_t* from) {
    cJSON* arg = cJSON_CreateObject();
    cJSON_AddTrueToObject(arg, "abort");
    _send(from, "firmwareUpload", arg);
}
static const char* _state(void) {
    _send(&other, "firmwareInfo", cJSON_CreateObject());
    return _text("state");
}
static const char* _piece(websocket_client_t* from, uint32_t offset, uint32_t len) {
    static uint8_t frame[4096];
    static char text[160], code[32];
    for (int i = 0; i < 4; i++) frame[i] = (uint8_t)(offset >> (8 * i));
    memcpy(frame + 4, file + offset, len);
    api_firmware_piece(from, frame, len + 4, text, sizeof(text));
    cJSON* r = cJSON_GetObjectItem(cJSON_Parse(text), "firmwareUpload");
    TEST_ASSERT_NOT_NULL_MESSAGE(r, text);
    cJSON* c = cJSON_GetObjectItem(r, "code");
    snprintf(code, sizeof(code), "%s", c ? c->valuestring : "");
    if (!c) TEST_ASSERT_EQUAL_UINT32(offset + len, cJSON_GetObjectItem(r, "next")->valueint);
    return code;
}
/** A client, or a button, that tries to run the motor: as the commands do, through update mode's gate. */
static void _someone_starts_the_motor(void) {
    if (!update_mode_try_work()) return;
    orgasm_control_set_motor_speed(120);
    update_mode_end_work();
}
/** One pass of the main loop. */
static void _pass(void) {
    api_firmware_tick();
    now_us += 10000;
    TEST_ASSERT_EQUAL_INT(0, lock_held);
    if (update_mode_active()) {
        orgasm_control_set_motor_speed(200); // no gate: what a plugin or a menu does
        _someone_starts_the_motor();
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, dev.motor, "motor on during an update");
    }
    _invariant();
}

static char feed_url[] = "https://example.org/feed", no_url[] = "";
static void _power_on(void) {
    uint32_t size;
    memset(&dev, 0, sizeof(dev));
    dev.bt = true;
    memset(slot[1], 0x5A, SLOT);
    _make_image(slot[0], &size, 1);
    memcpy(slot0_before, slot[0], SLOT);
    _make_image(file, &file_size, 99);
    otadata[0].seq = 5;
    otadata[0].valid = true;
    otadata[1].seq = 4;
    otadata[1].valid = false;
    ota.open = false;
    ota.handle = 0;
    steps = erases = writes = erase_calls = 0;
    cut_at = fail_erase_at = fail_write_at = -1;
    fail_begin = fail_boot = false;
    free(job.image);
    memset(&job, 0, sizeof(job));
    updating = false;
    active_workers = 0;
    draining = 0;
    drain_starts_motor = false;
    owner = UPDATE_BY_NOBODY;
    bt_paused = false;
    lock_held = 0;
    Config.remote_update_url = feed_url;
    if (command_count == 0) api_register_firmware();
}

/** The whole upload in pieces of `len`; stops before piece `until`. Returns pieces sent. */
static int _upload(uint32_t len, int until) {
    _send(&page, "firmwareUpload", _about_file(false));
    CODE("");
    TEST_ASSERT_EQUAL_STRING("preparing", _text("state"));
    TEST_ASSERT_EQUAL_STRING("no_upload", _piece(&page, 0, 100)); // not yet
    _pass();
    TEST_ASSERT_EQUAL_STRING("receiving", _state());
    int n = 0;
    for (uint32_t at = 0; at < file_size && n != until; at += len, n++) {
        TEST_ASSERT_EQUAL_STRING("", _piece(&page, at, file_size - at < len ? file_size - at : len));
        _invariant();
        if (at + len >= file_size) return n + 1;
        if (n % 3 == 0) _pass();
    }
    return n;
}
/** Runs the main loop until the restart (true) or until the update is over. */
static bool _finish(int passes) {
    if (setjmp(restart_to)) return true;
    for (int i = 0; i < passes && job.state != FIRMWARE_JOB_IDLE; i++) _pass();
    return false;
}
/** Over: the old firmware runs on, everything works again, and `why` is said. */
static void _is_over(const char* why) {
    TEST_ASSERT_EQUAL_STRING("idle", _state());
    TEST_ASSERT_EQUAL_STRING(why, _text("result"));
    TEST_ASSERT_FALSE(update_mode_active());
    TEST_ASSERT_FALSE_MESSAGE(ota.open, "the partition is still held");
    TEST_ASSERT_TRUE_MESSAGE(dev.bt, "Bluetooth is not back");
    TEST_ASSERT_EQUAL_INT(0, _boot_slot());
    TEST_ASSERT_NULL(job.image);
    _someone_starts_the_motor();
    TEST_ASSERT_EQUAL_INT_MESSAGE(120, dev.motor, "the device does not work again");
    dev.motor = 0;
}

// ---- tests ----

void test_firmware_update_upload(void) {
    const uint32_t sizes[] = { 4092, 4091, 1021, 77 };
    for (size_t i = 0; i < 4; i++) {
        _power_on();
        dev.toys = 2;
        _upload(sizes[i], -1);
        TEST_ASSERT_EQUAL_STRING("verifying", _state());
        TEST_ASSERT_EQUAL_INT(0, _boot_slot()); // not before the check
        TEST_ASSERT_EQUAL_INT(0, dev.toys);
        TEST_ASSERT_TRUE(_finish(10));
        TEST_ASSERT_EQUAL_INT(1, _boot_slot());
        TEST_ASSERT_EQUAL_MEMORY(file, slot[1], file_size);
        TEST_ASSERT_TRUE(update_mode_active()); // until the restart
        _abort_from(&page);
        TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(reply, "aborted")));
        // Erased in steps, whatever the pieces' size: ten sectors in three whole steps and a short one,
        // and what lies behind the image's last sector is as the version before left it.
        TEST_ASSERT_EQUAL_INT(10, erases);
        TEST_ASSERT_EQUAL_INT(4, erase_calls);
        for (uint32_t at = 10 * SECTOR; at < SLOT; at++) TEST_ASSERT_EQUAL_HEX8(0x5A, slot[1][at]);
    }
}

/**
 * The same sums with the real flash's block, 64 KB, and partition: where the job erases, piece by piece.
 * Each erase is whole sectors, one block at most, begins at a block's beginning where the last one
 * ended, and none reaches past the sector the image ends in; a piece is never written before its flash
 * is erased, and nothing is erased more than a block ahead of it.
 */
void test_firmware_update_erase_steps_of_the_real_flash(void) {
    const uint32_t block = REAL_ERASE_STEP, partition = 0x1E0000;
    TEST_ASSERT_EQUAL_UINT32(64 * 1024, block);
    const uint32_t sizes[] = { 1, 4095, 4096, 4097, 65535, 65536, 65537, 131072, 1643408, 1900000,
                               partition - 4096, partition - 1, partition };
    const uint32_t pieces[] = { 4092, 1021, 77 };
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        for (size_t p = 0; p < 3; p++) {
            const uint32_t size = sizes[s], limit = (size + 4095) / 4096 * 4096;
            // As firmware_job_prepared() and firmware_job_piece() ask.
            uint32_t erased = firmware_job_erase_len(0, size, block);
            TEST_ASSERT_EQUAL_UINT32(limit < block ? limit : block, erased);
            uint32_t count = 1;
            for (uint32_t done = 0; done < size;) {
                uint32_t n = size - done < pieces[p] ? size - done : pieces[p];
                while (erased < done + n) {
                    uint32_t len = firmware_job_erase_len(erased, size, block);
                    TEST_ASSERT_TRUE(len > 0 && len <= block && len % 4096 == 0);
                    TEST_ASSERT_EQUAL_UINT32(0, erased % block);
                    TEST_ASSERT_TRUE(len == block || erased + len == limit);
                    TEST_ASSERT_TRUE(erased + len <= limit && limit <= partition);
                    erased += len;
                    count++;
                }
                done += n;
                TEST_ASSERT_TRUE(erased - done < block);
            }
            TEST_ASSERT_EQUAL_UINT32(limit, erased);
            TEST_ASSERT_EQUAL_UINT32((limit + block - 1) / block, count);
            TEST_ASSERT_EQUAL_UINT32(0, firmware_job_erase_len(erased, size, block));
        }
    }
    // A firmware of today's size, 1.6 MB: 26 requests (25 blocks, then its last two sectors) where 402
    // sectors were erased one by one.
    uint32_t count = 0;
    for (uint32_t erased = 0, len; (len = firmware_job_erase_len(erased, 1643408, block)) > 0; erased += len) count++;
    TEST_ASSERT_EQUAL_UINT32(26, count);
    // No size wraps the sums.
    TEST_ASSERT_EQUAL_UINT32(block, firmware_job_erase_len(0, 0xFFFFFFFFu, block));
    TEST_ASSERT_EQUAL_UINT32(0, firmware_job_erase_len(0, 0, block));
    // And a job of no bytes, which no image is, does not open the flash: esp_ota_begin() takes a size
    // of 0 for "erase all of the partition".
    firmware_image_t nothing = { 0 };
    firmware_job_t none = { 0 };
    TEST_ASSERT_TRUE(firmware_job_start(&none, &nothing, 1, 0));
    TEST_ASSERT_TRUE(firmware_job_take(&none));
    int handles = ota.handle; // one more with every begin
    firmware_job_prepared(&none, &flash, NULL, 0);
    TEST_ASSERT_EQUAL(FIRMWARE_JOB_ENDING, none.state);
    TEST_ASSERT_EQUAL_STRING("flash_failed", none.result);
    TEST_ASSERT_EQUAL(handles, ota.handle);
}

void test_firmware_update_connection_lost_at_every_piece(void) {
    for (int silent = 0; silent < 2; silent++) {
        for (int n = 0;; n++) {
            _power_on();
            int sent = _upload(1021, n);
            if (sent < n) break;
            if (job.state == FIRMWARE_JOB_VERIFYING) {
                // All of it had arrived: it is installed, with or without the page.
                api_firmware_client_gone(page.id);
                TEST_ASSERT_TRUE(_finish(10));
                TEST_ASSERT_EQUAL_INT(1, _boot_slot());
                break;
            }
            int64_t t0 = now_us;
            if (!silent) api_firmware_client_gone(page.id);
            TEST_ASSERT_FALSE(_finish(3000));
            TEST_ASSERT_LESS_OR_EQUAL(silent ? 20100000 : 50000, now_us - t0);
            _is_over(silent ? "timeout" : "disconnected");
        }
    }
}

void test_firmware_update_power_cut_at_every_step(void) {
    volatile int cut = 0;
    for (;; cut++) {
        _power_on();
        cut_at = cut;
        if (setjmp(power) == 0) {
            _upload(4092, -1);
            TEST_ASSERT_TRUE(_finish(10));
            break; // more steps than there are
        }
        _invariant();
    }
    TEST_ASSERT_GREATER_THAN(150, cut); // sectors, pages and the boot record
    TEST_ASSERT_EQUAL_INT(1, _boot_slot());
}

void test_firmware_update_flash_errors(void) {
    for (int k = 0; k < 40; k++) {
        for (int kind = 0; kind < 2; kind++) {
            _power_on();
            *(kind ? &fail_write_at : &fail_erase_at) = k;
            _send(&page, "firmwareUpload", _about_file(false));
            _pass();
            const char* code = "";
            for (uint32_t at = 0; at < file_size && !code[0]; at += 4092) {
                code = _piece(&page, at, file_size - at < 4092 ? file_size - at : 4092);
            }
            if (!kind && k >= 10) break;
            // The first step is erased when the update begins: it never gets to take a piece then.
            // (_is_over: and the partition is not left as "being written", as ESP-IDF 6.1 would.)
            bool in_begin = !kind && k < (int)(FIRMWARE_ERASE_STEP / SECTOR);
            TEST_ASSERT_EQUAL_STRING(in_begin ? "no_upload" : "flash_failed", code);
            TEST_ASSERT_EQUAL_STRING("no_upload", _piece(&page, job.done, 100));
            TEST_ASSERT_FALSE(_finish(10));
            _is_over("flash_failed");
        }
    }
    _power_on();
    fail_begin = true;
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    _is_over("flash_failed");

    _power_on();
    fail_boot = true;
    _upload(4092, -1);
    TEST_ASSERT_FALSE(_finish(10));
    _is_over("flash_failed");
}

void test_firmware_update_damaged_on_the_way(void) {
    // Anywhere behind the parts that are checked on arrival: the hash finds it.
    const uint32_t at[] = { 300, 20000, 25000, 40000, file_size - 1 };
    for (size_t i = 0; i < 5; i++) {
        _power_on();
        file[at[i]] ^= 1;
        _upload(4092, -1);
        TEST_ASSERT_FALSE(_finish(10));
        _is_over("verify_failed");
    }
    // Another file than the one announced: ends at the first piece, before it is written.
    _power_on();
    _send(&page, "firmwareUpload", _about_file(false));
    _pass();
    file[200] ^= 1;
    int before = steps;
    TEST_ASSERT_EQUAL_STRING("verify_failed", _piece(&page, 0, 4092));
    TEST_ASSERT_EQUAL_INT(before, steps);
    TEST_ASSERT_FALSE(_finish(10));
    _is_over("verify_failed");
}

void test_firmware_update_order_and_repeats(void) {
    _power_on();
    _upload(1021, 5);
    uint32_t next = 5 * 1021;
    TEST_ASSERT_EQUAL_STRING("bad_offset", _piece(&page, 4 * 1021, 1021)); // again
    TEST_ASSERT_EQUAL_STRING("bad_offset", _piece(&page, next + 1021, 1021)); // ahead
    TEST_ASSERT_EQUAL_STRING("bad_offset", _piece(&page, 0, 1021));
    char text[160];
    uint8_t frame[4] = { 0 };
    api_firmware_piece(&page, frame, 4, text, sizeof(text)); // nothing in it
    TEST_ASSERT_NOT_NULL(strstr(text, "invalid_argument"));
    api_firmware_piece(&page, NULL, 0, text, sizeof(text));
    TEST_ASSERT_NOT_NULL(strstr(text, "invalid_argument"));
    // An upload that starts again in the middle: first the old one must end.
    _send(&page, "firmwareUpload", _about_file(false));
    CODE("updating");
    // None of it did any harm.
    for (uint32_t at = next; at < file_size; at += 1021) {
        TEST_ASSERT_EQUAL_STRING("", _piece(&page, at, file_size - at < 1021 ? file_size - at : 1021));
    }
    TEST_ASSERT_TRUE(_finish(10));
    TEST_ASSERT_EQUAL_MEMORY(file, slot[1], file_size);

    // More than was announced.
    _power_on();
    _upload(4092, 9);
    TEST_ASSERT_EQUAL_STRING("invalid_argument", _piece(&page, 9 * 4092, file_size - 9 * 4092 + 1));

    // Ended, then once more, over what the first one left.
    _power_on();
    _upload(4092, 4);
    _abort_from(&page);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(reply, "aborted")));
    _send(&page, "firmwareUpload", _about_file(false));
    CODE("updating"); // update mode is not left yet
    TEST_ASSERT_FALSE(_finish(10));
    _is_over("cancelled");
    _upload(4092, -1);
    TEST_ASSERT_TRUE(_finish(10));
    TEST_ASSERT_EQUAL_MEMORY(file, slot[1], file_size);
}

void test_firmware_update_two_clients(void) {
    _power_on();
    _upload(4092, 3);
    _send(&other, "firmwareUpload", _about_file(false));
    CODE("updating");
    _send(&other, "firmwareOnline", cJSON_CreateObject());
    CODE("updating");
    TEST_ASSERT_EQUAL_STRING("no_upload", _piece(&other, 3 * 4092, 4092));
    _abort_from(&other);
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(reply, "aborted")));
    api_firmware_client_gone(other.id);
    TEST_ASSERT_EQUAL_STRING("receiving", _state());
    TEST_ASSERT_EQUAL_STRING("", _piece(&page, 3 * 4092, 4092));
}

void test_firmware_update_refusals(void) {
    static const char* const codes[] = { "locked", "session_active", "session_active", "recording_active", "busy", "not_confirmed", "busy" };
    for (int i = 0; i < 7; i++) {
        for (int how = 0; how < 3; how++) {
            _power_on();
            dev.locked = i == 0;
            dev.motor = i == 1 ? 50 : 0;
            dev.mode = i == 2 ? OC_AUTOMATIC : 0;
            dev.recording = i == 3;
            dev.plugin_install = i == 4;
            dev.on_trial = i == 5;
            dev.connecting = i == 6;
            dev.toys = 1;
            _send(&page, how ? "firmwareUpload" : "firmwareOnline", how ? _about_file(how == 2) : cJSON_CreateObject());
            CODE(codes[i]);
            _pass();
            // Nothing was stopped or disconnected for it.
            TEST_ASSERT_EQUAL_INT(1, dev.toys);
            TEST_ASSERT_EQUAL_INT(i == 1 ? 50 : 0, dev.motor);
            TEST_ASSERT_EQUAL_INT(i == 3, dev.recording);
            TEST_ASSERT_EQUAL_INT(0, steps);
        }
    }
    // The file first: what is not this firmware never gets further.
    _power_on();
    file[80] = 'x';
    _send(&page, "firmwareUpload", _about_file(false));
    CODE("wrong_firmware");
    file_size--;
    file[80] = 'e';
    _send(&page, "firmwareUpload", _about_file(false));
    CODE("wrong_size");
    _send(&page, "firmwareUpload", cJSON_CreateObject());
    CODE("invalid_argument");
    TEST_ASSERT_EQUAL_INT(0, steps);
    // Only looked at.
    _power_on();
    _send(&page, "firmwareUpload", _about_file(true));
    CODE("");
    TEST_ASSERT_EQUAL_STRING("2.1.4", _text("version"));
    TEST_ASSERT_EQUAL_STRING("newer", _text("compare"));
    TEST_ASSERT_EQUAL_STRING("idle", _state());
}

static void _start_motor(void) { dev.motor = 90; }
static void _start_recording(void) { dev.recording = true; }
static void _page_leaves(void) { api_firmware_client_gone(page.id); }

void test_firmware_update_things_that_happen_while_it_prepares(void) {
    // Someone starts a session while the toys disconnect: it goes on, and there is no update.
    _power_on();
    dev.toys = 1;
    dev.while_waiting = _start_motor;
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    TEST_ASSERT_EQUAL_INT(90, dev.motor);
    _is_over("session_active");

    _power_on();
    dev.while_waiting = _start_recording;
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    TEST_ASSERT_TRUE(dev.recording);
    _is_over("recording_active");

    _power_on();
    dev.while_waiting = _page_leaves;
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    _is_over("disconnected");

    _power_on();
    dev.toys = 1;
    dev.toy_stays = true;
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    _is_over("toy_connected");

    const char* const halts[] = { "", "accessory_no_answer", "accessory_failed" };
    for (int i = 1; i < 3; i++) {
        _power_on();
        dev.accessory = i;
        _send(&page, "firmwareUpload", _about_file(false));
        TEST_ASSERT_FALSE(_finish(10));
        _is_over(halts[i]);
    }

    // A command that is under way for a while, and one that never ends.
    _power_on();
    update_mode_try_work();
    draining = 50;
    _upload(4092, 1);
    _power_on();
    update_mode_try_work();
    draining = 50;
    drain_starts_motor = true;
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    TEST_ASSERT_EQUAL_INT_MESSAGE(90, dev.motor, "a session that was starting was ended");
    _is_over("session_active");
    _power_on();
    update_mode_try_work();
    _send(&page, "firmwareUpload", _about_file(false));
    TEST_ASSERT_FALSE(_finish(10));
    TEST_ASSERT_EQUAL_STRING("idle", _state());
    TEST_ASSERT_EQUAL_STRING("busy", _text("result"));
    TEST_ASSERT_FALSE(update_mode_active());

    // The Update menu on the device has it: the page's is refused, and leaves the menu's alone.
    _power_on();
    TEST_ASSERT_EQUAL_INT(UPDATE_PREPARED, update_session_prepare(UPDATE_BY_MENU, NULL));
    _send(&page, "firmwareUpload", _about_file(false));
    CODE("updating");
    // And the other way round: the menu cannot take or end the page's.
    _power_on();
    _upload(4092, 2);
    TEST_ASSERT_EQUAL_INT(UPDATE_BUSY, update_session_prepare(UPDATE_BY_MENU, NULL));
    update_session_end(UPDATE_BY_MENU);
    TEST_ASSERT_TRUE(update_mode_active());
    TEST_ASSERT_EQUAL_STRING("", _piece(&page, 2 * 4092, 4092));
}

static int abort_at;
static void _abort_in_download(int step);
static esp_err_t update_manager_update_from_web(um_progress_callback_t* progress, um_stop_callback_t* stop, void* arg) {
    TEST_ASSERT_TRUE(update_mode_active());
    TEST_ASSERT_FALSE(dev.bt);
    if (dev.online_err) return dev.online_err;
    for (int i = 1; i <= 10; i++) {
        progress(UM_PROG_PAYLOAD_DATA, i * 100, 1000, arg);
        if (dev.in_download) dev.in_download(i);
        if (stop(arg)) return ESP_FAIL;
    }
    // The last byte is in, and nobody asks stop() again before the next line.
    if (dev.in_download && abort_at == 12) _abort_in_download(12);
    progress(UM_PROG_PAYLOAD_DONE, 0, 0, arg);
    if (stop(arg)) return ESP_FAIL;
    if (dev.in_download) dev.in_download(11);
    return ESP_OK;
}
static bool abort_taken;
static void _abort_in_download(int step) {
    TEST_ASSERT_EQUAL_STRING(step == 11 ? "verifying" : "downloading", _state());
    TEST_ASSERT_EQUAL_INT(step > 10 ? 1000 : step * 100, cJSON_GetObjectItem(reply, "done")->valueint);
    api_firmware_client_gone(page.id); // goes on without the page
    if (step != abort_at) return;
    _abort_from(&other);
    abort_taken = cJSON_IsTrue(cJSON_GetObjectItem(reply, "aborted"));
}

void test_firmware_update_online(void) {
    _power_on();
    Config.remote_update_url = no_url;
    _send(&page, "firmwareOnline", cJSON_CreateObject());
    CODE("no_feed");
    const char* const want[] = { "no_update", "feed_failed", "download_failed", "verify_failed" };
    for (int i = 0; i < 4; i++) {
        _power_on();
        dev.feed_newer = i >= 2;
        dev.feed_bad = i == 1;
        dev.online_err = i == 2 ? ESP_FAIL : i == 3 ? ESP_ERR_OTA_VALIDATE_FAILED : 0;
        _send(&page, "firmwareOnline", cJSON_CreateObject());
        CODE("");
        TEST_ASSERT_FALSE(_finish(10));
        _is_over(want[i]);
    }
    for (abort_at = 0; abort_at <= 12; abort_at++) {
        _power_on();
        dev.feed_newer = true;
        dev.in_download = _abort_in_download;
        abort_taken = false;
        _send(&page, "firmwareOnline", cJSON_CreateObject());
        bool restarted = _finish(10);
        // What the page was told is what happened.
        TEST_ASSERT_EQUAL_INT(!abort_taken, restarted);
        TEST_ASSERT_EQUAL_INT(abort_at != 0 && abort_at != 11, abort_taken);
        if (!restarted) _is_over("cancelled");
    }
    Config.remote_update_url = NULL;
}

/** A page of another site, "null" or malformed (test_web_origin.c): refused before anything is looked at. */
void test_firmware_update_from_another_page(void) {
    websocket_client_t foreign = { 11, false };
    _power_on();
    dev.toys = 1;
    dev.feed_newer = true;
    for (int i = 0; i < 5; i++) {
        cJSON* arg = i < 2 ? _about_file(i == 1) : cJSON_CreateObject();
        if (i > 2) cJSON_AddTrueToObject(arg, "abort");
        _send(&foreign, i == 2 || i == 4 ? "firmwareOnline" : "firmwareUpload", arg);
        CODE("not_own_page");
        TEST_ASSERT_EQUAL_STRING("http://192.168.1.20/", _text("address"));
        _pass();
        TEST_ASSERT_EQUAL_INT(FIRMWARE_JOB_IDLE, job.state);
    }
    TEST_ASSERT_EQUAL_INT(1, dev.toys);
    TEST_ASSERT_EQUAL_INT(0, steps);
    _send(&foreign, "firmwareInfo", cJSON_CreateObject());
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(reply, "allowed")));
    dev_port = 8080;
    _send(&page, "firmwareInfo", cJSON_CreateObject());
    dev_port = 80;
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(reply, "allowed")));
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.20:8080/", _text("address"));

    // Nor can it touch one of the own page's.
    _upload(4092, 2);
    TEST_ASSERT_EQUAL_STRING("not_own_page", _piece(&foreign, 2 * 4092, 4092));
    _abort_from(&foreign);
    CODE("not_own_page");
    TEST_ASSERT_EQUAL_STRING("", _piece(&page, 2 * 4092, 4092));
}
