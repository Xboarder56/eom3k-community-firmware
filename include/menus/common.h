#ifndef __menus__common_h
#define __menus__common_h

#ifdef __cplusplus
extern "C" {
#endif

#include "ui/input.h"
#include "update_session.h"
#include <stdbool.h>

void on_config_save(int value, int final, UI_INPUT_ARG_TYPE arg);

// Before a menu action that holds up the main task (connecting to Wi-Fi, disconnecting or pairing a
// toy, scanning the accessory port, Check for Updates): the UI and the control loop stop meanwhile, so nothing would react to arousal, a denial
// could be missed and the knob is dead. Stops the motor, goes to manual mode and sends speed 0 to
// toys and wired accessories; returns once it has gone out (at most 1 s, only with a toy
// connected). What is turned or pressed from here on does nothing until the wait is over. Only for
// actions the user starts here or a client asks for, never for a reconnection.
void menu_stop_before_wait(void);

// The message to show during that wait (blocking): `text`, after "Motor stopped, now in manual." if
// menu_stop_before_wait() ended a session.
void menu_toast_wait(const char* text);

// Before stopping Bluetooth (Networking menu, Check for Updates): disconnects any connected
// accessories, showing "Disconnecting accessories..." meanwhile. Returns whether none is left. If
// one would not disconnect, it has shown a toast saying so; the caller must then leave Bluetooth
// on. Blocks the main task while waiting (up to 10 s), so the control loop does not run.
bool menu_disconnect_accessories(void);

// After bluetooth_manager_start() returned false: says why Bluetooth stayed off ("low memory" or
// "start failed"), as far as bluetooth_manager can tell.
void menu_toast_bluetooth_start_failed(void);

// Before an update from the Update menu, of the firmware or of plugins, or before Format SD Card:
// update_session_prepare() for `who`, `refuse` as there. True if it is prepared; otherwise it has said why not, except when
// `refuse` said no. update_session_end(who) when the menu closes, in either case.
bool menu_prepare_update(update_session_owner_t who, bool (*refuse)(void));

#ifdef __cplusplus
}
#endif

#endif
