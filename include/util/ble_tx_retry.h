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
 * Out of memory (no free GATT procedure or buffer) and busy pass; the frame is retried after a
 * short pause. Anything else (7 is "not connected") will not pass by waiting, and the frame is
 * dropped at once.
 */
#define BLE_TX_RC_ENOMEM 6
#define BLE_TX_RC_EBUSY 15

typedef enum {
    BLE_TX_SENT,    // rc 0
    BLE_TX_RETRY,   // a passing condition: the frame stays in the queue (util/ble_tx_queue.h)
    BLE_TX_GIVE_UP, // a passing condition, but the retries are used up: drop the frame
    BLE_TX_FAILED,  // will not pass by retrying: drop the frame
} ble_tx_outcome_t;

/**
 * @param rc           what the NimBLE write call returned
 * @param retries_done retries already made for this frame
 * @param max_retries  retries allowed per frame
 */
ble_tx_outcome_t ble_tx_outcome(int rc, int retries_done, int max_retries);

#ifdef __cplusplus
}
#endif

#endif
