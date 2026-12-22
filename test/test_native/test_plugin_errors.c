/**
 * When a failing plugin loses the motor (include/util/plugin_errors.h).
 */
#include "util/plugin_errors.h"

#include <unity.h>

// Errors every `every` ms for `ms`; the time of the one that ends it, or -1.
static long errors(plugin_errors_t* e, uint32_t from, uint32_t every, uint32_t ms) {
    for (uint32_t t = 0; t <= ms; t += every) {
        if (plugin_errors_add(e, from + t)) return (long)t;
    }
    return -1;
}

void test_plugin_errors(void) {
    plugin_errors_t e = { 0 };
    // On every tick: after 5 s, and again after another 5 s (it took the motor again).
    TEST_ASSERT_EQUAL_INT(5000, errors(&e, 1000, 20, 20000));
    TEST_ASSERT_EQUAL_INT(5000, errors(&e, 6020, 20, 20000));
    // One error, then one long after; errors every 1.5 s: never.
    e = (plugin_errors_t){ 0 };
    TEST_ASSERT_FALSE(plugin_errors_add(&e, 1000));
    TEST_ASSERT_FALSE(plugin_errors_add(&e, 61000));
    TEST_ASSERT_EQUAL_INT(-1, errors(&e, 70000, 1500, 600000));
    // It fails on every tick but goes on setting the speed.
    e = (plugin_errors_t){ 0 };
    for (uint32_t t = 0; t < 60000; t += 20) {
        TEST_ASSERT_FALSE(plugin_errors_add(&e, t));
        if (t % 4000 == 0) plugin_errors_clear(&e);
    }
    // Across the wrap of the 32-bit clock.
    e = (plugin_errors_t){ 0 };
    TEST_ASSERT_EQUAL_INT(5000, errors(&e, UINT32_MAX - 2000, 20, 20000));
}
