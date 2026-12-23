/**
 * Online update feed checks (src/util/update_feed.c): a member of the wrong type is never read, a
 * body is size-checked before it is allocated, and nesting is checked before parsing.
 *
 * Built on the real cJSON that test_config_rename.c compiles into this test program.
 */
#include "../vendor/cjson/cJSON.h"
#define __native_stub_cJSON_h
#include "../../src/util/update_feed.c"

#include <stdio.h>
#include <string.h>
#include <unity.h>

static const char* url_of(const char* text) {
    static char out[256];
    cJSON* feed = cJSON_Parse(text);
    const char* url = update_feed_image_url(feed);
    snprintf(out, sizeof(out), "%s", url ? url : "(none)");
    cJSON_Delete(feed);
    return out;
}

void test_update_feed_reads_the_image_url_of_a_real_feed(void) {
    // As tools/make_feed.py writes it.
    TEST_ASSERT_EQUAL_STRING(
        "https://example.invalid/eom3k-firmware-2.1.3.bin",
        url_of("{\"version\": \"2.1.3\", \"date\": \"2026-12-15\", \"assets\": [{\"role\": "
               "\"image\", \"name\": \"eom3k-firmware-2.1.3.bin\", \"url\": "
               "\"https://example.invalid/eom3k-firmware-2.1.3.bin\"}]}")
    );
    TEST_ASSERT_EQUAL_STRING(
        "u2",
        url_of("{\"assets\":[{\"role\":\"notes\",\"url\":\"u1\"},{\"role\":\"image\",\"url\":\"u2\"}]}")
    );
}

void test_update_feed_skips_members_of_the_wrong_type(void) {
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":[{\"role\":1,\"url\":\"u\"}]}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":[{\"role\":\"image\",\"url\":2}]}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":[{\"role\":null,\"url\":null}]}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":[{\"role\":\"image\",\"url\":\"\"}]}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":{\"role\":\"image\",\"url\":\"u\"}}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":[\"image\", 3, []]}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{\"assets\":\"image\"}"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("[{\"role\":\"image\",\"url\":\"u\"}]"));
    TEST_ASSERT_EQUAL_STRING("(none)", url_of("{}"));
    TEST_ASSERT_EQUAL_STRING("u", url_of("{\"assets\":[{\"role\":[],\"url\":\"x\"},"
                                          "{\"role\":\"image\",\"url\":\"u\"}]}"));
    TEST_ASSERT_NULL(update_feed_image_url(NULL));
}

void test_update_feed_version_and_date_only_as_strings(void) {
    cJSON* feed = cJSON_Parse("{\"version\":2,\"date\":\"2026-12-15\"}");
    TEST_ASSERT_EQUAL_STRING("?", update_feed_string(feed, "version"));
    TEST_ASSERT_EQUAL_STRING("2026-12-15", update_feed_string(feed, "date"));
    TEST_ASSERT_EQUAL_STRING("?", update_feed_string(feed, "missing"));
    TEST_ASSERT_EQUAL_STRING("?", update_feed_string(NULL, "version"));
    cJSON_Delete(feed);
}

void test_update_feed_length_is_capped_before_allocating(void) {
    TEST_ASSERT_TRUE(update_feed_length_ok(240)); // a real feed
    TEST_ASSERT_TRUE(update_feed_length_ok(UPDATE_FEED_MAX_BYTES));
    TEST_ASSERT_FALSE(update_feed_length_ok(UPDATE_FEED_MAX_BYTES + 1));
    TEST_ASSERT_FALSE(update_feed_length_ok(0));
    TEST_ASSERT_FALSE(update_feed_length_ok(-1)); // no Content-Length
    TEST_ASSERT_FALSE(update_feed_length_ok(2147483647L));
}

void test_update_feed_deep_nesting_is_refused_before_parsing(void) {
    const char* ok = "{\"assets\":[{\"role\":\"image\",\"url\":\"u\"}]}";
    TEST_ASSERT_TRUE(update_feed_text_ok(ok, strlen(ok)));

    char deep[2 * 1000 + 1];
    memset(deep, '[', 1000);
    memset(deep + 1000, ']', 1000);
    deep[2000] = '\0';
    TEST_ASSERT_FALSE(update_feed_text_ok(deep, strlen(deep)));
    TEST_ASSERT_TRUE(update_feed_text_ok(deep + 1000 - UPDATE_FEED_MAX_DEPTH, 2 * UPDATE_FEED_MAX_DEPTH));
    TEST_ASSERT_FALSE(update_feed_text_ok(NULL, 0));
}

void test_update_feed_version_text(void) {
    char plain[] = "2.1.3", editor[] = "2.1.3\r\n", v[] = "v2.1.3-rc.1\n", bom[] = "\xEF\xBB\xBF 2.1.3 ";
    char inside[] = "2.1.3\n2.1.4\n", empty[] = "", blank[] = " \r\n", only_v[] = "v\n";
    TEST_ASSERT_EQUAL_STRING("2.1.3", update_feed_version(plain));
    TEST_ASSERT_EQUAL_STRING("2.1.3", update_feed_version(editor));
    TEST_ASSERT_EQUAL_STRING("2.1.3-rc.1", update_feed_version(v));
    TEST_ASSERT_EQUAL_STRING("2.1.3", update_feed_version(bom));
    // Two lines are left as they are: no version, the parser refuses them.
    TEST_ASSERT_EQUAL_STRING("2.1.3\n2.1.4", update_feed_version(inside));
    TEST_ASSERT_NULL(update_feed_version(empty));
    TEST_ASSERT_NULL(update_feed_version(blank));
    TEST_ASSERT_NULL(update_feed_version(only_v));
    TEST_ASSERT_NULL(update_feed_version(NULL));
    char longest[UPDATE_FEED_VERSION_MAX + 3];
    memset(longest, '1', sizeof(longest));
    longest[UPDATE_FEED_VERSION_MAX + 1] = '\0';
    TEST_ASSERT_NULL(update_feed_version(longest));
    longest[UPDATE_FEED_VERSION_MAX] = '\0';
    TEST_ASSERT_NOT_NULL(update_feed_version(longest));
}

void test_update_feed_channel(void) {
    static const char* const p = "https://example.org/fw";
    TEST_ASSERT_EQUAL_INT(UPDATE_CHANNEL_OFF, update_feed_channel(NULL, p));
    TEST_ASSERT_EQUAL_INT(UPDATE_CHANNEL_OFF, update_feed_channel("", p));
    TEST_ASSERT_EQUAL_INT(UPDATE_CHANNEL_STABLE, update_feed_channel("https://example.org/fw", p));
    TEST_ASSERT_EQUAL_INT(UPDATE_CHANNEL_STABLE, update_feed_channel("https://example.org/fw/", p));
    TEST_ASSERT_EQUAL_INT(UPDATE_CHANNEL_BETA, update_feed_channel("https://example.org/fw/test", p));
    TEST_ASSERT_EQUAL_INT(UPDATE_CHANNEL_BETA, update_feed_channel("https://example.org/fw/test/", p));
    static const char* const own[] = { "https://example.org/f", "https://example.org/fw2", "https://example.org/fw/test2",
                                       "https://example.org/fwtest", "http://example.org/fw", "https://other.example/fw/test", "x" };
    for (size_t i = 0; i < sizeof(own) / sizeof(own[0]); i++) {
        TEST_ASSERT_EQUAL_INT_MESSAGE(UPDATE_CHANNEL_OWN, update_feed_channel(own[i], p), own[i]);
    }
}

void test_update_feed_only_status_200_is_the_file(void) {
    TEST_ASSERT_TRUE(update_feed_status_ok(200));
    static const int not_the_file[] = { 0, -1, 204, 206, 301, 304, 401, 403, 404, 500, 503 };
    for (size_t i = 0; i < sizeof(not_the_file) / sizeof(not_the_file[0]); i++) {
        TEST_ASSERT_FALSE(update_feed_status_ok(not_the_file[i]));
    }
}
