#ifndef __system__phone_link_h
#define __system__phone_link_h

#ifdef __cplusplus
extern "C" {
#endif

#include "cJSON.h"
#include "util/json_text.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Phone Link: phone control over Bluetooth LE (doc/BLE.md, protocol 1.0).
 *
 * The menus, the API and the main loop use this header only; it has nothing of the Bluetooth
 * stack in it. The stack side (GATT service, GAP events, advertising, frames) runs on the NimBLE
 * host task, in system/phone_link.c.
 */

struct websocket_client;

/** Boot, before Bluetooth starts: reads the phone list. */
void phone_link_init(void);

/** The setting or Bluetooth changed: start or stop advertising, end a phone's link. Any task. */
void phone_link_apply(void);

/** Advertising or a phone connected (getState phoneLink.running). */
bool phone_link_running(void);

/** A phone is connected and allowed (link state 0). */
bool phone_link_connected(void);

/** A phone has a link, allowed or not yet. Any task. */
bool phone_link_linked(void);

/** "The phone drives" (doc/BLE.md section 10). */
bool phone_link_drives(void);

/** Phones on the list, 0 to 2. */
int phone_link_paired_count(void);

/** Whether phone `index` (0 or 1, in pairing order) is the one connected now. */
bool phone_link_paired_connected(int index);

/** What phone `index` is called: its own name, else what its page said (phoneName), "" without one. */
void phone_link_paired_name(int index, char* name, size_t size);

/** Forget phone `index` (list, bond, link), or every phone (-1). Main task. */
bool phone_link_forget(int index);

/* ---- Pair a Phone ---- */

typedef enum {
    PHONE_PAIR_STARTED = 0,
    PHONE_PAIR_OFF,          // Bluetooth or Phone Link is off
    PHONE_PAIR_LIST_FULL,    // two phones are paired
    PHONE_PAIR_PHONE_CONNECTED,
    PHONE_PAIR_NO_LINK,      // every Bluetooth link is in use
} phone_pair_start_t;

typedef enum {
    PHONE_PAIR_WAITING = 0, // window open, no phone yet
    PHONE_PAIR_ASK,         // a phone waits for the knob ("Allow this phone?")
    PHONE_PAIR_DONE,        // "Phone paired."
    PHONE_PAIR_REFUSED,     // refused with BACK or after 30 s
    PHONE_PAIR_FAILED,      // the pairing failed or the phone left
    PHONE_PAIR_ALREADY,     // a phone on the list tried to pair again
    PHONE_PAIR_TIMEOUT,     // the 60 s window closed
} phone_pair_state_t;

/** Opens the 60 s window. Main task (the Pair a Phone page). */
phone_pair_start_t phone_link_pair_begin(void);

/** Closes the window (page closed); a phone still waiting is refused. Main task. */
void phone_link_pair_end(void);

/**
 * The window's state, the seconds left of the window or of the prompt, and with PHONE_PAIR_ASK the
 * number of the question: another phone that asks has another number.
 */
phone_pair_state_t phone_link_pair_state(int* seconds_left, uint32_t* question);

/**
 * The knob (true) or BACK (false) on "Allow this phone?", for the question of that number: an answer
 * to one that is gone does nothing. Main task.
 */
void phone_link_pair_answer(bool allow, uint32_t question);

/* ---- Main loop and inputs ---- */

/** Once per main loop pass: Live readings, the lock release after link loss, the status icon. */
void phone_link_main_tick(void);

/** setMotor or setMode from a client; ends or starts "the phone drives" (doc/BLE.md 10). */
void phone_link_motor_command(const struct websocket_client* client, int speed);
void phone_link_mode_command(const struct websocket_client* client, bool manual);

/**
 * A command from the phone that was running when a Stop characteristic write came (or that
 * arrived before one): setMotor and setMode refuse to run ("stopped"; doc/BLE.md 8).
 */
bool phone_link_command_stopped(const struct websocket_client* client);

/**
 * phoneName: what the connected phone's page calls it, as phone_policy_name() left it ("": nothing).
 * Used in Paired Phones unless the phone's own name could be read. The main task stores it. False: not from a phone that is connected and on the list.
 */
bool phone_link_set_name(const struct websocket_client* client, const char* name);

/** setLock from a client: a lock taken over this link is released when the link is lost. */
void phone_link_lock_command(const struct websocket_client* client, bool locked);

/** The lock owner Phone Link uses (control_lock_engage_owned). */
extern const char* const PHONE_LINK_LOCK_OWNER;

/* ---- API ---- */

/** The Phone Link client while a phone is connected and allowed, else NULL. */
const struct websocket_client* phone_link_client(void);

/** A copy of a broadcast for the phone (events, readings at most 2 Hz, wifiStatus). Any task. */
void phone_link_broadcast(cJSON* root, int broadcast_flags);
/** The same for one written as text (websocket_broadcast_text). */
void phone_link_broadcast_text(
    void (*write)(json_text_t* text, void* arg), void* arg, int broadcast_flags
);

/**
 * Whether a knob_light event may go out now: not while other broadcasts wait for the phone. In
 * automatic mode the colour changes at every step, and would take the few places of events such as a
 * denial. Asked again at the next pass, so the latest colour follows. Main loop.
 */
bool phone_link_knob_light_wanted(void);

/** The phone is subscribed to JSON readings and one is due. Main loop. */
bool phone_link_readings_wanted(void);

/** The broadcast-dropped flag (Live bit 5) is cleared: getState over this link. */
void phone_link_state_read(const struct websocket_client* client);

/** getState "phoneLink"; info "ble" (only over Bluetooth). */
void phone_link_add_state(cJSON* response);
void phone_link_add_info(cJSON* response, const struct websocket_client* client);

/** The web server is stopping: a phone command queued on it moves to Phone Link's own task. */
void phone_link_server_stopping(void);

#ifdef __cplusplus
}
#endif

#endif
