/** The largest part the part-by-part plugin loader holds (src/util/plugin_parts.c). */
#include "../../src/util/plugin_parts.c"

#include <string.h>
#include <unity.h>

typedef struct {
    const char* text;
    size_t fail_at; // a read reaching this offset fails (0: never)
} mem_t;

static size_t mem_read(void* user, size_t offset, void* buffer, size_t size) {
    mem_t* m = (mem_t*)user;
    if (m->fail_at && offset + size > m->fail_at) return 0;
    memcpy(buffer, m->text + offset, size);
    return size;
}

static size_t largest(const char* text) {
    mem_t m = { text, 0 };
    return plugin_largest_part(mem_read, &m, strlen(text));
}

void test_plugin_parts_members_and_split_sections(void) {
    // A part is a member's key and value; "functions" and "events" give one per member.
    TEST_ASSERT_EQUAL(strlen("\"name\":\"abc\""), largest("{\"name\":\"abc\",\"v\":1}"));
    TEST_ASSERT_EQUAL(
        strlen("\"onA\":[1,2,3,4,5]"),
        largest(" {\"events\": {\"onA\":[1,2,3,4,5], \"b\":[1]}, \"n\":\"x\"}")
    );
    // Any letter case, as the loader compares names.
    TEST_ASSERT_EQUAL(strlen("\"f\":{\"x\":12345}"), largest("{\"Functions\":{\"f\":{\"x\":12345},\"g\":1}}"));
    // Only at the top: an "events" deeper down is a whole part of its member.
    TEST_ASSERT_EQUAL(
        strlen("\"vars\":{\"events\":{\"a\":1,\"b\":2}}"), largest("{\"vars\":{\"events\":{\"a\":1,\"b\":2}}}")
    );
    // "events" that is not an object is one part.
    TEST_ASSERT_EQUAL(strlen("\"events\":[1,2,3]"), largest("{\"events\":[1,2,3]}"));
    TEST_ASSERT_EQUAL(0, largest("{}") ? 1 : 0);
}

void test_plugin_parts_strings_and_brackets(void) {
    // Brackets and quotes inside strings do not count; escapes are followed.
    const char* t = "{\"a\":\"}{][\\\"x\",\"b\":{\"c\":\"]\"}}";
    TEST_ASSERT_EQUAL(strlen("\"a\":\"}{][\\\"x\""), largest(t));
    // An escaped name is never taken for a section: the whole member counts (larger, safe).
    TEST_ASSERT_EQUAL(
        strlen("\"ev\\u0065nts\":{\"a\":1,\"b\":22}"), largest("{\"ev\\u0065nts\":{\"a\":1,\"b\":22}}")
    );
    // Longer than a window: the scan reads the text in pieces.
    static char big[3000];
    strcpy(big, "{\"functions\":{\"f\":\"");
    size_t n = strlen(big);
    memset(big + n, 'x', 2500);
    strcpy(big + n + 2500, "\"},\"z\":0}");
    TEST_ASSERT_EQUAL(strlen("\"f\":\"\"") + 2500, largest(big));
}

void test_plugin_parts_not_walked(void) {
    TEST_ASSERT_EQUAL(0, largest(""));
    TEST_ASSERT_EQUAL(0, largest("[1,2]"));
    TEST_ASSERT_EQUAL(0, largest("{\"a\":1"));
    TEST_ASSERT_EQUAL(0, largest("{\"a\" 1}"));
    TEST_ASSERT_EQUAL(0, largest("{\"a\":\"open}"));
    TEST_ASSERT_EQUAL(0, largest("{\"a\":[1,2}"));
    TEST_ASSERT_EQUAL(0, largest("{a:1}"));
    TEST_ASSERT_EQUAL(0, largest("{\"a\":1,}"));
    TEST_ASSERT_EQUAL(0, largest("{\"a\":}"));
    // A read that fails gives 0.
    const char* t = "{\"name\":\"abcdefghijklmnopqrstuvwxyz\",\"v\":1}";
    mem_t m = { t, 10 };
    TEST_ASSERT_EQUAL(0, plugin_largest_part(mem_read, &m, strlen(t)));
}
