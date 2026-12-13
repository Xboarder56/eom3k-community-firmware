/**
 * A plugin's settings over the WebSocket (src/util/plugin_config.c): the number range the device's
 * Plugin Settings menu and pluginConfigSet share, whole numbers, and what the control lock allows.
 */
#include "../../src/util/plugin_config.c"

#include <unity.h>

void test_plugin_config_int_range(void) {
    int lo, hi;
    plugin_config_int_range(true, 1, true, 25, 5, 5, &lo, &hi);
    TEST_ASSERT_EQUAL_INT(1, lo);
    TEST_ASSERT_EQUAL_INT(25, hi);
    // A default outside the declared range widens it (lovense-driver once: default 20, max 5).
    plugin_config_int_range(true, 0, true, 5, 20, 3, &lo, &hi);
    TEST_ASSERT_EQUAL_INT(0, lo);
    TEST_ASSERT_EQUAL_INT(20, hi);
    // So does a saved value outside it.
    plugin_config_int_range(true, 10, true, 600, 120, 2, &lo, &hi);
    TEST_ASSERT_EQUAL_INT(2, lo);
    TEST_ASSERT_EQUAL_INT(600, hi);
    // An undeclared end stays open.
    plugin_config_int_range(false, 0, false, 0, 0, 0, &lo, &hi);
    TEST_ASSERT_EQUAL_INT(INT_MIN, lo);
    TEST_ASSERT_EQUAL_INT(INT_MAX, hi);
}

void test_plugin_config_whole(void) {
    int v = -1;
    TEST_ASSERT_TRUE(plugin_config_whole(42.0, &v));
    TEST_ASSERT_EQUAL_INT(42, v);
    TEST_ASSERT_TRUE(plugin_config_whole(-7.0, &v));
    TEST_ASSERT_EQUAL_INT(-7, v);
    TEST_ASSERT_TRUE(plugin_config_whole((double)INT_MAX, &v));
    TEST_ASSERT_FALSE(plugin_config_whole(1.5, &v));
    TEST_ASSERT_FALSE(plugin_config_whole((double)INT_MAX + 1.0, &v));
    TEST_ASSERT_FALSE(plugin_config_whole((double)INT_MIN - 1.0, &v));
    TEST_ASSERT_FALSE(plugin_config_whole(0.0 / 0.0, &v));
    TEST_ASSERT_FALSE(plugin_config_whole(1e300, &v));
}

void test_plugin_config_lock(void) {
    // Turning the plugin off: yes. Turning it on, or any other change: no.
    TEST_ASSERT_TRUE(plugin_config_lock_allows("enabled", true, false, true));
    TEST_ASSERT_FALSE(plugin_config_lock_allows("enabled", true, true, true));
    TEST_ASSERT_FALSE(plugin_config_lock_allows("show_toasts", true, false, true));
    TEST_ASSERT_FALSE(plugin_config_lock_allows("Enabled", true, false, true));
    TEST_ASSERT_FALSE(plugin_config_lock_allows("enabled", false, false, true)); // an int "enabled"
    TEST_ASSERT_FALSE(plugin_config_lock_allows("lock_min", false, false, true));
    // A value repeated as it is changes nothing, whatever it is.
    TEST_ASSERT_TRUE(plugin_config_lock_allows("lock_min", false, false, false));
    TEST_ASSERT_TRUE(plugin_config_lock_allows("enabled", true, true, false));
}

void test_plugin_config_off_stops_motor(void) {
    // The plugin that has the motor, turned off: the motor stops.
    TEST_ASSERT_TRUE(plugin_config_off_stops_motor("smart-lock", true, false, "smart-lock"));
    // Another plugin has the motor, or none does: nothing else happens.
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", true, false, "post-orgasm-torture"));
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", true, false, ""));
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", true, false, NULL));
    // Not turned off: left on, turned on, or already off.
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", true, true, "smart-lock"));
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", false, true, "smart-lock"));
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", false, false, "smart-lock"));
    // The exact name.
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart-lock", true, false, "Smart-Lock"));
    TEST_ASSERT_FALSE(plugin_config_off_stops_motor("smart", true, false, "smart-lock"));
}
