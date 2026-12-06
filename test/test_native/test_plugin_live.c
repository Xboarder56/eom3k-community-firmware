/**
 * Loading a plugin without a restart (src/util/plugin_live.c): the free-heap floor and the
 * request from the web server task to the main task.
 */
#include "../../src/util/plugin_live.c"

#include <unity.h>

void test_plugin_live_heap_floor(void) {
    // The eleven plugins of eom-plugins: file size, largest part (util/plugin_parts.c), and the
    // load's peak measured on the host with the device's heap model (load arena on).
    static const uint32_t measured[][3] = {
        { 17866, 6030, 33220 }, { 2377, 552, 4620 },  { 5980, 1532, 9352 },
        { 2702, 871, 5592 },    { 1597, 335, 3456 },  { 1722, 519, 4072 },
        { 13654, 9240, 30428 }, { 8528, 4361, 16612 }, { 7922, 2534, 12092 },
        { 28713, 6716, 37412 }, { 712, 362, 2560 },
    };
    for (size_t i = 0; i < sizeof measured / sizeof measured[0]; i++) {
        uint32_t counted = plugin_live_heap_needed(measured[i][0], measured[i][1]) - 12288;
        // Every peak counted with at least 10 % to spare, the reserve on top.
        TEST_ASSERT_TRUE_MESSAGE((uint64_t)counted * 10 >= (uint64_t)measured[i][2] * 11, "peak");
    }
    TEST_ASSERT_EQUAL_UINT32(12288 + 17866 + 3 * 6030 + 2048, plugin_live_heap_needed(17866, 6030));
    // Not walked (part 0): counted as read whole, four times the file.
    TEST_ASSERT_EQUAL_UINT32(12288 + 4 * 5000 + 2048, plugin_live_heap_needed(5000, 0));

    // 45 KB free, as with Wi-Fi, a client and a recording (owner: about 20 KB should load, with
    // 12 KB or more left at the peak). Shapes of real plugins scaled: smart-lock's (part 23 % of
    // the file) loads at 18 KB, coyote-driver's (34 %) at 15 KB, hw-api-smoke-test's (68 %) at
    // 10 KB; larger waits for the restart.
    const uint32_t free45 = 45 * 1024;
    TEST_ASSERT_TRUE(plugin_live_heap_ok(free45, 30000, 18432, 18432 * 6716 / 28713));
    TEST_ASSERT_TRUE(plugin_live_heap_ok(free45, 30000, 15360, 15360 * 6030 / 17866));
    TEST_ASSERT_TRUE(plugin_live_heap_ok(free45, 30000, 10240, 10240 * 9240 / 13654));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(free45, 30000, 20480, 20480 * 6030 / 17866));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(free45, 30000, 28713, 6716));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(free45, 30000, 13654, 9240));
    TEST_ASSERT_TRUE(plugin_live_heap_ok(free45, 30000, 7922, 2534));
    // Exactly at the floor loads; a byte under does not.
    TEST_ASSERT_TRUE(plugin_live_heap_ok(plugin_live_heap_needed(5000, 1000), 4096, 5000, 1000));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(plugin_live_heap_needed(5000, 1000) - 1, 4096, 5000, 1000));
    // The largest block: 4 KB at least, or the part (or, read whole, the file) and a little.
    TEST_ASSERT_FALSE(plugin_live_heap_ok(200000, 4095, 5000, 1000));
    TEST_ASSERT_TRUE(plugin_live_heap_ok(200000, 9304, 20000, 9240));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(200000, 9303, 20000, 9240));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(200000, 20063, 20000, 0));
    TEST_ASSERT_TRUE(plugin_live_heap_ok(200000, 20064, 20000, 0));
    // No wrap at absurd sizes.
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, plugin_live_heap_needed(UINT32_MAX, 0));
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, plugin_live_heap_needed(UINT32_MAX, UINT32_MAX));
    TEST_ASSERT_FALSE(plugin_live_heap_ok(UINT32_MAX - 1, UINT32_MAX, UINT32_MAX, 1));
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
