/**
 * What a plugin is called in lists (include/util/plugin_title.h): never "<untitled>".
 */
#include "../../include/util/plugin_title.h"

#include <unity.h>

void test_plugin_title(void) {
    TEST_ASSERT_EQUAL_STRING("Smart Lock", plugin_title("Smart Lock", "smart-lock"));
    TEST_ASSERT_EQUAL_STRING("smart-lock", plugin_title("<untitled>", "smart-lock"));
    TEST_ASSERT_EQUAL_STRING("smart-lock", plugin_title("", "smart-lock"));
    TEST_ASSERT_EQUAL_STRING("smart-lock", plugin_title(NULL, "smart-lock"));
    TEST_ASSERT_EQUAL_STRING("", plugin_title(NULL, NULL));
}
