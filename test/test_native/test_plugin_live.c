/**
 * Loading a plugin without a restart (src/util/plugin_live.c): the free-heap floor and the
 * request from the web server task to the main task.
 */
#include "../../src/util/plugin_live.c"

#include <unity.h>

void test_plugin_live_heap_floor(void) {
    // Reserve + twice the file + slack: covers the measured peaks (smart-lock 28713 -> 37412,
    // hw-api-smoke-test 13654 -> 30428, lovense-driver 1597 -> 3456 bytes).
    TEST_ASSERT_EQUAL_UINT32(20480 + 2 * 28713 + 4096, plugin_live_heap_needed(28713));
    TEST_ASSERT_TRUE(plugin_live_heap_needed(28713) >= 20480 + 37412);
    TEST_ASSERT_TRUE(plugin_live_heap_needed(13654) >= 20480 + 30428);
    TEST_ASSERT_TRUE(plugin_live_heap_needed(1597) >= 20480 + 3456);

    // 45 KB free, as with Wi-Fi, a client and a recording: sensitivity-per-denial (7922 bytes)
    // loads, hw-api-smoke-test and smart-lock wait for a restart.
    TEST_ASSERT_TRUE(plugin_live_heap_ok(45 * 1024, 30000, 7922));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(45 * 1024, 30000, 13654));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(45 * 1024, 30000, 28713));
    // Exactly at the floor loads; a byte under does not.
    TEST_ASSERT_TRUE(plugin_live_heap_ok(plugin_live_heap_needed(5000), 4096, 5000));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(plugin_live_heap_needed(5000) - 1, 4096, 5000));
    // Enough in all but no block for a part.
    TEST_ASSERT_FALSE(plugin_live_heap_ok(200000, 4095, 5000));
    // No wrap at absurd sizes.
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, plugin_live_heap_needed(UINT32_MAX));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(UINT32_MAX - 1, UINT32_MAX, UINT32_MAX));
}

void test_plugin_live_codes(void) {
    TEST_ASSERT_NULL(plugin_live_code(PLUGIN_LIVE_LOADED));
    TEST_ASSERT_EQUAL_STRING("low_memory", plugin_live_code(PLUGIN_LIVE_LOW_MEMORY));
    TEST_ASSERT_EQUAL_STRING("session_active", plugin_live_code(PLUGIN_LIVE_SESSION_ACTIVE));
    TEST_ASSERT_EQUAL_STRING("in_use", plugin_live_code(PLUGIN_LIVE_IN_USE));
    TEST_ASSERT_EQUAL_STRING("load_failed", plugin_live_code(PLUGIN_LIVE_LOAD_FAILED));
    TEST_ASSERT_EQUAL_STRING("busy", plugin_live_code(PLUGIN_LIVE_BUSY));
    TEST_ASSERT_EQUAL_STRING("updating", plugin_live_code(PLUGIN_LIVE_UPDATING));
    TEST_ASSERT_EQUAL_STRING("pending", plugin_live_code(PLUGIN_LIVE_PENDING));
    TEST_ASSERT_EQUAL_STRING("load_failed", plugin_live_code((plugin_live_result_t)99));
}

void test_plugin_live_box_normal_round(void) {
    plugin_live_box_t b = PLUGIN_LIVE_BOX_INIT;
    plugin_live_result_t r = PLUGIN_LIVE_BUSY;

    TEST_ASSERT_FALSE(plugin_live_busy(&b));
    TEST_ASSERT_FALSE(plugin_live_take(&b)); // nothing asked
    TEST_ASSERT_TRUE(plugin_live_post(&b));
    TEST_ASSERT_TRUE(plugin_live_busy(&b));
    TEST_ASSERT_FALSE(plugin_live_post(&b)); // a second install while one is loading
    TEST_ASSERT_FALSE(plugin_live_collect(&b, &r));
    TEST_ASSERT_TRUE(plugin_live_take(&b));
    TEST_ASSERT_FALSE(plugin_live_take(&b));
    TEST_ASSERT_FALSE(plugin_live_post(&b));
    TEST_ASSERT_FALSE(plugin_live_withdraw(&b)); // taken: the web server must wait
    TEST_ASSERT_TRUE(plugin_live_finish(&b, PLUGIN_LIVE_LOW_MEMORY));
    TEST_ASSERT_TRUE(plugin_live_busy(&b)); // until collected
    TEST_ASSERT_TRUE(plugin_live_collect(&b, &r));
    TEST_ASSERT_EQUAL(PLUGIN_LIVE_LOW_MEMORY, r);
    TEST_ASSERT_FALSE(plugin_live_busy(&b));
    TEST_ASSERT_FALSE(plugin_live_collect(&b, &r));
    TEST_ASSERT_TRUE(plugin_live_post(&b)); // and the next one may come
}

void test_plugin_live_box_withdrawn_before_taken(void) {
    plugin_live_box_t b = PLUGIN_LIVE_BOX_INIT;
    TEST_ASSERT_TRUE(plugin_live_post(&b));
    TEST_ASSERT_TRUE(plugin_live_withdraw(&b));
    TEST_ASSERT_FALSE(plugin_live_busy(&b));
    TEST_ASSERT_FALSE(plugin_live_take(&b)); // the main task never sees it
    TEST_ASSERT_FALSE(plugin_live_finish(&b, PLUGIN_LIVE_LOADED));
}

void test_plugin_live_box_abandoned_while_running(void) {
    plugin_live_box_t b = PLUGIN_LIVE_BOX_INIT;
    plugin_live_result_t r;
    TEST_ASSERT_TRUE(plugin_live_post(&b));
    TEST_ASSERT_TRUE(plugin_live_take(&b));
    plugin_live_abandon(&b);
    TEST_ASSERT_TRUE(plugin_live_busy(&b)); // still loading: files stay untouched
    TEST_ASSERT_FALSE(plugin_live_post(&b));
    TEST_ASSERT_FALSE(plugin_live_finish(&b, PLUGIN_LIVE_LOADED)); // nobody waits
    TEST_ASSERT_FALSE(plugin_live_busy(&b));
    TEST_ASSERT_FALSE(plugin_live_collect(&b, &r));
    // The next request is not marked abandoned.
    TEST_ASSERT_TRUE(plugin_live_post(&b));
    TEST_ASSERT_TRUE(plugin_live_take(&b));
    TEST_ASSERT_TRUE(plugin_live_finish(&b, PLUGIN_LIVE_LOADED));
    TEST_ASSERT_TRUE(plugin_live_collect(&b, &r));
    TEST_ASSERT_EQUAL(PLUGIN_LIVE_LOADED, r);
}

void test_plugin_live_box_abandon_after_finish_or_before_take(void) {
    plugin_live_box_t b = PLUGIN_LIVE_BOX_INIT;
    TEST_ASSERT_TRUE(plugin_live_post(&b));
    TEST_ASSERT_TRUE(plugin_live_take(&b));
    TEST_ASSERT_TRUE(plugin_live_finish(&b, PLUGIN_LIVE_LOADED));
    plugin_live_abandon(&b);
    TEST_ASSERT_FALSE(plugin_live_busy(&b));

    TEST_ASSERT_TRUE(plugin_live_post(&b));
    plugin_live_abandon(&b);
    TEST_ASSERT_FALSE(plugin_live_busy(&b));
    TEST_ASSERT_FALSE(plugin_live_take(&b));

    plugin_live_abandon(&b); // idle: nothing
    TEST_ASSERT_FALSE(plugin_live_busy(&b));
}
