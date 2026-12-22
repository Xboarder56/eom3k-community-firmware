/**
 * The cap of a plugin's delay() (include/util/plugin_delay.h).
 */
#include "util/plugin_delay.h"

#include <limits.h>
#include <unity.h>

void test_plugin_delay(void) {
    TEST_ASSERT_EQUAL_INT(0, plugin_delay_ms(0));
    TEST_ASSERT_EQUAL_INT(20, plugin_delay_ms(20));
    TEST_ASSERT_EQUAL_INT(PLUGIN_DELAY_MAX_MS, plugin_delay_ms(PLUGIN_DELAY_MAX_MS));
    TEST_ASSERT_EQUAL_INT(PLUGIN_DELAY_MAX_MS, plugin_delay_ms(PLUGIN_DELAY_MAX_MS + 1));
    TEST_ASSERT_EQUAL_INT(PLUGIN_DELAY_MAX_MS, plugin_delay_ms(INT_MAX));
    TEST_ASSERT_EQUAL_INT(0, plugin_delay_ms(-1));
    TEST_ASSERT_EQUAL_INT(0, plugin_delay_ms(INT_MIN));
}
