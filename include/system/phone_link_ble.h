#ifndef __system__phone_link_ble_h
#define __system__phone_link_ble_h

/**
 * Phone Link's side of the Bluetooth stack, for bluetooth_manager.c only (the menus use
 * system/phone_link.h, which has no NimBLE in it).
 */

#include "host/ble_hs.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * After nimble_port_init(), before the host task starts: registers the GAP, GATT and Phone Link
 * services (inert while phone_link_on is off: no advertising, every access refused) and the
 * timer and events Phone Link runs on.
 */
int phone_link_stack_init(void);

/** Host task, at sync: advertising starts if Phone Link is on. */
void phone_link_on_sync(void);

/** The host task has stopped (nimble_port_stop): nothing more is posted; frees timer and events. */
void phone_link_stack_stopped(void);

/** The phone's connection, or BLE_HS_CONN_HANDLE_NONE. */
uint16_t phone_link_conn_handle(void);

/** An identity on the phone list only (the store guard, doc/BLE.md 13.2 rule 8). Any task. */
bool phone_link_is_listed_addr(const ble_addr_t* id);

/** An identity on the phone list, or the phone waiting for its click (bond store policy). */
bool phone_link_is_phone_addr(const ble_addr_t* id);

/**
 * Links are about to end, or Bluetooth to stop: stop advertising and start it again no sooner
 * than 10 s from now, so no phone connects meanwhile. Any task.
 */
void phone_link_hold_advertising(void);

/** A toy's link became encrypted: trim the toy bonds once it has stored its keys (13.5). */
void phone_link_toy_encrypted(void);

/**
 * Trim the toy bonds to keep (13.5) on the host task, the only task that changes the store besides
 * NimBLE itself. Any task; does nothing while Bluetooth is off.
 */
void phone_link_request_toy_trim(size_t keep);

#ifdef __cplusplus
}
#endif

#endif
