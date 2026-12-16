#include "util/ble_tx_retry.h"

ble_tx_outcome_t ble_tx_outcome(int rc, int retries_done, int max_retries) {
    if (rc == 0) return BLE_TX_SENT;
    if (rc != BLE_TX_RC_ENOMEM && rc != BLE_TX_RC_EBUSY) return BLE_TX_FAILED;
    return retries_done < max_retries ? BLE_TX_RETRY : BLE_TX_GIVE_UP;
}
