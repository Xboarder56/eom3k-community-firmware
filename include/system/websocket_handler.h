#ifndef __websocket_handler_h
#define __websocket_handler_h

#include "cJSON.h"
#include "console.h"
#include "esp_err.h"
#include "esp_http_server.h"
#include "util/json_text.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct websocket_client {
    httpd_handle_t server;
    int fd;
    int broadcast_flags;
    int64_t stall_since_ms;
    // Readings rate for this client (WS_BROADCAST_READINGS): minimum spacing between readings
    // frames and when the next one is due (esp_timer ms). Only touched on the httpd task.
    uint16_t readings_interval_ms;
    int64_t readings_next_ms;
    // Readings frames that were due to this client but not sent: its send queue was backed up or
    // full, or free heap was below WS_READINGS_MIN_FREE_HEAP (getState readingsDropped).
    uint32_t readings_dropped;
    // For clientList (2.1.1): a number no other connection since power-on has had, the peer's
    // address ("" if unknown) and port, and when it connected and last sent a text frame
    // (esp_timer ms, 0 for never).
    uint32_t id;
    char peer[46];
    uint16_t port;
    int64_t connected_ms;
    int64_t last_command_ms;
    // WS_TRANSPORT_WS, or WS_TRANSPORT_BLE for the one Phone Link client (system/phone_link.c),
    // which is never in the WebSocket client list and has no server or socket.
    uint8_t transport;
    // Opened by the device's own page, or by a program and not a browser (websocket_note_origin). Only
    // firmware updates ask (api/firmware.c), and configSet for their address, remote_update_url. False until the handshake has said so.
    bool own_page;
    // The connection comes from the device itself (websocket_open_fd): then own_page stays false.
    bool from_self;
};

#define WS_TRANSPORT_WS 0
#define WS_TRANSPORT_BLE 1
// JSON readings over Phone Link: at most this rate (doc/BLE.md 11.2).
#define WS_BLE_READINGS_MAX_HZ 2

typedef struct websocket_client websocket_client_t;

typedef int websocket_client_handle_t;
typedef command_err_t (*websocket_command_func_t)(cJSON* command, cJSON* response,
                                                  websocket_client_t* client);

struct websocket_command {
    const char* command;
    websocket_command_func_t func;
    // Runs during a firmware update too (every other command then answers "busy"). Only for a
    // command that never touches what the update uses ("stop"), and those of the update itself.
    bool during_update;
};

typedef struct websocket_command websocket_command_t;

enum {
    // Broadcast sensor readings and arousal levels:
    WS_BROADCAST_READINGS = (1 << 0),

    // Broadcast system info, including periodic SD and WiFi updates:
    WS_BROADCAST_SYSTEM = (1 << 1),

    // Broadcast device events as they happen (orgasm_denial, orgasm_permit, orgasm_start,
    // mode_set). Opt-in via {"streamEvents": true}.
    WS_BROADCAST_EVENTS = (1 << 2),

    // With WS_BROADCAST_EVENTS, for the knob_light event: only one waits for the server at a time
    // (websocket_knob_light_wanted), so that it cannot take the places of the other events.
    WS_BROADCAST_KNOB_LIGHT = (1 << 3),

    // Never for the phone (Phone Link): too large for its queue (doc/BLE.md 11.2).
    WS_BROADCAST_NOT_PHONE = (1 << 4),
};

// Free bytes in front of a message's text for the header of its WebSocket frame, so that both go
// out in one piece and the text is never copied to get one.
#define WS_TEXT_ROOM 4

// Default readings rate for {"streamReadings": true} (unchanged since 1.x: ~15 Hz).
#define WS_READINGS_DEFAULT_HZ 15
// Highest rate a client may request. The effective rate is also limited by the control loop,
// which produces one new sample per tick (~33 Hz on current firmware).
#define WS_READINGS_MAX_HZ 50

// Largest inbound frame accepted. Larger frames get an error and the session is closed
// (the unread payload would otherwise desynchronize the stream).
#define WS_MAX_INBOUND_FRAME 4096

// Deepest nesting of objects and arrays accepted in an inbound frame; deeper ones get the error
// code "nesting_too_deep". Commands need two levels. Each level costs the JSON parser 128 bytes of
// the HTTP server task's 4 KB stack, so the parser's own limit (1000) is far too high here.
#define WS_MAX_JSON_DEPTH 8

// Most values (objects, arrays, strings, numbers, literals) in one inbound frame, counted before
// parsing (json_scan_values); more get the error code "too_many_values" and are not parsed. The
// parser allocates one node per value: without a limit a 4 KB frame of [0,0,...] took about 90 KB
// of heap; at the limit a frame takes about 20 KB at most. The largest frame a client sends today,
// a configSet of every setting, has about 80 values.
#define WS_MAX_JSON_VALUES 256

// Most commands (top-level members) in one inbound frame; more get the error code
// "too_many_commands" and none of them runs. The page sends one command per frame, the tools two
// at most. Every command's reply is kept until the frame's reply is sent.
#define WS_MAX_COMMANDS 16

esp_err_t websocket_handler(httpd_req_t* req);

/**
 * A binary frame to one client, from one of its commands (on the web server's task), before the
 * command's reply. block: WS_TEXT_ROOM free bytes, then len bytes (at most 64 KB). Waits for the
 * client as a reply does. After an error the connection is of no more use, and closes.
 */
esp_err_t websocket_send_binary(websocket_client_t* client, char* block, size_t len);

/** At a WebSocket's handshake: keeps in its client whose page opened it. Refuses nothing. */
esp_err_t websocket_note_origin(httpd_req_t* req);

/**
 * Subscribe a client to readings at interval_ms spacing, or unsubscribe (enable false).
 * Call on the httpd task (command handlers run there).
 */
void websocket_client_set_readings(websocket_client_t* client, bool enable, uint16_t interval_ms);

// True while at least one client is subscribed to readings, no readings frame is still queued and
// free heap is at or above WS_READINGS_MIN_FREE_HEAP. Call once per control sample from the main
// loop: a sample it turns down while someone is subscribed is counted (websocket_readings_skipped).
bool websocket_readings_wanted(void);

// Control samples for which no readings frame was built or queued although a client was
// subscribed (heap below the floor, or the previous frame still waiting), since power-on.
uint32_t websocket_readings_skipped(void);

// True if a knob_light event may be queued now: none waits for the server yet, and a place is left
// for another event after it. Otherwise ask again later: the colour then current is sent. The main
// loop; two plain reads.
bool websocket_knob_light_wanted(void);

// WebSocket connections open now (plain HTTP sessions are not counted), and how many of them are
// subscribed to readings. Call on the httpd task.
int websocket_client_count(void);
int websocket_readings_subscriber_count(void);

// Sessions open now, WebSocket or plain HTTP. Any task: it only reads a counter the httpd task
// keeps, never the client list.
int websocket_session_count(void);

/**
 * Append one object per WebSocket connection to `array`, `self` marked "you": true. Call on the
 * httpd task (command handlers run there): the client list is only ever touched on it.
 * @return false if memory ran out; `array` may then hold some of the entries.
 */
bool websocket_add_client_list(cJSON* array, const websocket_client_t* self);

// Add an error message and a stable machine-readable code to a command response.
void websocket_add_error(cJSON* response, const char* message, const char* code);

// Server lifecycle hooks (called by http_server) so broadcasts are only queued on a running server.
void websocket_server_started(httpd_handle_t server);
void websocket_server_stopping(void);

/**
 * Before a restart: send every WebSocket client a close frame (1012, the server restarts) and
 * close its session, on the httpd task. Not on the httpd task itself. Waits at most timeout_ms for
 * that to be done; true if it was (or no server runs).
 */
bool websocket_close_all(uint32_t timeout_ms);
esp_err_t websocket_open_fd(httpd_handle_t hd, int sockfd);
void websocket_close_fd(httpd_handle_t hd, int sockfd);

/**
 * For a message that will not be parsed (no memory for it, or no place to wait): whether it is valid
 * and has a "stop" at its top level, which the caller then makes. No memory, no lock, any task.
 */
bool websocket_has_stop(const char* payload, size_t len);

/**
 * Handle one inbound text message as a WebSocket text frame is handled (nesting, value and command
 * limits, parse errors, every command run under the API lock, which both transports take).
 *
 * payload is zero-terminated after len bytes. With take_payload it is a block from malloc(), freed
 * here as soon as it is parsed: never use it after the call.
 *
 * Returns the reply to send as a block of `room` free bytes and then the text (free() the block), or
 * NULL: *no_memory true if there should have been a reply but no memory to make it, false if there is
 * nothing to send.
 */
char* websocket_process_text(
    char* payload, size_t len, bool take_payload, websocket_client_t* client, size_t room,
    bool* no_memory
);

typedef enum {
    WS_JOB_QUEUED = 0,
    WS_JOB_BUSY,      // the server runs, its work queue is full: try again shortly
    WS_JOB_NO_SERVER, // no web server
} ws_job_result_t;

/**
 * Run fn(arg) on the web server's task, if the server runs and its work queue has room (counted
 * with the broadcasts). The job must call websocket_job_done() when it ends.
 */
ws_job_result_t websocket_queue_job(void (*fn)(void*), void* arg);
void websocket_job_done(void);

void websocket_register_command(const websocket_command_t* command);
void websocket_run_command(const char* command, cJSON* data, cJSON* response,
                           websocket_client_t* client);
void websocket_run_commands(cJSON* commands, cJSON* response, websocket_client_t* client);

/**
 * Queue a message for every client subscribed to one of broadcast_flags. Any task; never waits for
 * the network, the web server's task sends it.
 */
esp_err_t websocket_broadcast(cJSON* root, int broadcast_flags);

/**
 * The same for a message that `write` puts down as text (json_text_build), without a cJSON tree.
 * Nothing is written while nobody is connected.
 */
esp_err_t websocket_broadcast_text(
    void (*write)(json_text_t* text, void* arg), void* arg, int broadcast_flags
);
#ifdef __cplusplus
}
#endif

#endif
