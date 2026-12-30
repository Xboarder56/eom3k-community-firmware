/**
 * Which Bluetooth names a driver plugin takes (src/util/ble_name_match.c): ble_name with one name or
 * several, and ble_name_prefix.
 */
#include "../../src/util/ble_name_match.c"

#include <unity.h>

void test_ble_name_match_one_name_or_a_prefix(void) {
    TEST_ASSERT_TRUE(ble_name_match("The Handy", "The Handy", NULL));
    TEST_ASSERT_FALSE(ble_name_match("The Han", "The Handy", NULL));
    TEST_ASSERT_FALSE(ble_name_match("The Handy 2", "The Handy", NULL));
    TEST_ASSERT_FALSE(ble_name_match("the handy", "The Handy", NULL));
    TEST_ASSERT_TRUE(ble_name_match("LVS-Hush", NULL, "LVS-"));
    TEST_ASSERT_TRUE(ble_name_match("LVS-", NULL, "LVS-"));
    TEST_ASSERT_FALSE(ble_name_match("LVS", NULL, "LVS-"));
    TEST_ASSERT_FALSE(ble_name_match("My LVS-Hush", NULL, "LVS-"));
    // Either is enough.
    TEST_ASSERT_TRUE(ble_name_match("Mercury", "Mercury", "LVS-"));
    TEST_ASSERT_TRUE(ble_name_match("LVS-Domi", "Mercury", "LVS-"));
    TEST_ASSERT_FALSE(ble_name_match("Lamp", "Mercury", "LVS-"));
    // A plugin that names neither takes nothing.
    TEST_ASSERT_FALSE(ble_name_match("Lamp", NULL, NULL));
    TEST_ASSERT_FALSE(ble_name_match(NULL, "Lamp", "L"));
}

void test_ble_name_match_several_names(void) {
    static const char* const names = "Nova|Nova 2|Wand|4 Plus";
    TEST_ASSERT_TRUE(ble_name_match("Nova", names, NULL)); // first
    TEST_ASSERT_TRUE(ble_name_match("Nova 2", names, NULL));
    TEST_ASSERT_TRUE(ble_name_match("Wand", names, NULL));
    TEST_ASSERT_TRUE(ble_name_match("4 Plus", names, NULL)); // last
    static const char* const others[] = { "Nov", "Nova 3", "Nova 22", "nova", "Wan", "4", "4 Plus 2", "Plus",
                                          "Nova|Nova 2", "Nova|Nova 2|Wand|4 Plus", "|", "" };
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(ble_name_match(others[i], names, NULL), others[i]);
    }
    TEST_ASSERT_TRUE(ble_name_match("LVS-Hush", names, "LVS-"));
}

void test_ble_name_match_spaces_count_and_empty_parts_do_not(void) {
    TEST_ASSERT_TRUE(ble_name_match(" Wand ", "Nova| Wand |Sync", NULL));
    TEST_ASSERT_FALSE(ble_name_match("Wand", "Nova| Wand |Sync", NULL));
    static const char* const gaps[] = { "", "|", "||", "|Wand", "Wand|", "Nova||Wand" };
    for (size_t i = 0; i < sizeof(gaps) / sizeof(gaps[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(ble_name_match("", gaps[i], NULL), gaps[i]);
        TEST_ASSERT_FALSE_MESSAGE(ble_name_match("Lamp", gaps[i], NULL), gaps[i]);
        TEST_ASSERT_EQUAL_MESSAGE(i >= 3, ble_name_match("Wand", gaps[i], NULL), gaps[i]);
    }
    // Nor does an empty prefix; the names beside it still count.
    TEST_ASSERT_FALSE(ble_name_match("Lamp", NULL, ""));
    TEST_ASSERT_FALSE(ble_name_match("", "", ""));
    TEST_ASSERT_FALSE(ble_name_match("Lamp", "Wand", ""));
    TEST_ASSERT_TRUE(ble_name_match("Wand", "Wand", ""));
    // The prefix is one, with its '|'.
    TEST_ASSERT_FALSE(ble_name_match("Nova", NULL, "Nova|Wand"));
    TEST_ASSERT_TRUE(ble_name_match("Nova|Wand 2", NULL, "Nova|Wand"));
}
