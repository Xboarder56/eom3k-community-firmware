#ifndef __util__ble_tx_retry_h
#define __util__ble_tx_retry_h

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What to do with a plugin's Bluetooth write that NimBLE did not take (plugin_driver.c). No
 * dependencies, so the native tests build this file as it is.
 *
 * NimBLE's return codes (host/ble_hs.h); plugin_driver.c asserts at build time that they match.
 * Out of memory (no free GATT procedure or buffer) and busy pass; the frame stays in the queue
 * (util/ble_tx_queue.h) and is tried again after a pause. Anything else (7 is "not connected")
 * will not pass by waiting, and the frame is dropped at once.
 */
#define BLE_TX_RC_ENOMEM 6
#define BLE_TX_RC_EBUSY 15

typedef enum {
    BLE_TX_SENT,   // rc 0
    BLE_TX_RETRY,  // a passing condition: try the frame again after ble_tx_retry_ms()
    BLE_TX_FAILED, // will not pass by retrying: drop the frame
} ble_tx_outcome_t;

/** @param rc what the NimBLE write call returned */
ble_tx_outcome_t ble_tx_outcome(int rc);

/**
 * The frame is the newest of its kind, so the toy should have it however long NimBLE takes: a stop
 * that is given up leaves the toy running. It is therefore tried for as long as the toy is
 * connected, only more slowly after the first BLE_TX_FAST_TRIES.
 *
 * From then on ble_tx_busy() is 0, although the frame still waits: a plugin that streams, and
 * writes its next frame when the last one is out, would otherwise stand still, and the toy would
 * get that old frame first when NimBLE is well again. So it writes on, and replaces the old one.
 */
#define BLE_TX_FAST_TRIES 5

/** Pause before the next try, ms. @param tries times NimBLE has not taken the frame, 1 or more */
int ble_tx_retry_ms(int tries);

#ifdef __cplusplus
}
#endif

#endif
