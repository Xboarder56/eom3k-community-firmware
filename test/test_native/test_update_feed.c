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
