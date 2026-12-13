/**
 * The control lock's owner (src/util/control_lock_state.c): turning a plugin off releases the
 * lock only if that plugin was the last to engage it.
 */
#include "../../src/util/control_lock_state.c"

#include <unity.h>

void test_control_lock_owner_turned_off_unlocks(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "smart-lock: Session", "smart-lock");
    TEST_ASSERT_TRUE(s.locked);
    TEST_ASSERT_EQUAL_STRING("smart-lock: Session", s.reason);
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, "smart-lock"));
    TEST_ASSERT_FALSE(s.locked);
    TEST_ASSERT_EQUAL_STRING("", s.reason);
    // Once is enough: nothing left to release.
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "smart-lock"));
}

void test_control_lock_other_plugin_turned_off_keeps_lock(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "a: x", "plugin-a");
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-b"));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin"));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "Plugin-A"));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, ""));
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, NULL));
    TEST_ASSERT_TRUE(s.locked);
    // The last engager wins.
    control_lock_state_engage(&s, "b: y", "plugin-b");
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, "plugin-b"));
    TEST_ASSERT_FALSE(s.locked);
}

void test_control_lock_without_owner_never_released_by_owner(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "plugin-a: x", "plugin-a");
    // setLock after the plugin: the lock is no longer the plugin's.
    control_lock_state_engage(&s, "Remote lock", NULL);
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
    control_lock_state_engage(&s, "Remote lock", "");
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
}

void test_control_lock_escape_clears_owner(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    control_lock_state_engage(&s, "plugin-a: x", "plugin-a");
    // BACK+OK held (and unlock_controls, setLock false): control_lock_release.
    TEST_ASSERT_TRUE(control_lock_state_release(&s));
    TEST_ASSERT_FALSE(s.locked);
    TEST_ASSERT_EQUAL_STRING("", s.owner);
    TEST_ASSERT_FALSE(control_lock_state_release(&s));
    // Locked again by setLock: turning plugin-a off now leaves it.
    control_lock_state_engage(&s, "Remote lock", NULL);
    TEST_ASSERT_FALSE(control_lock_state_release_if_owner(&s, "plugin-a"));
    TEST_ASSERT_TRUE(s.locked);
}

void test_control_lock_long_names_compare_cut(void) {
    control_lock_state_t s;
    control_lock_state_init(&s);
    // 40 bytes: kept as 32, and compared as 32 on the other side too.
    const char* name = "a-plugin-with-a-rather-long-name-0123456";
    control_lock_state_engage(&s, "r", name);
    TEST_ASSERT_EQUAL_size_t(CONTROL_LOCK_OWNER_MAX - 1, strlen(s.owner));
    TEST_ASSERT_TRUE(control_lock_state_release_if_owner(&s, name));
    TEST_ASSERT_FALSE(s.locked);
}
