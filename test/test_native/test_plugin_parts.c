/** The largest part the part-by-part plugin loader holds (src/util/plugin_parts.c). */
#include "../../src/util/plugin_parts.c"

#include <stdio.h>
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

// The same for a text with NUL bytes in it.
static size_t largest_n(const char* text, size_t size) {
    mem_t m = { text, 0 };
    return plugin_largest_part(mem_read, &m, size);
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
    // A top-level key with an escape: 0 (read whole), as the loader decodes it into a section
    // name. An escape in a key inside a section, or in a value, is followed as usual.
    TEST_ASSERT_EQUAL(0, largest("{\"ev\\u0065nts\":{\"a\":1,\"b\":22}}"));
    TEST_ASSERT_EQUAL(0, largest("{\"n\\\"\":1}"));
    TEST_ASSERT_EQUAL(strlen("\"b\\u0041\":22"), largest("{\"events\":{\"a\":1,\"b\\u0041\":22}}"));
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

static char dup_buf[8192];

// The loader splits only the first "functions" and the first "events"; a later member of the same
// name (case ignored) is parsed whole, so the estimate must count it whole.
void test_plugin_parts_duplicate_sections(void) {
    const char* names[] = { "functions", "events", "Functions" };
    const char* firsts[] = { "functions", "events", "functions" };
    for (int k = 0; k < 3; k++) {
        size_t n = (size_t)sprintf(dup_buf, "{\"%s\":{},\"%s\":{", firsts[k], names[k]);
        size_t dup_at = n - strlen(names[k]) - 4; // the duplicate's opening quote
        for (int i = 0; i < 200; i++) {
            n += (size_t)sprintf(dup_buf + n, "%s\"f%d\":[1,2,3,4,5,6,7,8,9]", i ? "," : "", i);
        }
        n += (size_t)sprintf(dup_buf + n, "}}");
        size_t dup_size = n - 1 - dup_at; // up to its closing brace
        TEST_ASSERT_TRUE_MESSAGE(dup_size > 4000, names[k]);
        TEST_ASSERT_EQUAL_MESSAGE(dup_size, largest(dup_buf), names[k]);
    }
    // A raw NUL in a top-level key: cJSON's key is a C string, so the loader takes
    // "functions\0zz" for the first functions section and parses a later plain "functions"
    // whole. Counted as read whole (0), never split.
    {
        static char nul_buf[8192];
        size_t n = 0;
        memcpy(nul_buf, "{\"functions\0zz\":{\"a\":1},\"functions\":{", 37);
        n = 37;
        for (int i = 0; i < 400; i++) n += (size_t)sprintf(nul_buf + n, "%s\"f%d\":[1,2,3,4,5,6,7,8,9]", i ? "," : "", i);
        n += (size_t)sprintf(nul_buf + n, "}}");
        TEST_ASSERT_EQUAL(0, largest_n(nul_buf, n));
    }
    // A raw 0x01 (or any byte below 0x20) in a top-level key: 0 too; inside a section it is
    // followed as usual.
    TEST_ASSERT_EQUAL(0, largest("{\"a\x01\":1,\"events\":{\"b\":22}}"));
    TEST_ASSERT_EQUAL(0, largest("{\"\x1f\":1}"));
    TEST_ASSERT_EQUAL(strlen("\"a\x01\":22"), largest("{\"events\":{\"b\":1,\"a\x01\":22}}"));
    // A long ordinary key still counts as an ordinary member.
    TEST_ASSERT_EQUAL(strlen("\"a_rather_long_ordinary_key\":[1,2,3]"), largest("{\"a_rather_long_ordinary_key\":[1,2,3],\"events\":{\"b\":2}}"));
    // A section first and an escaped duplicate of its name second: 0 too.
    TEST_ASSERT_EQUAL(0, largest("{\"functions\":{\"a\":1},\"function\\u0073\":{\"b\":[1,2,3]}}"));
    // The first one still splits when the duplicate is small.
    TEST_ASSERT_EQUAL(
        strlen("\"big\":[1,2,3,4,5,6,7,8]"),
        largest("{\"events\":{\"big\":[1,2,3,4,5,6,7,8],\"x\":1},\"events\":{}}")
    );
}
