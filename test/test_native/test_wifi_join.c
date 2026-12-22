/**
 * Joining a Wi-Fi network (src/util/wifi_join.c): names of 32 bytes and keys of 64 digits reach the
 * driver whole, and its reason for a failure is told apart for the user.
 */
#include "../../src/util/wifi_join.c"

#include <unity.h>

void test_wifi_join_a_full_name_and_key_are_copied_whole(void) {
    struct { uint8_t ssid[32]; uint8_t password[64]; uint8_t after; } sta;
    memset(&sta, 0xAA, sizeof(sta));
    const char* name = "12345678901234567890123456789012";
    const char* key = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdeF";
    wifi_join_copy(sta.ssid, sizeof(sta.ssid), name);
    wifi_join_copy(sta.password, sizeof(sta.password), key);
    TEST_ASSERT_EQUAL_MEMORY(name, sta.ssid, 32);
    TEST_ASSERT_EQUAL_MEMORY(key, sta.password, 64);
    TEST_ASSERT_EQUAL_HEX8(0xAA, sta.after);
}

void test_wifi_join_shorter_texts_are_followed_by_zeros(void) {
    uint8_t field[8], none[8] = { 0 };
    memset(field, 0xAA, sizeof(field));
    wifi_join_copy(field, sizeof(field), "home");
    TEST_ASSERT_EQUAL_MEMORY("home\0\0\0\0", field, 8);
    wifi_join_copy(field, sizeof(field), "longer than the field");
    TEST_ASSERT_EQUAL_MEMORY("longer t", field, 8);
    wifi_join_copy(field, sizeof(field), "");
    TEST_ASSERT_EQUAL_MEMORY(none, field, 8);
    memset(field, 0xAA, sizeof(field));
    wifi_join_copy(field, sizeof(field), NULL);
    TEST_ASSERT_EQUAL_MEMORY(none, field, 8);
}

void test_wifi_join_tells_a_wrong_password_from_a_missing_network(void) {
    static const uint8_t password[] = { 15, 202, 204 }, missing[] = { 201, 212 };
    static const uint8_t security[] = { 210, 211 }, other[] = { 0, 1, 2, 4, 8, 39, 200, 203, 205, 255 };
    for (size_t i = 0; i < sizeof(password); i++)
        TEST_ASSERT_EQUAL_INT(WIFI_JOIN_WRONG_PASSWORD, wifi_join_failure(password[i], true));
    for (size_t i = 0; i < sizeof(missing); i++)
        TEST_ASSERT_EQUAL_INT(WIFI_JOIN_NOT_FOUND, wifi_join_failure(missing[i], true));
    for (size_t i = 0; i < sizeof(security); i++)
        TEST_ASSERT_EQUAL_INT(WIFI_JOIN_SECURITY, wifi_join_failure(security[i], true));
    for (size_t i = 0; i < sizeof(other); i++)
        TEST_ASSERT_EQUAL_INT(WIFI_JOIN_FAILED, wifi_join_failure(other[i], true));
    // Without a password set, both mean that the network has one.
    for (size_t i = 0; i < sizeof(password); i++)
        TEST_ASSERT_EQUAL_INT(WIFI_JOIN_NEEDS_PASSWORD, wifi_join_failure(password[i], false));
    for (size_t i = 0; i < sizeof(security); i++)
        TEST_ASSERT_EQUAL_INT(WIFI_JOIN_NEEDS_PASSWORD, wifi_join_failure(security[i], false));
    TEST_ASSERT_EQUAL_INT(WIFI_JOIN_NOT_FOUND, wifi_join_failure(201, false));
}

void test_wifi_join_the_most_telling_failure_stands(void) {
    wifi_join_failure_t f = WIFI_JOIN_NO_FAILURE;
    f = wifi_join_worse(f, wifi_join_failure(205, true));
    TEST_ASSERT_EQUAL_INT(WIFI_JOIN_FAILED, f);
    f = wifi_join_worse(f, wifi_join_failure(15, true));
    f = wifi_join_worse(f, wifi_join_failure(201, true));
    f = wifi_join_worse(f, wifi_join_failure(205, true));
    TEST_ASSERT_EQUAL_INT(WIFI_JOIN_WRONG_PASSWORD, f);
}
