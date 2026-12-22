/**
 * The Wi-Fi symbol in the status bar (src/util/wifi_level.c): four levels, the limits of 0.6.4.
 */
#include "../../src/util/wifi_level.c"

#include <unity.h>

void test_wifi_level_four_levels(void) {
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_DISCONNECTED, wifi_level(false, -40, WIFI_LEVEL_STRONG));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_DISCONNECTED, wifi_level(true, -1, WIFI_LEVEL_STRONG));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_STRONG, wifi_level(true, -40, 0));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_STRONG, wifi_level(true, -60, 0));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_WEAK, wifi_level(true, -61, 0));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_WEAK, wifi_level(true, -80, 0));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_POOR, wifi_level(true, -81, 0));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_POOR, wifi_level(true, -127, 0));
}

void test_wifi_level_does_not_flicker_at_a_limit(void) {
    int shown = WIFI_LEVEL_STRONG;
    for (int i = 0; i < 10; i++) {
        shown = wifi_level(true, i % 2 ? -60 : -63, shown);
        TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_STRONG, shown);
    }
    shown = wifi_level(true, -64, shown);
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_WEAK, shown);
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_WEAK, wifi_level(true, -61, shown));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_WEAK, wifi_level(true, -83, shown));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_POOR, wifi_level(true, -84, shown));
    TEST_ASSERT_EQUAL_INT(WIFI_LEVEL_POOR, wifi_level(true, -81, WIFI_LEVEL_POOR));
}
