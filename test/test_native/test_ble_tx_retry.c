/**
 * Retry decision for a plugin's Bluetooth write that NimBLE did not take (src/util/ble_tx_retry.c):
 * out of memory (6) and busy (15) are tried again, however often; anything else (7 is "not
 * connected") is not.
 */
#include "../../src/util/ble_tx_retry.c"

#include <unity.h>

void test_ble_tx_sent(void) {
    TEST_ASSERT_EQUAL(BLE_TX_SENT, ble_tx_outcome(0));
}

void test_ble_tx_out_of_memory_and_busy_are_retried(void) {
    TEST_ASSERT_EQUAL(6, BLE_TX_RC_ENOMEM);
    TEST_ASSERT_EQUAL(15, BLE_TX_RC_EBUSY);
    TEST_ASSERT_EQUAL(BLE_TX_RETRY, ble_tx_outcome(BLE_TX_RC_ENOMEM));
    TEST_ASSERT_EQUAL(BLE_TX_RETRY, ble_tx_outcome(BLE_TX_RC_EBUSY));
}

void test_ble_tx_retries_slow_down(void) {
    for (int tries = 1; tries < BLE_TX_FAST_TRIES; tries++) {
        TEST_ASSERT_EQUAL(50, ble_tx_retry_ms(tries));
    }
    TEST_ASSERT_EQUAL(200, ble_tx_retry_ms(BLE_TX_FAST_TRIES));
    TEST_ASSERT_EQUAL(200, ble_tx_retry_ms(255));
}

void test_ble_tx_not_connected_and_other_errors_are_not_retried(void) {
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(7)); // BLE_HS_ENOTCONN, tested before
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(3)); // BLE_HS_EINVAL
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(-1));
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(0x100 + 15)); // an ATT error, not EBUSY
}
