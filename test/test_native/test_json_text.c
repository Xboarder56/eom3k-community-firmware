/**
 * JSON written straight as text (src/util/json_text.c): byte for byte what cJSON prints for the
 * same members, on the real cJSON that test_config_rename.c compiles into this program.
 */
// As in test_config_rename.c: test_config_schema.c has stand-ins of these names.
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject
#include "../vendor/cjson/cJSON.h"
#define __native_stub_cJSON_h
#include "../../src/util/json_text.c"

#include <limits.h>
#include <string.h>
#include <unity.h>

// Every byte value a string can hold, and the empty one.
static const char* const TEXTS[] = {
    "", "plain", "\"", "\\", "/", "\b\f\n\r\t", "\x01\x02\x0b\x0e\x10\x1a\x1f\x7f",
    "\xc3\xa9 \xe2\x82\xac \xff\xfe", "ends with \\",
};
static const int64_t NUMBERS[] = {
    0, 1, -1, 9, 10, 99, 100, INT_MAX, INT_MIN, 4294967295LL, -4294967296LL, 999999999999999LL,
};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void write_sample(json_text_t* text, void* arg) {
    json_text_open(text);
    json_text_name(text, "empty");
    json_text_open(text);
    json_text_close(text);
    json_text_name(text, "inner");
    json_text_open(text);
    for (size_t i = 0; i < COUNT(TEXTS); i++) json_text_string(text, "s", TEXTS[i]);
    json_text_name(text, "deeper");
    json_text_open(text);
    json_text_bool(text, "yes", true);
    json_text_close(text);
    json_text_bool(text, "no", false);
    json_text_close(text);
    for (size_t i = 0; i < COUNT(NUMBERS); i++) json_text_int(text, "n", NUMBERS[i]);
    json_text_close(text);
}

static cJSON* cjson_sample(void) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddObjectToObject(root, "empty");
    cJSON* inner = cJSON_AddObjectToObject(root, "inner");
    for (size_t i = 0; i < COUNT(TEXTS); i++) cJSON_AddStringToObject(inner, "s", TEXTS[i]);
    cJSON_AddBoolToObject(cJSON_AddObjectToObject(inner, "deeper"), "yes", 1);
    cJSON_AddBoolToObject(inner, "no", 0);
    for (size_t i = 0; i < COUNT(NUMBERS); i++) {
        cJSON_AddNumberToObject(root, "n", (double)NUMBERS[i]);
    }
    return root;
}

void test_json_text_is_what_cjson_prints(void) {
    cJSON* root = cjson_sample();
    for (int pretty = 0; pretty <= 1; pretty++) {
        char* expected = pretty ? cJSON_Print(root) : cJSON_PrintUnformatted(root);
        size_t len = 0;
        char* text = json_text_build(0, pretty, write_sample, NULL, &len);
        TEST_ASSERT_EQUAL_STRING(expected, text);
        TEST_ASSERT_EQUAL_size_t(strlen(expected), len);
        free(text);
        free(expected);
    }
    cJSON_Delete(root);
}

void test_json_text_the_largest_numbers(void) {
    char out[64];
    json_text_t text = { .out = out, .size = sizeof(out) };
    json_text_int(&text, "a", INT64_MIN);
    json_text_int(&text, "b", INT64_MAX);
    out[text.len] = '\0';
    TEST_ASSERT_EQUAL_STRING("\"a\":-9223372036854775808,\"b\":9223372036854775807", out);
}

// The value of a member whose name is written elsewhere, and the members after it (configList).
void test_json_text_a_value_without_its_name(void) {
    char out[64];
    json_text_t text = { .out = out, .size = sizeof(out) };
    json_text_string(&text, NULL, "/a.json");
    json_text_int(&text, "b", 2);
    json_text_bool(&text, "c", true);
    out[text.len] = '\0';
    TEST_ASSERT_EQUAL_STRING("\"/a.json\",\"b\":2,\"c\":true", out);
}

void test_json_text_leaves_room_in_front(void) {
    size_t len = 0;
    char* block = json_text_build(4, false, write_sample, NULL, &len);
    TEST_ASSERT_EQUAL('{', block[4]);
    TEST_ASSERT_EQUAL('}', block[4 + len - 1]);
    TEST_ASSERT_EQUAL('\0', block[4 + len]);
    free(block);
}

// What does not fit is counted, never written: the buffer keeps its end.
void test_json_text_never_writes_past_its_room(void) {
    const char* whole = "{\"name\":\"a \\\"value\\\" longer than that\",\"n\":123456789}";
    char out[32];
    for (size_t size = 1; size <= 16; size++) {
        memset(out, '#', sizeof(out));
        json_text_t text = { .out = out, .size = size };
        json_text_open(&text);
        json_text_string(&text, "name", "a \"value\" longer than that");
        json_text_int(&text, "n", 123456789);
        json_text_close(&text);
        TEST_ASSERT_EQUAL_size_t(strlen(whole), text.len);
        for (size_t i = size - 1; i < sizeof(out); i++) TEST_ASSERT_EQUAL('#', out[i]);
    }
}

// Another task may change a setting between the pass that measures and the one that writes.
static int passes, grow_until;
static void write_growing(json_text_t* text, void* arg) {
    char value[32] = "";
    memset(value, 'x', (size_t)(passes < grow_until ? passes : grow_until));
    passes++;
    json_text_open(text);
    json_text_string(text, "v", value);
    json_text_close(text);
}

void test_json_text_a_value_that_grows_meanwhile(void) {
    // Longer in the second pass, then no more: written whole at the next try.
    passes = 0;
    grow_until = 1;
    char* text = json_text_build(0, false, write_growing, NULL, NULL);
    TEST_ASSERT_EQUAL_STRING("{\"v\":\"x\"}", text);
    free(text);
    // Longer every time: given up, not cut short.
    passes = 0;
    grow_until = 30;
    TEST_ASSERT_NULL(json_text_build(0, false, write_growing, NULL, NULL));
    TEST_ASSERT_EQUAL(6, passes);
}
