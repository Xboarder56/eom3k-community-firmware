/**
 * Texts on the screen (src/util/utf8.c).
 */
#include "../../src/util/utf8.c"

#include <unity.h>

void test_utf8_can_show_western_letters_only(void) {
    TEST_ASSERT_TRUE(utf8_can_show(""));
    TEST_ASSERT_TRUE(utf8_can_show("STOP"));
    TEST_ASSERT_TRUE(utf8_can_show("ARR\u00caT, D\u00e9tection, Stra\u00dfe, \u00bfEspa\u00f1ol?"));
    TEST_ASSERT_TRUE(utf8_can_show("\u00ff"));
    TEST_ASSERT_FALSE(utf8_can_show("\u0141"));
    TEST_ASSERT_FALSE(utf8_can_show("\u0421\u0422\u041e\u041f"));
    TEST_ASSERT_FALSE(utf8_can_show("\u30b9\u30c8\u30c3\u30d7"));
    TEST_ASSERT_FALSE(utf8_can_show("OK \u2013 OK"));
}

void test_utf8_offset_keeps_letters_whole(void) {
    const char* text = "D\u00e9t\u00e9!"; // 7 bytes, 5 characters
    static const size_t at[] = { 0, 1, 3, 4, 6, 7, 7, 7 };
    TEST_ASSERT_EQUAL_size_t(5, utf8_length(text));
    for (size_t i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
        TEST_ASSERT_EQUAL_size_t(at[i], utf8_offset(text, i));
    }
    TEST_ASSERT_EQUAL_size_t(0, utf8_offset("", 3));
}
