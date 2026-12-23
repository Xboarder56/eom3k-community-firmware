/**
 * Recordings over the WebSocket (2.1.1): "logList" lists the CSV recordings on the SD card and
 * "logGet" reads one, a piece at a time. The file it reads stays open between the pieces
 * (util/log_reader.h), for at most two seconds after the last (api_fsutils_tick).
 */
#include "api/index.h"
#include "data_logger.h"
#include "eom-hal.h"
#include "esp_timer.h"
#include "orgasm_control.h"
#include "system/motor_output.h"
#include "system/websocket_handler.h"
#include "update_mode.h"
#include "util/base64.h"
#include "util/deflate.h"
#include "util/json_print.h"
#include "util/log_reader.h"
#include "util/transfer.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define LOG_LIST_PAGE_BYTES 3072
// {"name":"","size":4294967295,"recording":true} and a comma
#define LOG_LIST_ENTRY_MAX (TRANSFER_LOG_NAME_MAX + 48)
#define LOG_PATH_MAX (TRANSFER_LOG_NAME_MAX + 32)
_Static_assert(LOG_PATH_MAX <= LOG_READER_PATH_MAX, "the reader keeps the path");

// The recording a client is reading. Used on the web server's task only.
static log_reader_t reading = LOG_READER_INIT;
// A look at `reading` from the main loop is waiting for the web server's task (api_fsutils_tick).
static volatile bool idle_check_queued = false;

static command_err_t _fail(cJSON* response, const char* message, const char* code) {
    websocket_add_error(response, message, code);
    return CMD_FAIL;
}

/** A whole number from 0 to `max` in a JSON number. */
static bool _whole(const cJSON* item, double max, uint32_t* out) {
    if (!cJSON_IsNumber(item)) return false;
    double value = item->valuedouble;
    if (!(value >= 0 && value <= max) || value != (double)(uint32_t)value) return false;
    *out = (uint32_t)value;
    return true;
}

static bool _log_path(char* path, const char* name) {
    int n = snprintf(path, LOG_PATH_MAX, "%s/%s", eom_hal_get_sd_mount_point(), name);
    return n > 0 && n < LOG_PATH_MAX;
}

/**
 * {"logList": {"offset": 0}}: the recordings in the card's top folder, a page at a time, in the
 * order the card lists them.
 */
static command_err_t cmd_log_list(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* offset_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "offset") : NULL;
    uint32_t offset = 0;
    if (offset_item != NULL && !_whole(offset_item, 4294967295.0, &offset)) return CMD_ARG_ERR;

    if (update_mode_active()) return _fail(response, "Not during a firmware update", "updating");
    if (eom_hal_get_sd_size_bytes() <= 0) return _fail(response, "No SD card", "no_sd");

    char recording[TRANSFER_LOG_NAME_MAX + 1];
    data_logger_get_recording_name(recording, sizeof(recording));

    DIR* dir = opendir(eom_hal_get_sd_mount_point());
    if (dir == NULL) return _fail(response, "Cannot read the SD card", "read_failed");

    char* logs = malloc(LOG_LIST_PAGE_BYTES);
    if (logs == NULL) {
        closedir(dir);
        return _fail(response, "Out of memory", "no_memory");
    }

    size_t used = 0, count = 0;
    uint32_t index = 0;
    bool more = false;
    struct dirent* entry;
    logs[used++] = '[';

    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_type != DT_REG || !transfer_valid_log_name(entry->d_name)) continue;
        if (index++ < offset) continue;

        // Room for this entry at its longest and the closing bracket, or it starts the next page.
        if (used + LOG_LIST_ENTRY_MAX + 2 > LOG_LIST_PAGE_BYTES) {
            more = true;
            index--;
            break;
        }

        char path[LOG_PATH_MAX];
        struct stat st;
        bool known = _log_path(path, entry->d_name) && stat(path, &st) == 0;
        bool open = !strcmp(entry->d_name, recording);
        int len = snprintf(
            logs + used, LOG_LIST_ENTRY_MAX, "%s{\"name\":\"%s\",\"size\":%lu%s}",
            count > 0 ? "," : "", entry->d_name, known ? (unsigned long)(uint32_t)st.st_size : 0UL,
            open ? ",\"recording\":true" : ""
        );
        if (len <= 0 || len >= LOG_LIST_ENTRY_MAX) {
            logs[used] = '\0'; // cannot happen with a valid name; leave the entry out
            continue;
        }
        used += (size_t)len;
        count++;
    }
    closedir(dir);

    logs[used++] = ']';
    logs[used] = '\0';

    // A reply that lost "next" to a failed allocation must not pass for the whole list.
    bool added = cJSON_AddNumberToObject(response, "offset", offset) != NULL &&
                 cJSON_AddNumberToObject(response, "count", count) != NULL &&
                 (!more || cJSON_AddNumberToObject(response, "next", index) != NULL);

    if (!added) {
        free(logs);
    } else if (json_add_owned(response, "logs", logs, true)) {
        return CMD_OK;
    }
    return _fail(response, "Out of memory", "no_memory");
}

static const websocket_command_t cmd_log_list_s = {
    .command = "logList",
    .func = &cmd_log_list,
};

/**
 * Reading a recording keeps the card busy, so it waits until nothing else needs it: no session,
 * and no recording being written (reading the file that is being written would also see it half
 * saved).
 * @return true if an error was added to the response.
 */
static bool _get_refused(cJSON* response) {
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
    // Also while a stopped recording is still being saved.
    if (data_logger_file_open()) {
        websocket_add_error(response, "Not while a recording is running", "recording_active");
        return true;
    }
    if (eom_hal_get_sd_size_bytes() <= 0) {
        websocket_add_error(response, "No SD card", "no_sd");
        return true;
    }
    return false;
}

// Most bytes a packed piece may have. Of real recordings the largest was 1,840, the average 1,100.
#define LOG_PACKED_MAX (TRANSFER_BINARY_MAX / 2)

/**
 * The bytes packed (util/deflate.h), in a block like theirs (WS_TEXT_ROOM free bytes in front);
 * *packed is how many. NULL: they would not get to half their size, or the memory is not there. They
 * then go out as they are.
 */
static char* _packed(const uint8_t* bytes, uint32_t length, size_t* packed) {
    char* block = malloc(WS_TEXT_ROOM + LOG_PACKED_MAX);
    uint16_t* table = malloc(DEFLATE_TABLE * sizeof(uint16_t));
    *packed = 0;
    if (block != NULL && table != NULL) {
        *packed = deflate_pack(bytes, length, (uint8_t*)block + WS_TEXT_ROOM, LOG_PACKED_MAX, table);
    }
    free(table);
    if (*packed != 0) return block;
    free(block);
    return NULL;
}

/**
 * {"logGet": {"name": "log-20261204-101500.csv", "offset": 0, "length": 2048}}: up to `length`
 * bytes of a recording from `offset`, in base64. With "binary": true the bytes come as they are,
 * in a binary frame just before the reply: with no base64 to build and to print again into the
 * reply, a piece twice as long takes half the memory. With "deflate": true too they are packed, which
 * makes a third of them.
 */
static command_err_t cmd_log_get(cJSON* command, cJSON* response, websocket_client_t* client) {
    cJSON* name_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "name") : NULL;
    cJSON* offset_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "offset") : NULL;
    cJSON* length_item = cJSON_IsObject(command) ? cJSON_GetObjectItem(command, "length") : NULL;
    const char* name = cJSON_IsString(name_item) ? name_item->valuestring : NULL;
    bool binary = cJSON_IsObject(command) && cJSON_IsTrue(cJSON_GetObjectItem(command, "binary"));
    bool deflate = binary && cJSON_IsTrue(cJSON_GetObjectItem(command, "deflate"));
    const uint32_t most = binary ? TRANSFER_BINARY_MAX : TRANSFER_CHUNK_MAX;
    uint32_t offset = 0, length = most;
    char path[LOG_PATH_MAX];

    if (!transfer_valid_log_name(name) || !_log_path(path, name)) {
        return _fail(
            response, "name must be a recording's file name, as logList gives it", "invalid_argument"
        );
    }
    if ((offset_item != NULL && !_whole(offset_item, 4294967295.0, &offset)) ||
        (length_item != NULL && (!_whole(length_item, most, &length) || length == 0))) {
        cJSON_AddNumberToObject(response, "chunk", most);
        return CMD_ARG_ERR;
    }

    if (_get_refused(response)) {
        log_reader_close(&reading);
        return CMD_FAIL;
    }

    // In front of the bytes, room for their frame's header.
    char* block = malloc(WS_TEXT_ROOM + length);
    if (block == NULL) return _fail(response, "Out of memory", "no_memory");
    uint8_t* bytes = (uint8_t*)block + WS_TEXT_ROOM;

    log_reader_result_t result =
        log_reader_read(&reading, path, offset, bytes, &length, esp_timer_get_time() / 1000);
    uint32_t size = reading.size;

    if (result != LOG_READER_OK) {
        free(block);
        if (result == LOG_READER_NOT_FOUND) {
            websocket_add_error(response, "No such recording", "not_found");
            return CMD_NOT_FOUND;
        }
        if (result == LOG_READER_PAST_END) {
            cJSON_AddNumberToObject(response, "size", size);
            return _fail(response, "offset is past the end of the file", "bad_offset");
        }
        return _fail(response, "Cannot read the recording", "read_failed");
    }

    uint32_t crc = transfer_crc32(0, bytes, length);
    char* text = NULL;
    if (binary) {
        size_t send = length;
        char* packed = deflate ? _packed(bytes, length, &send) : NULL;
        deflate = packed != NULL;
        if (deflate) {
            free(block);
            block = packed;
        } else {
            send = length;
        }
        bool sent = websocket_send_binary(client, block, send) == ESP_OK;
        free(block);
        // The connection is closed then: nobody gets to see this.
        if (!sent) return _fail(response, "Cannot send the recording", "read_failed");
    } else {
        text = malloc(BASE64_ENCODED_LEN(length) + 1);
        if (text != NULL) base64_encode(bytes, length, text);
        free(block);
        if (text == NULL) return _fail(response, "Out of memory", "no_memory");
    }

    // A reply that lost a field to a failed allocation must not pass for a whole one.
    bool added = cJSON_AddStringToObject(response, "name", name) != NULL &&
                 cJSON_AddNumberToObject(response, "size", size) != NULL &&
                 cJSON_AddNumberToObject(response, "offset", offset) != NULL &&
                 cJSON_AddNumberToObject(response, "length", length) != NULL &&
                 cJSON_AddNumberToObject(response, "crc32", crc) != NULL &&
                 cJSON_AddNumberToObject(response, "next", offset + length) != NULL &&
                 cJSON_AddBoolToObject(response, "eof", offset + length >= size) != NULL &&
                 (!binary || cJSON_AddBoolToObject(response, "binary", true) != NULL) &&
                 (!deflate || cJSON_AddBoolToObject(response, "deflate", true) != NULL);

    if (!added) {
        free(text);
    } else if (binary || json_add_owned(response, "data", text, false)) {
        return CMD_OK;
    }
    return _fail(response, "Out of memory", "no_memory");
}

static const websocket_command_t cmd_log_get_s = {
    .command = "logGet",
    .func = &cmd_log_get,
};

// On the web server's task, the only one that reads or closes the file.
static void _close_if_idle(void* arg) {
    if (log_reader_idle(&reading, esp_timer_get_time() / 1000)) log_reader_close(&reading);
    idle_check_queued = false;
    websocket_job_done();
}

void api_fsutils_tick(void) {
    static int64_t next_ms = 0;
    int64_t now_ms = esp_timer_get_time() / 1000;
    if (reading.fd < 0 || idle_check_queued || now_ms < next_ms) return;
    // Not closed here: closing waits for the card while a recording is being written, and the
    // main loop must not.
    next_ms = now_ms + LOG_READER_IDLE_MS;
    idle_check_queued = true;
    if (websocket_queue_job(_close_if_idle, NULL) != WS_JOB_QUEUED) idle_check_queued = false;
}

void api_fsutils_client_gone(void) {
    log_reader_close(&reading);
}

void api_register_fsutils(void) {
    websocket_register_command(&cmd_log_list_s);
    websocket_register_command(&cmd_log_get_s);
}
