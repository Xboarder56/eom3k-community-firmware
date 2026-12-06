/**
 * Plugin names cut for getState (src/util/name_cut.c): at most so many bytes, never inside a
 * UTF-8 character.
 */
#include "../../src/util/name_cut.c"

#include <unity.h>

void test_name_cut_short_names_are_copied_whole(void) {
    char out[NAME_CUT_PLUGIN_MAX + 1];
    TEST_ASSERT_EQUAL_size_t(10, name_cut(out, sizeof(out), "smart-lock"));
    TEST_ASSERT_EQUAL_STRING("smart-lock", out);
    TEST_ASSERT_EQUAL_size_t(0, name_cut(out, sizeof(out), ""));
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_EQUAL_size_t(0, name_cut(out, sizeof(out), NULL));
    TEST_ASSERT_EQUAL_STRING("", out);
}

void test_name_cut_long_names_end_at_the_limit(void) {
    char out[NAME_CUT_PLUGIN_MAX + 1];
    const char* exact = "abcdefghijklmnopqrstuvwxyz012345"; // 32
    TEST_ASSERT_EQUAL_size_t(32, name_cut(out, sizeof(out), exact));
    TEST_ASSERT_EQUAL_STRING(exact, out);
    TEST_ASSERT_EQUAL_size_t(32, name_cut(out, sizeof(out), "abcdefghijklmnopqrstuvwxyz0123456789"));
    TEST_ASSERT_EQUAL_STRING(exact, out);
}

void test_name_cut_never_splits_a_character(void) {
    char out[NAME_CUT_PLUGIN_MAX + 1];
    char in[64];
    // 31 ASCII bytes, then "é" (2 bytes): the "é" would end at byte 33, so it is left out.
    memset(in, 'a', 31);
    strcpy(in + 31, "\xC3\xA9xyz");
    TEST_ASSERT_EQUAL_size_t(31, name_cut(out, sizeof(out), in));
    TEST_ASSERT_EQUAL_UINT8('a', (unsigned char)out[30]);
    // 30 ASCII, then a 4-byte character: cut before it.
    memset(in, 'b', 30);
    strcpy(in + 30, "\xF0\x9F\x98\x80");
    TEST_ASSERT_EQUAL_size_t(30, name_cut(out, sizeof(out), in));
    // 30 ASCII, then "é", then more: the "é" fits (bytes 31 and 32).
    memset(in, 'c', 30);
    strcpy(in + 30, "\xC3\xA9zz");
    TEST_ASSERT_EQUAL_size_t(32, name_cut(out, sizeof(out), in));
    TEST_ASSERT_EQUAL_UINT8(0xA9, (unsigned char)out[31]);
}

void test_name_cut_small_buffers(void) {
    char out[4];
    TEST_ASSERT_EQUAL_size_t(0, name_cut(out, 1, "abc"));
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_EQUAL_size_t(3, name_cut(out, sizeof(out), "abcdef"));
    TEST_ASSERT_EQUAL_STRING("abc", out);
    TEST_ASSERT_EQUAL_size_t(0, name_cut(NULL, 4, "abc"));
}
