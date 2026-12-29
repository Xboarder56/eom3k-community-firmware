/**
 * Firmware updates from the web page (2.1.3): "firmwareUpload" takes a firmware file in pieces and
 * writes it to the free app partition; "firmwareOnline" has the device do its own online update, as
 * Update via Internet does; "firmwareInfo" says how it goes. doc/WebSocket.md.
 *
 * Two tasks: the web server's takes the commands and writes the pieces, one at a time, so that it is
 * free for other clients (and a stop) between them; the main task does all that waits or may only be
 * done there (api_firmware_tick): preparing (update_session.h, as for the Update menu), the download,
 * the final check and the restart. The rules are in util/firmware_job.h, what a file must be in
 * util/firmware_image.h; both have native tests.
 *
 * The running firmware is never touched. The boot partition changes in one place each, after the
 * SHA-256 of the whole image was found right: firmware_job_install() and esp_https_ota_finish().
 */
#include "api/index.h"
#include "config.h"
#include "data_logger.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "orgasm_control.h"
#include "system/accessory_link.h"
#include "system/action_manager.h"
#include "system/http_server.h"
#include "system/websocket_handler.h"
#include "ui/control_lock.h"
#include "ui/toast.h"
#include "update_manager.h"
#include "update_mode.h"
#include "update_session.h"
#include "util/base64.h"
#include "util/firmware_job.h"
#include "util/i18n.h"
#include "version.h"
#include "wifi_manager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* TAG = "api/firmware";

#define PIECE_HEADER 4 // the offset, little endian
#define CHIP_ID 0      // ESP_CHIP_ID_ESP32
_Static_assert(
    PIECE_HEADER + FIRMWARE_PIECE_MAX == WS_MAX_INBOUND_FRAME, "a piece fills a frame"
);

static firmware_job_t job;
static SemaphoreHandle_t job_lock; // made before any client can connect (api_register_firmware)

static void _take(void) {
    xSemaphoreTake(job_lock, portMAX_DELAY);
}

static void _give(void) {
    xSemaphoreGive(job_lock);
}

static uint32_t _now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

// ---- the free partition ----

static struct {
    const esp_partition_t* partition;
    esp_ota_handle_t handle;
} target;

static bool _flash_begin(void* ctx, uint32_t erase) {
    target.partition = esp_ota_get_next_update_partition(NULL);
    target.handle = 0;
    // Begun with a size, esp_ota_begin() erases that much from the partition's beginning and
    // esp_ota_write() then erases nothing: the rest is erased a block ahead of the pieces
    // (_flash_erase). Before (OTA_WITH_SEQUENTIAL_WRITES) every write erased the 4 KB sector it
    // reached: 16 erases where the flash chip needs one for the block. Both hold in ESP-IDF 4.4.6
    // and 6.1.1 (esp_ota_ops.c, need_erase); doc/IDF61.md, "Updates and the flash", has what to
    // check at the next upgrade.
    esp_err_t err = target.partition == NULL
                        ? ESP_ERR_NOT_FOUND
                        : esp_ota_begin(target.partition, erase, &target.handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        // ESP-IDF 6.1 keeps the partition as "being written" when the erase in its begin fails, and
        // would refuse every update until a restart. Finds nothing if the begin got no handle.
        esp_ota_abort(target.handle);
    }
    return err == ESP_OK;
}

static bool _flash_erase(void* ctx, uint32_t offset, uint32_t len) {
    // Within the partition, or it fails: esp_partition_erase_range() refuses what reaches past its
    // end (and what is not whole sectors).
    esp_err_t err = esp_partition_erase_range(target.partition, offset, len);
    if (err != ESP_OK) ESP_LOGE(TAG, "esp_partition_erase_range: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

static bool _flash_write(void* ctx, const uint8_t* data, size_t len) {
    esp_err_t err = esp_ota_write(target.handle, data, len);
    if (err != ESP_OK) ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

static bool _flash_finish(void* ctx) {
    esp_err_t err = esp_ota_end(target.handle);
    if (err != ESP_OK) ESP_LOGE(TAG, "esp_ota_end: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

static bool _flash_set_boot(void* ctx) {
    esp_err_t err = esp_ota_set_boot_partition(target.partition);
    if (err != ESP_OK) ESP_LOGE(TAG, "esp_ota_set_boot_partition: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

static void _flash_abort(void* ctx) {
    esp_ota_abort(target.handle);
}

static const firmware_flash_t flash = {
    .begin = _flash_begin,
    .erase = _flash_erase,
    .write = _flash_write,
    .finish = _flash_finish,
    .set_boot = _flash_set_boot,
    .abort = _flash_abort,
};

// ---- when an update may not start ----

typedef struct {
    const char* code;
    const char* text;
} refusal_t;

/** This firmware has not kept itself yet (main.c, 30 s): the other one is the way back. */
static bool _on_trial(void) {
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

/** What stands against an update now, whoever else updates left out. {NULL} for nothing. Any task. */
static refusal_t _device_busy(void) {
    if (control_lock_is_locked()) return (refusal_t){ "locked", "The controls are locked" };
    if (orgasm_control_session_running()) {
        return (refusal_t){ "session_active",
                            "Not while automatic or plugin mode is running or the motor is on" };
    }
    if (data_logger_file_open()) {
        return (refusal_t){ "recording_active", "A recording is running or being saved" };
    }
    if (api_plugin_install_active() || action_manager_live_busy()) {
        return (refusal_t){ "busy", "A plugin is being installed" };
    }
    if (accessory_link_waits()) return (refusal_t){ "busy", ACCESSORY_LINK_WAITS_TEXT };
    if (_on_trial()) {
        return (refusal_t){ "not_confirmed", "This firmware has only just started: wait 30 seconds" };
    }
    return (refusal_t){ NULL, NULL };
}

static refusal_t prepare_refusal; // main task

static bool _refuse_prepare(void) {
    prepare_refusal = _device_busy();
    return prepare_refusal.code != NULL;
}

// ---- the main task's part ----

static const char* _prepare(void) {
    switch (update_session_prepare(UPDATE_BY_WEB, _refuse_prepare)) {
    case UPDATE_PREPARED: return NULL;
    case UPDATE_REFUSED: return prepare_refusal.code;
    case UPDATE_TOY_CONNECTED: return "toy_connected";
    case UPDATE_ACCESSORY_NO_ANSWER: return "accessory_no_answer";
    case UPDATE_ACCESSORY_FAILED: return "accessory_failed";
    case UPDATE_RECORDING_SAVING: return "recording_active";
    default: return "busy";
    }
}

static void _on_progress(um_progress_event_t event, int current, int total, void* arg) {
    if (event == UM_PROG_PAYLOAD_DATA) {
        _take();
        job.done = current > 0 ? (uint32_t)current : 0;
        job.size = total > 0 ? (uint32_t)total : 0;
        _give();
        ui_toast_set_progress(current, total);
    } else if (event == UM_PROG_PAYLOAD_DONE) {
        _take();
        bool installs = firmware_job_downloaded(&job);
        _give();
        if (installs) ui_toast_blocking("%s", _("Verifying..."));
    }
}

static bool _is_cancelled(void* arg) {
    _take();
    bool cancelled = job.cancelled;
    _give();
    return cancelled;
}

/** The online update, all of it: this device's own feed decides, as in the Update menu. */
static const char* _online(void) {
    ui_toast_blocking("%s", _("Checking for updates..."));
    um_update_status_t status = update_manager_check_online_updates();
    if (status == UM_UPDATE_NOT_AVAILABLE) return "no_update";
    if (status != UM_UPDATE_AVAILABLE) return "feed_failed";
    if (_is_cancelled(NULL)) return "cancelled";

    ui_toast_blocking("%s", _("Installing..."));
    esp_err_t err = update_manager_update_from_web(_on_progress, _is_cancelled, NULL);
    if (err == ESP_OK) return NULL;
    ESP_LOGE(TAG, "Online update: %s", esp_err_to_name(err));
    return err == ESP_ERR_OTA_VALIDATE_FAILED ? "verify_failed" : "download_failed";
}

static void _tick_prepare(void) {
    ui_toast_blocking("%s", _("Update from web page.\nPreparing..."));
    const char* error = _prepare();
    _take();
    firmware_job_prepared(&job, &flash, error, _now_ms());
    firmware_job_state_t state = job.state;
    _give();

    if (state == FIRMWARE_JOB_RECEIVING) {
        ui_toast_blocking("%s", _("Installing..."));
    } else if (state == FIRMWARE_JOB_DOWNLOADING) {
        error = _online();
        _take();
        firmware_job_installed(&job, error);
        _give();
    }
}

static void _tick_ending(void) {
    // First, so that nothing new starts while update mode is still on for this one.
    update_session_end(UPDATE_BY_WEB);
    _take();
    firmware_image_t* image = job.image;
    const char* why = job.result;
    firmware_job_left(&job);
    _give();
    free(image);
    ESP_LOGW(TAG, "Update from a web client ended: %s", why);
    ui_toast("%s", _("Web page update ended.\nNothing was changed."));
}

void api_firmware_tick(void) {
    // A plain read: nothing to do on nearly every pass. A job started just now is seen on the next.
    if (job.state == FIRMWARE_JOB_IDLE) return;

    _take();
    firmware_job_poll(&job, &flash, _now_ms());
    bool prepare = firmware_job_take(&job);
    firmware_job_state_t state = job.state;
    uint32_t done = job.done, size = job.size;
    _give();

    if (prepare) {
        _tick_prepare();
    } else if (state == FIRMWARE_JOB_RECEIVING) {
        ui_toast_set_progress((int)done, (int)size);
    } else if (state == FIRMWARE_JOB_VERIFYING) {
        // Of an upload: an online update does not come back here before it is over. Without the lock:
        // it takes a second or two, and the web server goes on answering.
        ui_toast_blocking("%s", _("Verifying..."));
        const char* error = firmware_job_install(&flash);
        _take();
        firmware_job_installed(&job, error);
        _give();
    } else if (state == FIRMWARE_JOB_RESTARTING) {
        ESP_LOGW(TAG, "Updated from a web client: restarting");
        ui_toast_blocking("%s", _("Update successful.\nRestarting..."));
        update_session_restart();
    } else if (state == FIRMWARE_JOB_ENDING) {
        _tick_ending();
    }
}

// ---- the web server's part ----

static command_err_t _fail(cJSON* response, const char* message, const char* code) {
    websocket_add_error(response, message, code);
    return CMD_FAIL;
}

/** @return true if an error was added to the response. */
static bool _refused(cJSON* response) {
    _take();
    bool idle = job.state == FIRMWARE_JOB_IDLE;
    _give();
    refusal_t why = !idle || update_mode_active()
                        ? (refusal_t){ "updating", "Another firmware update is running" }
                        : _device_busy();
    if (why.code != NULL) _fail(response, why.text, why.code);
    return why.code != NULL;
}

void api_firmware_own_address(char* out, size_t size) {
    bool https;
    uint16_t port;
    const char* ip = wifi_manager_get_local_ip();
    http_server_get_address(&https, &port);
    out[0] = '\0';
    if (ip[0] == '\0') return;
    if (port == (https ? 443 : 80)) {
        snprintf(out, size, "%s://%s/", https ? "https" : "http", ip);
    } else {
        snprintf(out, size, "%s://%s:%u/", https ? "https" : "http", ip, (unsigned)port);
    }
}

/**
 * Updates are taken from the device's own page only (util/web_origin.h), before anything else is looked at.
 * @return true if an error was added to the response.
 */
static bool _foreign_page(cJSON* response, const websocket_client_t* client) {
    if (client->own_page) return false;
    char address[48];
    api_firmware_own_address(address, sizeof(address));
    cJSON_AddStringToObject(response, "address", address);
    _fail(response, "Firmware updates are taken from the device's own page only", "not_own_page");
    return true;
}

static bool _wants_abort(const cJSON* command) {
    return cJSON_IsTrue(cJSON_GetObjectItem(command, "abort"));
}

static command_err_t _abort(cJSON* response, const websocket_client_t* client) {
    _take();
    bool aborted = firmware_job_cancel(&job, &flash, client->id, "cancelled");
    _give();
    cJSON_AddBoolToObject(response, "aborted", aborted);
    return CMD_OK;
}

/** Hands `image` (NULL: online) to the main task. `image` is freed here if that fails. */
static command_err_t _start(cJSON* response, firmware_image_t* image, const websocket_client_t* client) {
    // The reply first: without memory for it nothing starts.
    if (cJSON_AddStringToObject(response, "state", "preparing") == NULL ||
        (image != NULL && cJSON_AddNumberToObject(response, "chunk", FIRMWARE_PIECE_MAX) == NULL)) {
        free(image);
        return _fail(response, "Out of memory", "no_memory");
    }
    _take();
    bool started = firmware_job_start(&job, image, client->id, _now_ms());
    _give();
    if (!started) {
        free(image);
        cJSON_DeleteItemFromObject(response, "state");
        return _fail(response, "Another firmware update is running", "updating");
    }
    ESP_LOGI(TAG, "%s asked for by client %u", image ? "Upload" : "Online update", (unsigned)client->id);
    return CMD_OK;
}

static bool _whole(const cJSON* item, uint32_t* out) {
    if (!cJSON_IsNumber(item)) return false;
    double value = item->valuedouble;
    if (!(value >= 0 && value <= 4294967295.0) || value != (double)(uint32_t)value) return false;
    *out = (uint32_t)value;
    return true;
}

/** "older", "same" or "newer" than what runs; NULL if either version cannot be read. */
static const char* _compare(const char* version) {
    semver_t theirs = {};
    const char* result = NULL;
    if (EOM_VERSION_VALID && semver_parse(version + (version[0] == 'v'), &theirs) != -1) {
        int order = semver_compare(theirs, EOM_PARSED_VERSION);
        result = order < 0 ? "older" : order > 0 ? "newer" : "same";
    }
    semver_free(&theirs);
    return result;
}

static const char* _check_text(firmware_check_t check) {
    switch (check) {
    case FIRMWARE_WRONG_CHIP: return "Firmware for another chip";
    case FIRMWARE_WRONG_FIRMWARE: return "Not the firmware of an Edge-o-Matic 3000";
    case FIRMWARE_WRONG_SIZE: return "The file is cut short, or has something behind the firmware";
    case FIRMWARE_TOO_LARGE: return "The firmware is too large for this device";
    default: return "Not a firmware image";
    }
}

/**
 * {"firmwareUpload": {"size": 1621344, "head": "<base64>", "segments": [433284, 25452, ...]}}: a
 * file's size, first FIRMWARE_HEAD_BYTES and the lengths of its segments. With "check": true it is only
 * looked at. Otherwise the update is prepared; once firmwareInfo says "receiving", the file follows as
 * binary frames (api_firmware_piece). {"abort": true} ends it.
 */
static command_err_t
cmd_firmware_upload(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (client == NULL) return CMD_NOT_FOUND;
    if (_foreign_page(response, client)) return CMD_FAIL;
    if (_wants_abort(command)) return _abort(response, client);

    const cJSON* head = cJSON_GetObjectItem(command, "head");
    const cJSON* segments = cJSON_GetObjectItem(command, "segments");
    uint32_t size = 0, lengths[FIRMWARE_SEGMENTS_MAX] = { 0 };
    size_t count = 0;
    bool ok = _whole(cJSON_GetObjectItem(command, "size"), &size) && cJSON_IsString(head) &&
              strlen(head->valuestring) <= BASE64_ENCODED_LEN(FIRMWARE_HEAD_BYTES) &&
              cJSON_IsArray(segments);
    const cJSON* item = NULL;
    cJSON_ArrayForEach(item, segments) {
        if (!ok || count >= FIRMWARE_SEGMENTS_MAX || !_whole(item, &lengths[count])) {
            ok = false;
            break;
        }
        count++;
    }
    if (!ok) return _fail(response, "Give size, head and segments", "invalid_argument");

    const esp_partition_t* partition = esp_ota_get_next_update_partition(NULL);
    if (partition == NULL) return _fail(response, "No free app partition", "flash_failed");
    firmware_image_t* image = malloc(sizeof(*image));
    if (image == NULL) return _fail(response, "Out of memory", "no_memory");

    // Decoded in place.
    size_t text_len = strlen(head->valuestring);
    uint8_t* bytes = (uint8_t*)head->valuestring;
    int len = base64_decode(head->valuestring, text_len, bytes, text_len);
    firmware_check_t check = firmware_image_check(
        image, bytes, len > 0 ? (size_t)len : 0, lengths, count, size, partition->size, CHIP_ID,
        update_manager_project_name()
    );
    if (check != FIRMWARE_OK) {
        free(image);
        if (check == FIRMWARE_TOO_LARGE) cJSON_AddNumberToObject(response, "maxSize", partition->size);
        return _fail(response, _check_text(check), firmware_check_code(check));
    }

    const char* compare = _compare(image->version);
    cJSON_AddStringToObject(response, "version", image->version);
    if (compare != NULL) cJSON_AddStringToObject(response, "compare", compare);
    bool only_check = cJSON_IsTrue(cJSON_GetObjectItem(command, "check"));
    bool refused = _refused(response);
    if (only_check || refused) {
        free(image);
        return refused ? CMD_FAIL : CMD_OK;
    }
    return _start(response, image, client);
}

void api_firmware_piece(
    const websocket_client_t* client, const uint8_t* frame, size_t len, char* reply, size_t reply_size
) {
    const char* error = client->own_page ? "invalid_argument" : "not_own_page";
    _take();
    if (client->own_page && frame != NULL && len > PIECE_HEADER) {
        uint32_t offset = (uint32_t)frame[0] | (uint32_t)frame[1] << 8 | (uint32_t)frame[2] << 16 |
                          (uint32_t)frame[3] << 24;
        error = firmware_job_piece(
            &job, &flash, client->id, offset, frame + PIECE_HEADER, len - PIECE_HEADER, _now_ms()
        );
    }
    uint32_t next = job.done;
    _give();
    if (error == NULL) {
        snprintf(reply, reply_size, "{\"firmwareUpload\":{\"next\":%u}}", (unsigned)next);
    } else {
        snprintf(
            reply, reply_size,
            "{\"firmwareUpload\":{\"next\":%u,\"error\":\"Piece not written\",\"code\":\"%s\"}}",
            (unsigned)next, error
        );
    }
}

void api_firmware_client_gone(uint32_t client) {
    if (job.state == FIRMWARE_JOB_IDLE) return;
    _take();
    // An online update goes on without the page that asked for it.
    if (job.upload) firmware_job_cancel(&job, &flash, client, "disconnected");
    _give();
}

/**
 * {"firmwareOnline": {}}: the device's own online update, from its remote_update_url. Replies
 * {"state": "preparing"}. {"abort": true} ends it, until the image is there.
 */
static command_err_t
cmd_firmware_online(cJSON* command, cJSON* response, websocket_client_t* client) {
    if (client == NULL) return CMD_NOT_FOUND;
    if (_foreign_page(response, client)) return CMD_FAIL;
    if (_wants_abort(command)) return _abort(response, client);
    if (Config.remote_update_url == NULL || Config.remote_update_url[0] == '\0') {
        return _fail(response, "Online updates are off (remote_update_url is empty)", "no_feed");
    }
    if (_refused(response)) return CMD_FAIL;
    return _start(response, NULL, client);
}

/**
 * {"firmwareInfo": {}}: {"version", "partition", "confirmed" (this firmware has kept itself),
 * "allowed" and "address" (may this page update the device, and which page may), "state", and during an update "upload", "done" and "size" in bytes; "result": why the last one since
 * power-on ended without a new firmware}.
 */
static command_err_t
cmd_firmware_info(cJSON* command, cJSON* response, websocket_client_t* client) {
    _take();
    firmware_job_t now = job;
    _give();
    const esp_partition_t* running = esp_ota_get_running_partition();
    cJSON_AddStringToObject(response, "version", EOM_VERSION);
    cJSON_AddStringToObject(response, "partition", running != NULL ? running->label : "");
    cJSON_AddBoolToObject(response, "confirmed", !_on_trial());
    char address[48];
    api_firmware_own_address(address, sizeof(address));
    cJSON_AddBoolToObject(response, "allowed", client != NULL && client->own_page);
    cJSON_AddStringToObject(response, "address", address);
    cJSON_AddStringToObject(response, "state", firmware_job_state_name(now.state));
    if (now.state != FIRMWARE_JOB_IDLE) {
        cJSON_AddBoolToObject(response, "upload", now.upload);
        cJSON_AddNumberToObject(response, "done", now.done);
        cJSON_AddNumberToObject(response, "size", now.size);
    }
    if (now.result != NULL) cJSON_AddStringToObject(response, "result", now.result);
    return CMD_OK;
}

static const websocket_command_t cmd_firmware_upload_s = {
    .command = "firmwareUpload",
    .func = &cmd_firmware_upload,
    .during_update = true,
};

static const websocket_command_t cmd_firmware_online_s = {
    .command = "firmwareOnline",
    .func = &cmd_firmware_online,
    .during_update = true,
};

static const websocket_command_t cmd_firmware_info_s = {
    .command = "firmwareInfo",
    .func = &cmd_firmware_info,
    .during_update = true,
};

void api_register_firmware(void) {
    job_lock = xSemaphoreCreateMutex();
    websocket_register_command(&cmd_firmware_upload_s);
    websocket_register_command(&cmd_firmware_online_s);
    websocket_register_command(&cmd_firmware_info_s);
}
