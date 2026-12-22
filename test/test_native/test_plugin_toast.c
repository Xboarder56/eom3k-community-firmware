/**
 * How often a plugin's errors are shown (include/util/plugin_toast.h).
 */
#include "util/plugin_toast.h"

#include <stdio.h>
#include <unity.h>

void test_plugin_toast(void) {
    plugin_toast_t t = { 0 };
    int shown = 0;
    // An error on every tick for a minute, with another plugin's now and then.
    for (uint32_t ms = 0; ms < 60000; ms += 20) {
        if (plugin_toast_due(&t, "bad", 5000 + ms)) shown++;
        if (ms == 3000) TEST_ASSERT_TRUE(plugin_toast_due(&t, "other", 5000 + ms));
        if (ms == 3020) TEST_ASSERT_FALSE(plugin_toast_due(&t, "other", 5000 + ms));
    }
    TEST_ASSERT_EQUAL_INT(6, shown);

    // No name; and across the wrap of the 32-bit clock.
    t = (plugin_toast_t){ 0 };
    TEST_ASSERT_TRUE(plugin_toast_due(&t, NULL, UINT32_MAX - 1000));
    TEST_ASSERT_FALSE(plugin_toast_due(&t, NULL, 8000));
    TEST_ASSERT_TRUE(plugin_toast_due(&t, NULL, 9000));

    // Eight at once are all held back; a ninth takes the place of the one shown longest ago.
    t = (plugin_toast_t){ 0 };
    char name[] = "p0";
    for (int i = 0; i < 9; i++) {
        name[1] = (char)('0' + i);
        TEST_ASSERT_TRUE(plugin_toast_due(&t, name, 1000 + (uint32_t)i));
        TEST_ASSERT_FALSE(plugin_toast_due(&t, name, 1500));
    }
    TEST_ASSERT_FALSE(plugin_toast_due(&t, "p1", 1600));
    TEST_ASSERT_TRUE(plugin_toast_due(&t, "p0", 1600));
}
