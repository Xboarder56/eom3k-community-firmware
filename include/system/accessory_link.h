#ifndef __system__accessory_link_h
#define __system__accessory_link_h

#ifdef __cplusplus
extern "C" {
#endif

#include "bluetooth_manager.h"
#include "maus_bus.h"
#include "util/accessory_remote.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Searching for accessories and connecting them, for both who can ask: the device's menus
 * (menus/bluetooth_scan_menu.c, menus/accessory_port_menu.c) and the WebSocket (api/accessories.c).
 *
 * Connecting a toy (up to about 30 s, and up to 15 s for a plugin's HTTPS request before it) and
 * searching the accessory port (up to about 6 s) block the main task, which runs the control step.
 * While they do, nothing can start the motor (orgasm_control_hold_starts); a stop works as always, on
 * the web server's task. For a client neither starts while a session runs: the menus stop it instead,
 * as somebody is at the device.
 *
 * There is one Bluetooth search. One in the device's menu takes the place of a client's; a client's
 * waits for the menu's to end (`busy`).
 */

/* ---- For the menus. Main task. ---- */

/** A peer for one attempt to connect, NULL without memory. accessory_link_pair() takes it over. */
peer_t* accessory_link_peer(const ble_addr_t* address, const char* name);
/**
 * Connects `peer` and gives it to the driver plugin that knows it. Blocks. Stop what runs first
 * (menu_stop_before_wait). `*error`: NimBLE's error for ACCESSORY_FAILED, 0 if there is none to show.
 */
accessory_code_t accessory_link_pair(peer_t* peer, int* error);
/** The message on the screen for how it ended. */
void accessory_link_pair_toast(accessory_code_t result, int error);

void accessory_link_menu_search(bluetooth_manager_scan_callback_t on_result, void* arg);
/** Also when the menu closes: a client's search goes on. */
void accessory_link_menu_search_stop(void);

/** Forgets what the last search of the port found, whoever's it was: the menu begins a new one. */
void accessory_link_port_menu_begin(void);
/** Searches the port. Blocks. Stop what runs first. */
void accessory_link_port_search(maus_bus_scan_callback_t on_result, void* arg);
/** The menu closes: what it found is forgotten, what a client found is not. */
void accessory_link_port_menu_close(void);
/** Takes the device at `address`, found by the last search, into use. */
maus_bus_err_t accessory_link_port_connect(maus_bus_address_t address);

/* ---- For clients. The web server's task; none of these waits. ---- */

accessory_code_t accessory_link_search(bool wired);
/** Ends a client's Bluetooth search. */
void accessory_link_search_stop(void);
accessory_code_t accessory_link_connect(bool wired, const char* address);
/** How it stands; `found` in it is not to be followed (accessory_link_found). */
void accessory_link_status(bool wired, accessory_remote_t* out);
/** The i-th device found. False: there is none. */
bool accessory_link_found(bool wired, size_t i, accessory_found_t* out);

/**
 * The i-th registered wired accessory and whether it answered when the main task last asked it. False:
 * there is none.
 */
bool accessory_link_registered(size_t i, accessory_found_t* out, bool* answers);
/** Has the main task ask them again soon: not during a session, and every 2 s at most. */
void accessory_link_check(void);

/** Any task. The main task is held up by a connection or a search, or will be at its next pass. */
bool accessory_link_waits(void);
/** What a command answers then (`busy`), if it needs the main task. */
#define ACCESSORY_LINK_WAITS_TEXT \
    "The device is connecting or searching for an accessory: try again shortly"

/** Main task, on every pass: does what was asked for, and blocks for as long as that takes. */
void accessory_link_poll(void);

#ifdef __cplusplus
}
#endif

#endif
