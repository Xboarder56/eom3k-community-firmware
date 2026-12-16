/**
 * Pauses between Wi-Fi reconnection attempts (src/util/wifi_backoff.c): 5 s doubling to 60 s,
 * never shorter, never longer, for any number of attempts.
 */
#include "../../src/util/wifi_backoff.c"

#include <unity.h>

void test_wifi_backoff_starts_at_5_s_and_doubles(void) {
    TEST_ASSERT_EQUAL_UINT32(5000, wifi_backoff_delay_ms(0));
    TEST_ASSERT_EQUAL_UINT32(10000, wifi_backoff_delay_ms(1));
    TEST_ASSERT_EQUAL_UINT32(20000, wifi_backoff_delay_ms(2));
    TEST_ASSERT_EQUAL_UINT32(40000, wifi_backoff_delay_ms(3));
}

void test_wifi_backoff_stays_at_60_s(void) {
    TEST_ASSERT_EQUAL_UINT32(60000, wifi_backoff_delay_ms(4));
    TEST_ASSERT_EQUAL_UINT32(60000, wifi_backoff_delay_ms(5));
    TEST_ASSERT_EQUAL_UINT32(60000, wifi_backoff_delay_ms(31));
    TEST_ASSERT_EQUAL_UINT32(60000, wifi_backoff_delay_ms(32));
    TEST_ASSERT_EQUAL_UINT32(60000, wifi_backoff_delay_ms(UINT32_MAX));
}

void test_wifi_backoff_never_shrinks(void) {
    uint32_t last = 0;
    for (uint32_t step = 0; step < 100; step++) {
        uint32_t d = wifi_backoff_delay_ms(step);
        TEST_ASSERT_TRUE(d >= last);
        TEST_ASSERT_TRUE(d >= WIFI_BACKOFF_FIRST_MS && d <= WIFI_BACKOFF_MAX_MS);
        last = d;
    }
}
