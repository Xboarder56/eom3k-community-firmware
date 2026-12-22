/** The version and the warning's number, read from a plugin's file (src/util/plugin_about.c). */
#include "../../src/util/plugin_about.c"

#include <string.h>
#include <unity.h>

typedef struct {
    const char* text;
    size_t fail_at; // a read reaching this offset fails (0: never)
    size_t furthest;
} file_t;

static size_t file_read(void* user, size_t offset, void* buffer, size_t size) {
    file_t* f = (file_t*)user;
    if (f->fail_at && offset + size > f->fail_at) return 0;
    memcpy(buffer, f->text + offset, size);
    f->furthest = offset + size;
    return size;
}

static plugin_about_t about;

static const char* version_of(const char* text) {
    file_t f = { text, 0, 0 };
    memset(&about, 'x', sizeof(about));
    plugin_about_read(file_read, &f, strlen(text), &about);
    return about.version;
}

void test_plugin_about_found(void) {
    TEST_ASSERT_EQUAL_STRING("1.0.2", version_of("{\"name\":\"a\",\"version\":\"1.0.2\",\"type\":\"feature\"}"));
    TEST_ASSERT_EQUAL_STRING("0.3.0-rc.1", version_of("{\n  \"version\" : \"0.3.0-rc.1\"\n}"));
    // Only the member at the top, not one inside another, and not a text that looks like it.
    TEST_ASSERT_EQUAL_STRING(
        "2.0.0", version_of("{\"config\":{\"version\":\"9\"},\"d\":\"\\\"version\\\":\\\"8\\\"\",\"version\":\"2.0.0\"}")
    );
}

void test_plugin_about_none(void) {
    TEST_ASSERT_EQUAL_STRING("", version_of("{\"name\":\"a\"}"));
    TEST_ASSERT_EQUAL_STRING("", version_of("{\"version\":3}"));
    TEST_ASSERT_EQUAL_STRING("", version_of("{\"version\":\"123456789012345678901234567890\"}"));
    TEST_ASSERT_EQUAL_STRING("", version_of("{\"version\":\"1.0"));
    TEST_ASSERT_EQUAL_STRING("", version_of("[\"version\",\"1.0\"]"));
    TEST_ASSERT_EQUAL_STRING("", version_of(""));
}

void test_plugin_about_reads_no_further(void) {
    static char big[4000];
    strcpy(big, "{\"name\":\"a\",\"version\":\"1.2.3\",\"warning_id\":\"\",\"x\":\"");
    memset(big + strlen(big), 'y', 3000);
    strcat(big, "\"}");
    file_t f = { big, 0, 0 };
    plugin_about_read(file_read, &f, strlen(big), &about);
    TEST_ASSERT_EQUAL_STRING("1.2.3", about.version);
    TEST_ASSERT_TRUE(f.furthest <= 128);

    // Across two windows; and the card failing in the second.
    static char split[400];
    strcpy(split, "{\"x\":\"");
    memset(split + strlen(split), 'y', 105);
    strcat(split, "\",\"version\":\"4.5.6\"}");
    file_t g = { split, 0, 0 };
    plugin_about_read(file_read, &g, strlen(split), &about);
    TEST_ASSERT_EQUAL_STRING("4.5.6", about.version);
    file_t bad = { split, 130, 0 };
    plugin_about_read(file_read, &bad, strlen(split), &about);
    TEST_ASSERT_EQUAL_STRING("", about.version);
}

void test_plugin_about_warning_id(void) {
    version_of("{\"version\":\"1.0\",\"warning_id\":\"0a1b2c3d\"}");
    TEST_ASSERT_EQUAL_STRING("1.0", about.version);
    TEST_ASSERT_EQUAL_STRING("0a1b2c3d", about.warning_id);
    // Before the version; further down than the first windows; none; too long; the first of two counts.
    version_of("{\"Warning_ID\":\"11111111\",\"warning_id\":\"22222222\",\"version\":\"1.1\"}");
    TEST_ASSERT_EQUAL_STRING("1.1", about.version);
    TEST_ASSERT_EQUAL_STRING("11111111", about.warning_id);
    static char far[900];
    strcpy(far, "{\"version\":\"1.2\",\"x\":\"");
    memset(far + strlen(far), 'y', 700);
    strcat(far, "\",\"warning_id\":\"33333333\"}");
    version_of(far);
    TEST_ASSERT_EQUAL_STRING("33333333", about.warning_id);
    version_of("{\"version\":\"1.3\"}");
    TEST_ASSERT_EQUAL_STRING("", about.warning_id);
    version_of("{\"version\":\"1.3\",\"warning_id\":\"444444444\"}");
    TEST_ASSERT_EQUAL_STRING("", about.warning_id);
}
