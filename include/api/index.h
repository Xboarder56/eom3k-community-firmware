#ifndef __api_index_h
#define __api_index_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

void api_register_fsutils(void);
void api_register_config(void);
void api_register_system(void);
void api_register_edging(void);
void api_register_state(void);
void api_register_plugins(void);
void api_register_serial(void);

void api_broadcast_events_init(void);

/**
 * A plugin install (pluginInstall) is under way: begun, and its last chunk less than 30 s ago.
 * Any task; a plain read of state the WebSocket task writes.
 */
bool api_plugin_install_active(void);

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
    api_broadcast_events_init();
}

#ifdef __cplusplus
}
#endif

#endif
