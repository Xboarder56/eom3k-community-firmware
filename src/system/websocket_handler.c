#include "system/websocket_handler.h"

#include "api/index.h"
#include "cJSON.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "orgasm_control.h"
#include "system/http_server.h"
#include "system/phone_link.h"
#include "system/sd_display_bus.h"
#include "system/web_ui.h"
#include "update_mode.h"
#include "util/console_policy.h"
#include "util/json_print.h"
#include "util/json_scan.h"
#include "util/json_text.h"
#include "util/list.h"
#include "util/phone_policy.h"
#include "util/redact.h"
#include "util/web_origin.h"
#include "util/web_ui_http.h"
#include "util/ws_backpressure.h"
#include "util/ws_peer.h"
#include "wifi_manager.h"
#include <errno.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static const char* TAG = "websocket_handler";

// Payloads longer than this are logged as their size and their first characters only: writing a
// 3 KB chunk to the serial port takes a quarter of a second, during which the server does nothing
// else.
#define WS_LOG_PAYLOAD_MAX 512
#define WS_LOG_PAYLOAD_HEAD 96

/**
 * Log a frame's text. Anything that names the Wi-Fi password setting is logged by size only:
 * configList replies and configSet commands carry the password, and so can a console command
 * ("config set wifi_key ...") or its output. A frame with a JSON \u escape is treated the same,
 * since an escape can spell the name ("wifi\u005fkey").
 */
static void _log_payload(const char* what, const char* payload, size_t len) {
    // Only with log_ws_commands: at 115200 baud each byte logged costs about 0.1 ms on this task.
    if (payload == NULL || !Config.log_ws_commands) return;

    if (redact_mentions_secret(payload)) {
        ESP_LOGI(TAG, "%s: (%u bytes, not logged: may contain wifi_key)", what, (unsigned)len);
    } else if (len > WS_LOG_PAYLOAD_MAX) {
        ESP_LOGI(TAG, "%s: (%u bytes) %.*s...", what, (unsigned)len, WS_LOG_PAYLOAD_HEAD, payload);
    } else {
        ESP_LOGI(TAG, "%s: %s", what, payload);
    }
}

// The commands, in the order they were registered, all of them at start-up. A table that grows by 16:
// a list took a block of 16 bytes for each.
static const websocket_command_t** _commands = NULL;
static size_t _command_count = 0;

// Connected clients. Changed only on the httpd task (open/close callbacks), and read there
// (request handlers, queued broadcast work) without a lock. Commands from the Phone Link client
// can run on a task of their own (doc/BLE.md 13.7): the readers they use (client count and list)
// take _list_lock, which the two changes take as well. The httpd frees a client after its close
// callback, so a reader under the lock never sees a freed one.
static list_t _client_list = LIST_DEFAULT();
static SemaphoreHandle_t _list_lock = NULL;

// Held around each command by both transports: a command never runs while another does,
// whichever task each runs on (the web server's, or Phone Link's own while Wi-Fi is down).
// Except "stop", which takes no lock and never waits (api/edging.c): a stop never queues behind a
// long command (configSave, recordingStart). setMode and setMotor make a stop that came while
// they ran win (_stop_wins), as if it had waited for them.
static SemaphoreHandle_t _api_lock = NULL;

static void _list_take(void) {
    if (_list_lock != NULL) xSemaphoreTake(_list_lock, portMAX_DELAY);
}

static void _list_give(void) {
    if (_list_lock != NULL) xSemaphoreGive(_list_lock);
}

// Running server, used to queue broadcasts onto the httpd task. Guarded by _server_lock so a
// broadcast can never be queued on a server that is being stopped.
static httpd_handle_t _server = NULL;
static SemaphoreHandle_t _server_lock = NULL;

// Broadcast jobs waiting to run on the httpd task. Readings are coalesced (at most one pending)
// and the total is capped, so a busy or stalled httpd task cannot accumulate a backlog.
// The cap must stay below the httpd control mailbox, CONFIG_LWIP_UDP_RECVMBOX_SIZE (6), which
// also carries the session closes httpd_sess_trigger_close() queues. On ESP-IDF 4.4 lwIP drops a
// datagram to a full mailbox while httpd_queue_work() still returns ESP_OK (lwip api_msg.c
// recv_udp(), lines 283-285): the job would never run nor be freed, and a lost readings job would
// leave _readings_pending set, stopping readings until the server restarts. ESP-IDF 6.1 reserves
// a slot first and returns ESP_FAIL instead (esp_http_server httpd_main.c:160-171). 4 leaves room
// for two closes.
#define WS_BROADCAST_MAX_PENDING 4
static uint8_t _pending_jobs = 0;
static bool _readings_pending = false;
static bool _knob_light_pending = false;

// Next connection's clientList id. Only the httpd task opens connections.
static uint32_t _next_client_id = 1;

// Number of clients subscribed to readings. Written on the httpd task, read by the main loop to
// decide whether to build a readings frame at all.
static volatile int _readings_subscribers = 0;

// Sessions in _client_list (WebSocket or not). Written on the httpd task when a session opens or
// closes; other tasks (the main loop) read this instead of walking the list, which only the httpd
// task may touch: it frees a client when its session closes.
static volatile int _sessions = 0;

// Samples turned down by websocket_readings_wanted or websocket_broadcast while someone was
// subscribed. Only the main loop writes it.
static volatile uint32_t _readings_skipped = 0;

// TCP keepalive: detect peers that vanished without closing (sleeping phone, WiFi drop) in
// about KEEPIDLE + KEEPINTVL * KEEPCNT seconds, so their slot is freed.
#define WS_KEEPALIVE_IDLE_S 10
#define WS_KEEPALIVE_INTERVAL_S 5
#define WS_KEEPALIVE_COUNT 3

// How long a client's send buffer may stay continuously full (EAGAIN) before we treat the
// peer as stalled and close its session. Must outlast normal 2.4 GHz Wi-Fi retransmissions
// (~1.5 s RTO) and BLE scan coexistence pauses without blocking the httpd task.
#define WS_CLIENT_STALL_TIMEOUT_MS 5000

// Maximum time to wait to finish the tail of a partially written WebSocket frame (0 < sent <
// total) so framing is preserved across brief buffer backpressure while keeping httpd bounded.
#define WS_PARTIAL_SEND_TIMEOUT_MS 350

typedef struct {
    char* block; // WS_TEXT_ROOM free bytes, then the text
    size_t len;  // of the text
    int broadcast_flags;
} ws_broadcast_job_t;

static void _lock(void) {
    if (_server_lock == NULL) _server_lock = xSemaphoreCreateMutex();
    xSemaphoreTake(_server_lock, portMAX_DELAY);
}

static void _unlock(void) {
    xSemaphoreGive(_server_lock);
}

void websocket_server_started(httpd_handle_t server) {
    _lock();
    _server = server;
    _pending_jobs = 0;
    _readings_pending = false;
    _knob_light_pending = false;
    _unlock();
}

void websocket_server_stopping(void) {
    _lock();
    _server = NULL;
    _unlock();
    // A phone command queued on this server would never run: hand it to Phone Link's own task.
    phone_link_server_stopping();
}

bool _is_websocket(websocket_client_t* client) {
    return httpd_ws_get_fd_info(client->server, client->fd) == HTTPD_WS_CLIENT_WEBSOCKET;
}

/**
 * Free internal heap, measured as getState's freeHeap.
 */
static size_t _free_heap(void) {
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

/**
 * True if lwIP would report the socket writable: its unacknowledged data is under the send
 * low-water marks (TCP_SNDLOWAT bytes free, fewer than TCP_SNDQUEUELOWAT segments). Never waits.
 */
static bool _socket_writable(int fd) {
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
    struct timeval tv = {0, 0};
    return select(fd + 1, NULL, &wfds, NULL, &tv) > 0;
}

/**
 * The client could not take a frame just now. Disconnect it once that has lasted
 * WS_CLIENT_STALL_TIMEOUT_MS without a frame going out whole. Returns ESP_FAIL if it was closed.
 */
static esp_err_t _note_stall(websocket_client_t* client) {
    int64_t now_ms = esp_timer_get_time() / 1000;
    if (!ws_stall_expired(&client->stall_since_ms, now_ms, WS_CLIENT_STALL_TIMEOUT_MS)) {
        return ESP_OK;
    }
    ESP_LOGW(
        TAG,
        "Client fd %d stalled for %lld ms, disconnecting",
        client->fd,
        (long long)(now_ms - client->stall_since_ms)
    );
    httpd_sess_trigger_close(client->server, client->fd);
    return ESP_FAIL;
}

/**
 * The frame of a message: writes its header into the room in front of the content (block is
 * WS_TEXT_ROOM bytes, then len bytes of it), so that nothing is copied and header and content go
 * out in one piece. Returns where the frame starts and its size, or NULL if it is too long for
 * the header (64 KB: no message of ours).
 */
static const char* _frame(char* block, size_t len, httpd_ws_type_t type, size_t* total) {
    uint8_t* text = (uint8_t*)block + WS_TEXT_ROOM;
    size_t header_len;
    if (len <= 125) {
        header_len = 2;
        text[-1] = (uint8_t)len;
    } else if (len <= 0xFFFF) {
        header_len = 4;
        text[-3] = 126;
        text[-2] = (uint8_t)(len >> 8);
        text[-1] = (uint8_t)(len & 0xFF);
    } else {
        return NULL;
    }
    text[-(int)header_len] = 0x80 | (uint8_t)type; // FIN + type
    *total = header_len + len;
    return (const char*)text - header_len;
}

static const char* _frame_text(char* block, size_t len, size_t* total) {
    return _frame(block, len, HTTPD_WS_TYPE_TEXT, total);
}

/**
 * Send one complete text frame (_frame_text) without blocking the httpd task on a dead reader.
 *
 * - If the whole frame fits at once, clear any stall timer and return.
 * - If the send buffer is temporarily full (0 bytes written / EAGAIN), drop this broadcast
 *   frame cleanly and return ESP_ERR_TIMEOUT: framing is still intact, and Wi-Fi/BLE
 *   coexistence or a single TCP retransmit (~1.5 s) will drain shortly. Only disconnect if the
 *   buffer stays full continuously for WS_CLIENT_STALL_TIMEOUT_MS.
 * - If lwIP accepted part of the frame (0 < sent < total), finish writing the remaining
 *   bytes within WS_PARTIAL_SEND_TIMEOUT_MS so the WebSocket stream is never left half-framed;
 *   disconnect only if the peer still cannot take those remaining bytes.
 */
static esp_err_t _send_frame_nonblocking(websocket_client_t* client, const char* frame, size_t total) {
    int sent = httpd_socket_send(client->server, client->fd, frame, total, MSG_DONTWAIT);

    if (sent == (int)total) {
        client->stall_since_ms = 0;
        return ESP_OK;
    }

    if (sent == HTTPD_SOCK_ERR_TIMEOUT || sent == 0) {
        return _note_stall(client) == ESP_OK ? ESP_ERR_TIMEOUT : ESP_FAIL;
    }

    if (sent > 0) {
        size_t offset = (size_t)sent;
        int64_t deadline_us = esp_timer_get_time() + (WS_PARTIAL_SEND_TIMEOUT_MS * 1000LL);
        while (offset < total) {
            int64_t rem_us = deadline_us - esp_timer_get_time();
            if (rem_us <= 0) break;

            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(client->fd, &wfds);
            struct timeval tv = {
                .tv_sec = (time_t)(rem_us / 1000000LL),
                .tv_usec = (suseconds_t)(rem_us % 1000000LL),
            };
            int ready = select(client->fd + 1, NULL, &wfds, NULL, &tv);
            if (ready < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (ready == 0) break;

            int n = httpd_socket_send(
                client->server, client->fd, frame + offset, total - offset, MSG_DONTWAIT
            );
            if (n > 0) {
                offset += (size_t)n;
            } else if (n != HTTPD_SOCK_ERR_TIMEOUT) {
                break;
            }
        }
        if (offset == total) {
            client->stall_since_ms = 0;
            return ESP_OK;
        }
        ESP_LOGW(
            TAG,
            "Client fd %d not keeping up (partial send %u/%u), disconnecting",
            client->fd,
            (unsigned)offset,
            (unsigned)total
        );
        httpd_sess_trigger_close(client->server, client->fd);
        return ESP_FAIL;
    }

    ESP_LOGW(TAG, "Client fd %d send failed (%d), disconnecting", client->fd, sent);
    httpd_sess_trigger_close(client->server, client->fd);
    return ESP_FAIL;
}

void websocket_client_set_readings(websocket_client_t* client, bool enable, uint16_t interval_ms) {
    if (client == NULL) return;

    bool was = (client->broadcast_flags & WS_BROADCAST_READINGS) != 0;

    if (client->transport == WS_TRANSPORT_BLE) {
        // Paced and counted by Phone Link (phone_link_readings_wanted), never sent from here.
        if (enable) {
            client->broadcast_flags |= WS_BROADCAST_READINGS;
            client->readings_interval_ms = interval_ms;
            client->readings_next_ms = 0;
        } else {
            client->broadcast_flags &= ~WS_BROADCAST_READINGS;
        }
        return;
    }

    if (enable) {
        client->broadcast_flags |= WS_BROADCAST_READINGS;
        client->readings_interval_ms = interval_ms;
        client->readings_next_ms = 0; // first frame goes out with the next sample
        if (!was) _readings_subscribers++;
    } else {
        client->broadcast_flags &= ~WS_BROADCAST_READINGS;
        if (was && _readings_subscribers > 0) _readings_subscribers--;
    }
}

bool websocket_readings_wanted(void) {
    // The phone takes readings from the same frame, at its own pace (doc/BLE.md 11.2).
    if (phone_link_readings_wanted()) return true;
    if (_readings_subscribers <= 0) return false;

    // Skip building a frame while the previous one is still queued (it would be dropped anyway),
    // or while memory is short: then the frame itself, and every copy the network stack would
    // keep of it, are not made. Unlocked read of a bool; at worst one sample is skipped or built
    // in vain.
    if (_readings_pending || _free_heap() < WS_READINGS_MIN_FREE_HEAP) {
        _readings_skipped++;
        return false;
    }
    return true;
}

bool websocket_knob_light_wanted(void) {
    return !_knob_light_pending && _pending_jobs < WS_BROADCAST_MAX_PENDING - 1;
}

uint32_t websocket_readings_skipped(void) {
    return _readings_skipped;
}

/**
 * Per-client readings pacing. Readings jobs are produced once per control-loop sample; each
 * client only gets the ones that keep it at its requested rate. The schedule advances by the
 * interval (not "now + interval"), so the average rate matches the request even though samples
 * arrive on a coarser grid; after a gap (dropped jobs, busy httpd) it restarts instead of
 * bursting to catch up.
 */
static bool _readings_due(websocket_client_t* client, int64_t now_ms) {
    if (client->readings_interval_ms == 0) return true;
    if (now_ms < client->readings_next_ms) return false;

    int64_t next = client->readings_next_ms + client->readings_interval_ms;
    if (next <= now_ms) next = now_ms + client->readings_interval_ms;
    client->readings_next_ms = next;
    return true;
}

/**
 * Runs on the httpd task: fan a serialized broadcast out to every subscribed client.
 */
static void _broadcast_work(void* arg) {
    ws_broadcast_job_t* job = (ws_broadcast_job_t*)arg;
    bool readings = (job->broadcast_flags & WS_BROADCAST_READINGS) != 0;
    int64_t now_ms = esp_timer_get_time() / 1000;
    size_t total = 0;
    // Never NULL: _broadcast_block() takes no longer text.
    const char* frame = _frame_text(job->block, job->len, &total);

    websocket_client_t* client = NULL;
    list_foreach(_client_list, client) {
        if (!(client->broadcast_flags & job->broadcast_flags) || !_is_websocket(client)) continue;

        if (!readings) {
            // Events and status are never held back; they are lost only if the send buffer is
            // full, which the readings check below keeps rare.
            if (_send_frame_nonblocking(client, frame, total) == ESP_ERR_TIMEOUT) {
                ESP_LOGW(TAG, "Client fd %d send buffer full, broadcast dropped", client->fd);
            }
            continue;
        }

        if (!_readings_due(client, now_ms)) continue;

        // Each frame sent stays in the network stack until the client acknowledges it, so a
        // client that falls behind gets no more readings until it has caught up (doc/WebSocket.md,
        // "Memory and dropped readings").
        switch (ws_readings_verdict(_free_heap(), _socket_writable(client->fd))) {
        case WS_READINGS_SEND:
            if (_send_frame_nonblocking(client, frame, total) != ESP_OK) {
                client->readings_dropped++;
            }
            break;
        case WS_READINGS_DROP_BACKLOG:
            client->readings_dropped++;
            _note_stall(client);
            break;
        default:
            client->readings_dropped++;
            break;
        }
    }

    _lock();
    if (_pending_jobs > 0) _pending_jobs--;
    if (job->broadcast_flags & WS_BROADCAST_READINGS) _readings_pending = false;
    if (job->broadcast_flags & WS_BROADCAST_KNOB_LIGHT) _knob_light_pending = false;
    _unlock();

    free(job->block);
    free(job);
}

/**
 * Whether a broadcast may be queued now. Readings are dropped while a previous readings broadcast
 * is still pending (they are superseded by the next one anyway). Nobody connected: nothing to do.
 */
static bool _broadcast_fits(int broadcast_flags) {
    bool readings = (broadcast_flags & WS_BROADCAST_READINGS) != 0;
    if (_sessions <= 0) return false;
    _lock();
    bool skip = _server == NULL || _pending_jobs >= WS_BROADCAST_MAX_PENDING ||
                (readings && _readings_pending);
    _unlock();
    if (!skip) return true;
    if (_server == NULL) return false;
    if (readings) {
        _readings_skipped++;
    } else {
        // Clients see no gap for it (readings have seq), so the log says it.
        ESP_LOGW(TAG, "Web server busy: an event or status message was not sent");
    }
    return false;
}

/**
 * Queue a message's text (block: WS_TEXT_ROOM free bytes, then the text), which this takes over.
 * Safe to call from any task and never blocks on the network: the actual sends happen on the
 * httpd task.
 */
static esp_err_t _broadcast_block(char* block, int broadcast_flags) {
    if (block == NULL) return ESP_ERR_NO_MEM;
    size_t len = strlen(block + WS_TEXT_ROOM);
    if (len > 0xFFFF) {
        free(block);
        return ESP_ERR_INVALID_SIZE;
    }
    // A text frame that is not valid UTF-8 makes every browser close the connection (RFC 6455,
    // 8.1), again at each reconnect. A setting from a file in another encoding, or a plugin's
    // text, can hold anything: its bad bytes go out as "?".
    console_sanitize_utf8(block + WS_TEXT_ROOM);

    ws_broadcast_job_t* job = malloc(sizeof(ws_broadcast_job_t));
    if (job == NULL) {
        free(block);
        return ESP_ERR_NO_MEM;
    }

    job->block = block;
    job->len = len; // the UTF-8 repair above keeps the length
    job->broadcast_flags = broadcast_flags;

    esp_err_t err = ESP_FAIL;

    _lock();
    if (_server != NULL) {
        err = httpd_queue_work(_server, _broadcast_work, job);
        if (err == ESP_OK) {
            _pending_jobs++;
            if (broadcast_flags & WS_BROADCAST_READINGS) _readings_pending = true;
            if (broadcast_flags & WS_BROADCAST_KNOB_LIGHT) _knob_light_pending = true;
        }
    }
    _unlock();

    if (err != ESP_OK) {
        free(block);
        free(job);
    }

    return ESP_OK;
}

esp_err_t websocket_broadcast(cJSON* root, int broadcast_flags) {
    // The phone gets its copy whether or not a WebSocket server runs (doc/BLE.md 11.2).
    phone_link_broadcast(root, broadcast_flags);
    if (!_broadcast_fits(broadcast_flags)) return ESP_OK;
    return _broadcast_block(json_print_with_room(root, WS_TEXT_ROOM), broadcast_flags);
}

esp_err_t websocket_broadcast_text(
    void (*write)(json_text_t* text, void* arg), void* arg, int broadcast_flags
) {
    if (!(broadcast_flags & WS_BROADCAST_NOT_PHONE)) {
        phone_link_broadcast_text(write, arg, broadcast_flags);
    }
    if (!_broadcast_fits(broadcast_flags)) return ESP_OK;
    return _broadcast_block(
        json_text_build(WS_TEXT_ROOM, false, write, arg, NULL), broadcast_flags
    );
}

int websocket_client_count(void) {
    int count = 0;
    websocket_client_t* client = NULL;
    _list_take();
    list_foreach(_client_list, client) {
        if (_is_websocket(client)) count++;
    }
    _list_give();
    return count;
}

int websocket_session_count(void) {
    return _sessions;
}

int websocket_readings_subscriber_count(void) {
    return _readings_subscribers;
}

static bool _add_client(cJSON* array, const websocket_client_t* client, bool self, int64_t now_ms) {
    cJSON* entry = cJSON_CreateObject();
    if (entry == NULL) return false;
    bool readings = (client->broadcast_flags & WS_BROADCAST_READINGS) != 0;
    // The rate asked for, to 0.1 Hz; 0 when not subscribed.
    double hz = readings && client->readings_interval_ms > 0
                    ? (double)(int)(10000.0 / client->readings_interval_ms + 0.5) / 10.0
                    : 0;

    bool ok = cJSON_AddNumberToObject(entry, "id", client->id) != NULL &&
              (!self || cJSON_AddBoolToObject(entry, "you", true) != NULL) &&
              cJSON_AddStringToObject(
                  entry, "transport", client->transport == WS_TRANSPORT_BLE ? "ble" : "ws"
              ) != NULL &&
              cJSON_AddStringToObject(entry, "ip", client->peer) != NULL &&
              cJSON_AddNumberToObject(entry, "port", client->port) != NULL &&
              cJSON_AddNumberToObject(entry, "connectedMs", now_ms - client->connected_ms) != NULL &&
              cJSON_AddNumberToObject(entry, "readingsHz", hz) != NULL &&
              cJSON_AddBoolToObject(
                  entry, "events", (client->broadcast_flags & WS_BROADCAST_EVENTS) != 0
              ) != NULL &&
              cJSON_AddNumberToObject(entry, "readingsDropped", client->readings_dropped) != NULL &&
              (client->last_command_ms == 0 ||
               cJSON_AddNumberToObject(
                   entry, "lastCommandAgoMs", now_ms - client->last_command_ms
               ) != NULL);
    if (!ok || !cJSON_AddItemToArray(array, entry)) {
        cJSON_Delete(entry);
        return false;
    }
    return true;
}

bool websocket_add_client_list(cJSON* array, const websocket_client_t* self) {
    int64_t now_ms = esp_timer_get_time() / 1000;
    websocket_client_t* client = NULL;
    bool ok = true;
    _list_take();
    list_foreach(_client_list, client) {
        if (!_is_websocket(client)) continue;
        if (!_add_client(array, client, client == self, now_ms)) {
            ok = false;
            break;
        }
    }
    _list_give();
    // The phone, while it is connected and allowed (doc/BLE.md 11.1).
    const websocket_client_t* phone = phone_link_client();
    if (ok && phone != NULL) ok = _add_client(array, phone, phone == self, now_ms);
    return ok;
}

static void _json_add_error(cJSON* root, const char* error) {
    const char* err_key = "error";
    if (root == NULL || !cJSON_IsObject(root)) {
        ESP_LOGW(TAG, "Attempt to add error to non-object: %s", error);
        return;
    }

    cJSON* err_obj = cJSON_GetObjectItem(root, err_key);

    if (err_obj == NULL) {
        cJSON_AddStringToObject(root, err_key, error);
        return;
    }

    if (!cJSON_IsArray(err_obj)) {
        // Replacing the item would free it: take it out, then put it into the array.
        cJSON* err_array = cJSON_CreateArray();
        if (err_array == NULL) return; // the first error stands
        cJSON_AddItemToArray(err_array, cJSON_DetachItemViaPointer(root, err_obj));
        if (!cJSON_AddItemToObject(root, err_key, err_array)) {
            cJSON_Delete(err_array);
            return;
        }
        err_obj = err_array;
    }

    cJSON* err_item = cJSON_CreateString(error);
    cJSON_AddItemToArray(err_obj, err_item);
}

void websocket_add_error(cJSON* response, const char* message, const char* code) {
    _json_add_error(response, message);
    // Keep the first code if several errors pile up in one response.
    if (code != NULL && cJSON_IsObject(response) && !cJSON_HasObjectItem(response, "code")) {
        cJSON_AddStringToObject(response, "code", code);
    }
}

static const char* _command_err_code(command_err_t err) {
    switch (err) {
    case CMD_FAIL: return "failed";
    case CMD_ARG_ERR: return "invalid_argument";
    case CMD_SUBCOMMAND_NOT_FOUND: return "subcommand_not_found";
    case CMD_SUBCOMMAND_REQUIRED: return "subcommand_required";
    case CMD_NOT_FOUND: return "not_found";
    default: return "error";
    }
}

void websocket_register_command(const websocket_command_t* command) {
    // Commands are registered at boot, on the main task, before any client can connect.
    if (_api_lock == NULL) _api_lock = xSemaphoreCreateMutex();
    if (_list_lock == NULL) _list_lock = xSemaphoreCreateMutex();
    if (_command_count % 16 == 0) {
        void* table = realloc(_commands, (_command_count + 16) * sizeof(*_commands));
        if (table == NULL) {
            ESP_LOGE(TAG, "Command registration failed, NO MEM!");
            return;
        }
        _commands = table;
    }
    _commands[_command_count++] = command;
    ESP_LOGD(TAG, "* Command: %s", command->command);
}

void websocket_run_command(
    const char* command, cJSON* data, cJSON* response, websocket_client_t* client
) {
    ESP_LOGD(TAG, "Running command: %s", command);

    for (size_t i = 0; i < _command_count; i++) {
        const websocket_command_t* cmd = _commands[i];
        if (!strcmp(command, cmd->command)) {
            command_err_t err;
            // Over Bluetooth only the commands of doc/BLE.md 11.3 run; a new command is refused
            // until it is added there. Unknown commands keep unknown_command (below).
            if (client != NULL && client->transport == WS_TRANSPORT_BLE &&
                !phone_policy_command_allowed(command)) {
                websocket_add_error(response, PHONE_ERR_NOT_OVER_BLE_TEXT, PHONE_ERR_NOT_OVER_BLE_CODE);
                return;
            }
            if (cmd->during_update) {
                err = cmd->func(data, response, client);
            } else if (!update_mode_try_work()) {
                websocket_add_error(response, "Firmware update in progress", "busy");
                return;
            } else {
                err = cmd->func(data, response, client);
                update_mode_end_work();
            }
            if (err != CMD_OK) {
                cJSON_AddNumberToObject(response, "errno", err);
                if (!cJSON_HasObjectItem(response, "code")) {
                    cJSON_AddStringToObject(response, "code", _command_err_code(err));
                }
            }
            return;
        }
    }

    websocket_add_error(response, "NOT IMPLEMENTED", "unknown_command");
}

// The nonce goes back as it was sent, a number or a text. (Numbers used to be cut to a 32-bit
// integer, so a client that uses its clock in ms could not match its replies. cJSON prints 15
// digits.) Anything else, which
// was never of use, as a number as before.
static bool _add_nonce(cJSON* reply, const cJSON* nonce) {
    if (cJSON_IsString(nonce)) {
        return cJSON_AddStringToObject(reply, "nonce", nonce->valuestring) != NULL;
    }
    double value = cJSON_IsNumber(nonce) ? nonce->valuedouble : nonce->valueint;
    return cJSON_AddNumberToObject(reply, "nonce", value) != NULL;
}

void websocket_run_commands(cJSON* commands, cJSON* response, websocket_client_t* client) {
    cJSON* el = NULL;
    char* key = NULL;
    bool first = true, skipped = false;

    cJSON_ArrayForEach(el, commands) {
        key = el->string;

        if (key != NULL) {
            // The replies of a frame's commands are all kept until it is answered. Below the
            // readings' heap floor, run only the first command of a frame, and stop wherever it
            // stands: a stop is never skipped.
            bool is_first = first;
            first = false;
            if (!is_first && strcmp(key, "stop") != 0 &&
                _free_heap() < WS_READINGS_MIN_FREE_HEAP) {
                skipped = true;
                continue;
            }

            cJSON* nonce = cJSON_GetObjectItem(el, "nonce");
            cJSON* cmd_rsp = cJSON_CreateObject();

            // A command that could not report its result, or whose reply the client could not
            // match to its request, is not run at all.
            if (cmd_rsp == NULL || (nonce != NULL && !_add_nonce(cmd_rsp, nonce))) {
                cJSON_Delete(cmd_rsp);
                // Except a stop: it needs no memory, only its reply does.
                if (strcmp(key, "stop") == 0) orgasm_control_stop();
                websocket_add_error(response, "Out of memory", "no_memory");
                continue;
            }

            bool locked = _api_lock != NULL && strcmp(key, "stop") != 0;
            if (locked) {
                // A client's stop may be queued behind this command: whatever it waits for on the
                // card, the writers there do not pause for the screen meanwhile.
                sd_display_bus_hurry(true);
                xSemaphoreTake(_api_lock, portMAX_DELAY);
            }
            websocket_run_command(key, el, cmd_rsp, client);
            if (locked) {
                xSemaphoreGive(_api_lock);
                sd_display_bus_hurry(false);
            }

            if (cJSON_GetArraySize(cmd_rsp) == 0) {
                cJSON_Delete(cmd_rsp);
            } else if (!cJSON_AddItemToObject(response, key, cmd_rsp)) {
                // The command ran but its result cannot be sent.
                ESP_LOGE(TAG, "Out of memory: dropped the reply to %s", key);
                cJSON_Delete(cmd_rsp);
            }
        }
    }

    if (skipped) {
        ESP_LOGW(TAG, "Low memory: skipped the rest of a batch");
        websocket_add_error(response, "Out of memory", "no_memory");
    }
}

bool websocket_has_stop(const char* payload, size_t len) {
    bool has_stop;
    json_scan_member(payload, len, WS_MAX_JSON_DEPTH, "stop", &has_stop);
    return has_stop;
}

char* websocket_process_text(
    char* payload, size_t len, bool take_payload, websocket_client_t* client, size_t room,
    bool* no_memory
) {
    *no_memory = false;

    // The parser recurses once per level of nesting and would overflow the task's stack long
    // before its own limit of 1000 levels, so a deeply nested frame is refused unparsed.
    bool too_deep = json_scan_depth(payload, len) > WS_MAX_JSON_DEPTH;
    // The parser allocates a node per value; bound what one frame can take of the heap.
    bool too_many_values = !too_deep && json_scan_values(payload, len) > WS_MAX_JSON_VALUES;
    // payload is zero-terminated after len bytes (both callers allocate one byte more).
    cJSON* command = too_deep || too_many_values ? NULL : cJSON_Parse(payload);
    cJSON* response = cJSON_CreateObject();
    if (command != NULL && response != NULL && take_payload) {
        // The parser has copied every text out of it: up to 4 KB that the commands can use. Not
        // before there is a reply: without one a stop is looked for in the text, below.
        free(payload);
        payload = NULL;
        take_payload = false;
    }

    // No command of this message will run: the parser or the reply got no memory, or the text is
    // not JSON. A stop runs all the same, found in the text. Only then, so it is never made twice:
    // with both, websocket_run_commands() runs it.
    bool out_of_memory = false;
    if (!too_deep && !too_many_values && (command == NULL || response == NULL)) {
        bool has_stop;
        out_of_memory = json_scan_member(payload, len, WS_MAX_JSON_DEPTH, "stop", &has_stop);
        if (has_stop) orgasm_control_stop();
    }

    if (response == NULL) {
        // Nowhere to put a result: run nothing, and say so.
    } else if (too_deep) {
        websocket_add_error(response, "JSON nested too deeply", "nesting_too_deep");
    } else if (too_many_values) {
        websocket_add_error(response, "Too many values in one message", "too_many_values");
    } else if (command == NULL && out_of_memory) {
        websocket_add_error(response, "Out of memory", "no_memory");
    } else if (command == NULL) {
        const char* where = cJSON_GetErrorPtr();
        websocket_add_error(response, where ? where : "Invalid JSON", "parse_error");
    } else if (cJSON_IsObject(command) && cJSON_GetArraySize(command) > WS_MAX_COMMANDS) {
        // Every reply is kept until the frame's reply goes out: run none of them.
        websocket_add_error(response, "Too many commands in one message", "too_many_commands");
    } else if (client != NULL) {
        client->last_command_ms = esp_timer_get_time() / 1000;
        websocket_run_commands(command, response, client);
    }

    // Done with both before the reply is printed next to its tree, the point of most memory.
    if (take_payload) free(payload);
    cJSON_Delete(command);

    char* block = NULL;
    if (response == NULL) {
        *no_memory = true;
    } else if (cJSON_GetArraySize(response) > 0) {
        block = json_print_with_room(response, room);
        if (block != NULL) {
            // Either client takes valid UTF-8 only; a setting or a plugin's text can hold anything.
            console_sanitize_utf8(block + room);
        } else {
            ESP_LOGE(TAG, "Out of memory printing a reply");
            *no_memory = true;
        }
    }

    cJSON_Delete(response);
    return block;
}

ws_job_result_t websocket_queue_job(void (*fn)(void*), void* arg) {
    ws_job_result_t result = WS_JOB_NO_SERVER;
    _lock();
    if (_server != NULL) {
        result = WS_JOB_BUSY;
        if (_pending_jobs < WS_BROADCAST_MAX_PENDING && httpd_queue_work(_server, fn, arg) == ESP_OK) {
            _pending_jobs++;
            result = WS_JOB_QUEUED;
        }
    }
    _unlock();
    return result;
}

void websocket_job_done(void) {
    _lock();
    if (_pending_jobs > 0) _pending_jobs--;
    _unlock();
}

/** The address at one end of a socket, as 16 bytes (IPv4 mapped). */
static bool _address_bytes(const struct sockaddr_storage* addr, uint8_t out[16]) {
#if CONFIG_LWIP_IPV6
    if (addr->ss_family == AF_INET6) {
        memcpy(out, ((const struct sockaddr_in6*)addr)->sin6_addr.s6_addr, 16);
        return true;
    }
#endif
    if (addr->ss_family != AF_INET) return false;
    ws_peer_map_ipv4((const uint8_t*)&((const struct sockaddr_in*)addr)->sin_addr.s_addr, out);
    return true;
}

/**
 * Is the device its own client? Only a plugin could be one (http_request, actions/http.c), and any web page
 * can install a plugin, which comes without an Origin. By the code of ESP-IDF 4.4.6 and 6.1.1 it gets as far
 * as the handshake, with its four headers, but cannot send a frame: what it can send behind the request
 * is its body, which is announced in Content-Length, and the server throws that away unread. This is for the
 * day one of these changes. Not known counts as itself.
 */
static bool _from_self(int sockfd) {
    struct sockaddr_storage peer, local;
    socklen_t peer_size = sizeof(peer), local_size = sizeof(local);
    uint8_t a[16], b[16];
    return getpeername(sockfd, (struct sockaddr*)&peer, &peer_size) != 0 ||
           getsockname(sockfd, (struct sockaddr*)&local, &local_size) != 0 ||
           !_address_bytes(&peer, a) || !_address_bytes(&local, b) || ws_peer_is_self(a, b);
}

esp_err_t websocket_open_fd(httpd_handle_t hd, int sockfd) {
    // With IPv6 in the build (ESP-IDF 4.4's), the server's socket is IPv6 and takes IPv4 too: an
    // IPv4 peer comes as ::ffff:a.b.c.d. Without it (6.1, sdkconfig.idf61) it is IPv4.
#if CONFIG_LWIP_IPV6
    char ipstr[INET6_ADDRSTRLEN] = "";
#else
    char ipstr[INET_ADDRSTRLEN] = "";
#endif
    uint16_t port = 0;
    struct sockaddr_storage addr;
    socklen_t addr_size = sizeof(addr);
    if (getpeername(sockfd, (struct sockaddr*)&addr, &addr_size) == 0) {
#if CONFIG_LWIP_IPV6
        if (addr.ss_family == AF_INET6) {
            struct sockaddr_in6* in6 = (struct sockaddr_in6*)&addr;
            if (!ws_peer_ipv4_text(in6->sin6_addr.s6_addr, ipstr, sizeof(ipstr))) {
                inet_ntop(AF_INET6, &in6->sin6_addr, ipstr, sizeof(ipstr));
            }
            port = ntohs(in6->sin6_port);
        } else
#endif
        if (addr.ss_family == AF_INET) {
            struct sockaddr_in* in4 = (struct sockaddr_in*)&addr;
            inet_ntop(AF_INET, &in4->sin_addr, ipstr, sizeof(ipstr));
            port = ntohs(in4->sin_port);
        }
    }

    ESP_LOGI(TAG, "websocket_open_fd(hd: %p, sockfd: %d) => IP: %s", hd, sockfd, ipstr);

    int keepalive = 1, idle = WS_KEEPALIVE_IDLE_S, interval = WS_KEEPALIVE_INTERVAL_S,
        count = WS_KEEPALIVE_COUNT, nodelay = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_KEEPALIVE, &keepalive, sizeof(keepalive));
    setsockopt(sockfd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(sockfd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
    setsockopt(sockfd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
    setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    websocket_client_t* client = malloc(sizeof(websocket_client_t));
    if (client == NULL) {
        ESP_LOGE(TAG, "websocket_open_fd: out of memory");
        return ESP_ERR_NO_MEM;
    }
    client->fd = sockfd;
    client->server = hd;
    client->broadcast_flags = 0;
    client->stall_since_ms = 0;
    client->readings_interval_ms = 0;
    client->readings_next_ms = 0;
    client->readings_dropped = 0;
    client->id = _next_client_id++;
    strlcpy(client->peer, ipstr, sizeof(client->peer));
    client->port = port;
    client->connected_ms = esp_timer_get_time() / 1000;
    client->last_command_ms = 0;
    client->transport = WS_TRANSPORT_WS;
    client->own_page = false;
    client->from_self = _from_self(sockfd);
    _list_take();
    if (list_add(&_client_list, client) != NULL) _sessions++;
    _list_give();
    // Let ESP-IDF handle cleanup of client context on socket close:
    httpd_sess_set_ctx(hd, sockfd, client, free);
    return ESP_OK;
}

void websocket_close_fd(httpd_handle_t hd, int sockfd) {
    ESP_LOGI(TAG, "websocket_close_fd(hd: %p, sockfd: %d)", hd, sockfd);
    websocket_client_t* client = NULL;
    list_foreach(_client_list, client) {
        if (client->fd == sockfd) {
            websocket_client_set_readings(client, false, 0);
            api_firmware_client_gone(client->id);
            api_fsutils_client_gone();
            _list_take();
            list_remove(&_client_list, client);
            if (_sessions > 0) _sessions--;
            _list_give();
            break;
        }
    }

    // When a close_fn is installed, esp_http_server does NOT close the socket itself (see
    // httpd_sess_delete); without this every finished session leaked an lwIP socket until
    // accept() failed with ENFILE and the server stopped responding.
    close(sockfd);
}

/** A header's text into buf; NULL if there is none. *cut: it did not fit, and buf holds its beginning. */
static const char* _header(httpd_req_t* req, const char* name, char buf[WEB_ORIGIN_MAX], bool* cut) {
    buf[0] = '\0';
    esp_err_t err = httpd_req_get_hdr_value_str(req, name, buf, WEB_ORIGIN_MAX);
    *cut = err != ESP_OK && err != ESP_ERR_NOT_FOUND;
    return err == ESP_ERR_NOT_FOUND ? NULL : buf;
}

esp_err_t websocket_note_origin(httpd_req_t* req) {
    websocket_client_t* client = (websocket_client_t*)req->sess_ctx;
    if (client == NULL) return ESP_OK;
    // On this task's stack: nothing of a command is on it at a handshake.
    char origin_buf[WEB_ORIGIN_MAX], host_buf[WEB_ORIGIN_MAX], forwarded_buf[WEB_ORIGIN_MAX], mdns[64];
    bool cut, host_cut, forwarded_cut;
    const char* origin = _header(req, "Origin", origin_buf, &cut);
    const char* host = _header(req, "Host", host_buf, &host_cut);
    const char* forwarded = _header(req, "X-Forwarded-Host", forwarded_buf, &forwarded_cut);
    web_origin_self_t self = {
        .host = host_cut ? NULL : host,
        // Of a long list the first entry is enough, if it is whole.
        .forwarded_host = forwarded_cut && strchr(forwarded_buf, ',') == NULL ? NULL : forwarded,
        .ip = wifi_manager_get_local_ip(),
        .mdns_name = mdns,
    };
    http_server_get_address(&self.https, &self.port);
    wifi_manager_get_mdns_name(mdns);
    client->own_page = !client->from_self && !cut &&
                       web_origin_check(origin, &self) != WEB_ORIGIN_FOREIGN;
    return ESP_OK;
}

/**
 * A command's reply (block: WS_TEXT_ROOM free bytes, then the text). Not httpd_ws_send_frame(), which
 * sends the 4 bytes of the header by themselves: with TCP_NODELAY they are a segment of their own,
 * and every segment holds a buffer for a full one, 1.5 KB, until the client has acknowledged it.
 *
 * Two goes at most, each up to the server's send timeout, as that function has: a client that takes
 * a reply slower than this must not keep the others' commands waiting. Whatever is then missing,
 * the frame is not whole, so the session cannot go on (an error closes it).
 */
static esp_err_t _send_reply(httpd_req_t* req, char* block) {
    size_t left = 0;
    const char* at = _frame_text(block, strlen(block + WS_TEXT_ROOM), &left);
    if (at == NULL) return ESP_ERR_INVALID_SIZE;
    for (int goes = 0; goes < 2 && left > 0; goes++) {
        int sent = httpd_send(req, at, left);
        if (sent <= 0) return ESP_FAIL;
        at += sent;
        left -= (size_t)sent;
    }
    return left == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t websocket_send_binary(websocket_client_t* client, char* block, size_t len) {
    if (client == NULL || client->transport != WS_TRANSPORT_WS) return ESP_ERR_NOT_SUPPORTED;
    size_t left = 0;
    const char* at = _frame(block, len, HTTPD_WS_TYPE_BINARY, &left);
    if (at == NULL) return ESP_ERR_INVALID_SIZE;
    // As _send_reply: two goes, each up to the server's send timeout.
    for (int goes = 0; goes < 2 && left > 0; goes++) {
        int sent = httpd_socket_send(client->server, client->fd, at, left, 0);
        if (sent <= 0) break;
        at += sent;
        left -= (size_t)sent;
    }
    if (left == 0) return ESP_OK;
    // Not whole: what comes next would be read as the rest of it. So nothing more goes out; the
    // command's reply then fails too, which closes the session.
    ESP_LOGW(TAG, "Client fd %d does not take a binary frame, disconnecting", client->fd);
    shutdown(client->fd, SHUT_RDWR);
    return ESP_FAIL;
}

esp_err_t websocket_handler(httpd_req_t* req) {
    if (req->method == HTTP_GET) {
        // A GET here is either the upgrade or a browser opening the device's address. Checked
        // against ESP-IDF 4.4.6 (re-check on an IDF upgrade):
        //  - httpd_uri.c 310-327: an upgrade's handshake is answered and ws_handshake_done set,
        //    then this handler is still called, with GET (5.4 the same; 6.1 returns before it).
        //  - httpd_parse.c 665 and 749-776: frames on an upgraded connection come here with
        //    method 0 (HTTP_DELETE), never GET.
        //  - httpd_ws.c 519-528: httpd_ws_get_fd_info is WEBSOCKET once the handshake is done.
        // So a GET on a connection that is not a WebSocket is a plain request: send the web UI
        // page (doc/WebUI.md). It used to get no answer at all.
        bool upgraded = httpd_ws_get_fd_info(req->handle, httpd_req_to_sockfd(req)) ==
                        HTTPD_WS_CLIENT_WEBSOCKET;
        if (web_ui_route(true, upgraded) == WEB_UI_ROUTE_PAGE) return web_ui_send_page(req);
        ESP_LOGD(TAG, "This was the handshake.");
        websocket_note_origin(req); // ESP-IDF 4.4; 6 calls it by itself (http_server.c)
        return ESP_OK;
    }

    httpd_ws_frame_t ws_pkt;
    uint8_t* buf = NULL;
    // Short messages need no memory: a stop gets in however little is left.
    uint8_t small[64];
    memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;

    // Calculate frame length:
    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "httpd_ws_recv_frame failed to get frame len: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGD(TAG, "Got frame, length: %d", ws_pkt.len);
    if (ws_pkt.len > WS_MAX_INBOUND_FRAME) {
        // The payload is still unread on the socket, so the session cannot continue: say why,
        // then let httpd close it (a handler error closes the session).
        ESP_LOGW(
            TAG, "Inbound frame of %u bytes exceeds %u, closing session", (unsigned)ws_pkt.len,
            (unsigned)WS_MAX_INBOUND_FRAME
        );
        static const char too_large[] =
            "{\"error\":\"Frame too large\",\"code\":\"frame_too_large\"}";
        httpd_ws_frame_t err_pkt = {
            .final = true,
            .type = HTTPD_WS_TYPE_TEXT,
            .payload = (uint8_t*)too_large,
            .len = sizeof(too_large) - 1,
        };
        httpd_ws_send_frame(req, &err_pkt);
        return ESP_FAIL;
    }

    if (ws_pkt.len) {
        if (ws_pkt.len < sizeof(small)) {
            memset(small, 0, sizeof(small));
            ws_pkt.payload = small;
        } else {
            buf = calloc(1, ws_pkt.len + 1);
            if (buf == NULL) {
                ESP_LOGE(TAG, "Failed to calloc memory for buf");
                return ESP_ERR_NO_MEM;
            }
            ws_pkt.payload = buf;
        }

        // Actually receive frame:
        ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "httpd_ws_recv_frame failed with %d", ret);
            goto cleanup;
        }

        if (Config.log_ws_commands) ESP_LOGI(TAG, "Got packet type 0x%02x", ws_pkt.type);
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        ESP_LOGI(TAG, "Client requesting CLOSE");
    } else if (ws_pkt.type == HTTPD_WS_TYPE_PING) {
        ESP_LOGI(TAG, "Received PING message");
    } else if (ws_pkt.type == HTTPD_WS_TYPE_PONG) {
        ESP_LOGI(TAG, "Received PONG message");
    } else if (ws_pkt.type == HTTPD_WS_TYPE_TEXT) {
        _log_payload("data", (const char*)ws_pkt.payload, ws_pkt.len);
        if (req->sess_ctx == NULL) {
            ESP_LOGE(TAG, "Request session context was NULL!");
        }
        bool no_memory = false;
        // Frees buf, the sooner the better.
        char* block = websocket_process_text(
            (char*)ws_pkt.payload, ws_pkt.len, buf != NULL, (websocket_client_t*)req->sess_ctx,
            WS_TEXT_ROOM, &no_memory
        );
        buf = NULL;

        if (block != NULL) {
            _log_payload("Transmitting response", block + WS_TEXT_ROOM, strlen(block + WS_TEXT_ROOM));
            ret = _send_reply(req, block);
            free(block);
        } else if (no_memory) {
            // Without the memory to build or print the reply (the larger ones need a few KB), say
            // so instead of sending nothing. The commands have run by now; only their results are
            // lost (doc/WebSocket.md, Memory).
            static const char no_memory_text[] =
                "{\"error\":\"Out of memory\",\"code\":\"no_memory\"}";
            httpd_ws_frame_t resp_pkt;
            memset(&resp_pkt, 0, sizeof(httpd_ws_frame_t));
            resp_pkt.type = HTTPD_WS_TYPE_TEXT;
            resp_pkt.final = true;
            resp_pkt.payload = (uint8_t*)no_memory_text;
            resp_pkt.len = sizeof(no_memory_text) - 1;
            _log_payload("Transmitting response", no_memory_text, resp_pkt.len);
            ret = httpd_ws_send_frame(req, &resp_pkt);
        }

        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to send frame: %s", esp_err_to_name(ret));
        }
    } else if (ws_pkt.type == HTTPD_WS_TYPE_BINARY && req->sess_ctx != NULL) {
        // A piece of a firmware file (doc/WebSocket.md, firmwareUpload). Written to flash here;
        // about every 16th erases the next 64 KB first (one block of the flash chip, some 0.15 s).
        // The server is free for other clients after each.
        char block[WS_TEXT_ROOM + 160];
        api_firmware_piece(
            (websocket_client_t*)req->sess_ctx, ws_pkt.payload, ws_pkt.len, block + WS_TEXT_ROOM,
            sizeof(block) - WS_TEXT_ROOM
        );
        ret = _send_reply(req, block);
    }

cleanup:
    if (buf != NULL) free(buf);
    return ret;
}

/* ---- Closing every session before a restart (api/system.c) ---- */

// Set on the httpd task once the sessions are closed.
static volatile bool _close_all_done = false;
// The server the closing job runs on.
static httpd_handle_t _server_for_close = NULL;

static void _close_all_done_work(void* arg) {
    _close_all_done = true;
}

static void _close_all_work(void* arg) {
    // A close frame first, if the socket takes it at once (1012: the server restarts), then the
    // session is closed, which sends the TCP FIN: the client sees the connection end at once,
    // instead of after a TCP timeout. Never waits for a peer.
    static const uint8_t close_frame[] = { 0x80 | HTTPD_WS_TYPE_CLOSE, 2, 0x03, 0xF4 };
    websocket_client_t* client = NULL;
    list_foreach(_client_list, client) {
        if (!_is_websocket(client)) continue;
        httpd_socket_send(
            client->server, client->fd, (const char*)close_frame, sizeof(close_frame), MSG_DONTWAIT
        );
        httpd_sess_trigger_close(client->server, client->fd);
    }
    // Queued behind the closes (httpd_sess_trigger_close queues each one as work), so it runs
    // after them.
    if (httpd_queue_work(_server_for_close, _close_all_done_work, NULL) != ESP_OK) {
        _close_all_done = true;
    }
}

bool websocket_close_all(uint32_t timeout_ms) {
    _lock();
    httpd_handle_t server = _server;
    _unlock();
    if (server == NULL) return true;

    _server_for_close = server;
    _close_all_done = false;
    if (httpd_queue_work(server, _close_all_work, NULL) != ESP_OK) return false;

    int64_t until_us = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (!_close_all_done) {
        if (esp_timer_get_time() >= until_us) return false;
        vTaskDelay(pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1);
    }
    return true;
}
