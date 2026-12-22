#include "util/ble_tx_retry.h"

ble_tx_outcome_t ble_tx_outcome(int rc) {
    if (rc == 0) return BLE_TX_SENT;
    return rc == BLE_TX_RC_ENOMEM || rc == BLE_TX_RC_EBUSY ? BLE_TX_RETRY : BLE_TX_FAILED;
}

int ble_tx_retry_ms(int tries) {
    return tries < BLE_TX_FAST_TRIES ? 50 : 200;
}
