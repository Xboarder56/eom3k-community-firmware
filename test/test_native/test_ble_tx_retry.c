/**
 * Retry decision for a plugin's Bluetooth write that NimBLE did not take (src/util/ble_tx_retry.c):
 * out of memory (6) and busy (15) are retried a bounded number of times, anything else (7 is "not
 * connected") is not; a retried frame goes back only if nothing newer was queued.
 */
#include "../../src/util/ble_tx_retry.c"

#include <unity.h>

void test_ble_tx_sent(void) {
    TEST_ASSERT_EQUAL(BLE_TX_SENT, ble_tx_outcome(0, 0, 5));
    TEST_ASSERT_EQUAL(BLE_TX_SENT, ble_tx_outcome(0, 5, 5));
}

void test_ble_tx_out_of_memory_and_busy_are_retried(void) {
    TEST_ASSERT_EQUAL(6, BLE_TX_RC_ENOMEM);
    TEST_ASSERT_EQUAL(15, BLE_TX_RC_EBUSY);
    for (int done = 0; done < 5; done++) {
        TEST_ASSERT_EQUAL(BLE_TX_RETRY, ble_tx_outcome(BLE_TX_RC_ENOMEM, done, 5));
        TEST_ASSERT_EQUAL(BLE_TX_RETRY, ble_tx_outcome(BLE_TX_RC_EBUSY, done, 5));
    }
}

void test_ble_tx_retries_are_bounded(void) {
    TEST_ASSERT_EQUAL(BLE_TX_GIVE_UP, ble_tx_outcome(BLE_TX_RC_ENOMEM, 5, 5));
    TEST_ASSERT_EQUAL(BLE_TX_GIVE_UP, ble_tx_outcome(BLE_TX_RC_EBUSY, 6, 5));
    TEST_ASSERT_EQUAL(BLE_TX_GIVE_UP, ble_tx_outcome(BLE_TX_RC_EBUSY, 0, 0));
}

void test_ble_tx_not_connected_and_other_errors_are_not_retried(void) {
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(7, 0, 5)); // BLE_HS_ENOTCONN, tested before
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(3, 0, 5)); // BLE_HS_EINVAL
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(-1, 0, 5));
    TEST_ASSERT_EQUAL(BLE_TX_FAILED, ble_tx_outcome(0x100 + 15, 0, 5)); // an ATT error, not EBUSY
}

void test_ble_tx_newer_frame_wins_over_a_retry(void) {
    TEST_ASSERT_TRUE(ble_tx_requeue(0));
    TEST_ASSERT_FALSE(ble_tx_requeue(1));
    TEST_ASSERT_FALSE(ble_tx_requeue(20));
}
