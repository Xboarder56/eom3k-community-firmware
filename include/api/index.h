#ifndef __api_index_h
#define __api_index_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct websocket_client;

void api_register_fsutils(void);
void api_register_config(void);
void api_register_system(void);
void api_register_edging(void);
void api_register_state(void);
void api_register_plugins(void);
void api_register_serial(void);
void api_register_firmware(void);
void api_register_accessories(void);

void api_broadcast_events_init(void);

/**
 * A plugin install (pluginInstall) is under way: begun, and its last chunk less than 30 s ago.
 * Any task; a plain read of state the WebSocket task writes.
 */
bool api_plugin_install_active(void);

/**
 * The recording a client reads with logGet stays open between the pieces (api/fsutils.c). tick:
 * the main loop, on every pass; has it closed once nobody asks for more. client_gone: a session
 * has closed, on the web server's task.
 */
void api_fsutils_tick(void);
void api_fsutils_client_gone(void);

/**
 * Firmware updates from a web page (api/firmware.c). tick: the main loop, on every pass; it does
 * the device's part and blocks for as long as that takes. piece: a binary WebSocket frame, on the
 * web server's task; writes the reply's text. client_gone: a session has closed, same task.
 */
void api_firmware_tick(void);
void api_firmware_piece(
    const struct websocket_client* client, const uint8_t* frame, size_t len, char* reply, size_t reply_size
);
void api_firmware_client_gone(uint32_t client);
/** The address of the device's own page, by number ("http://192.168.1.20/"); "" without one. */
void api_firmware_own_address(char* out, size_t size);

/**
 * A setMotor 0 ended automatic or plugin control since the last call (then cleared). Read by the
 * main loop, which reports it as EVT_USER_STOP "remote"; the command itself dispatches nothing.
 */
bool api_edging_take_remote_stop(void);

static inline void api_register_all(void) {
    api_register_fsutils();
    api_register_config();
    api_register_system();
    api_register_edging();
    api_register_state();
    api_register_plugins();
    api_register_serial();
    api_register_firmware();
    api_register_accessories();
    api_broadcast_events_init();
}

#ifdef __cplusplus
}
#endif

#endif
