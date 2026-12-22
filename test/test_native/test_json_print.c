/**
 * Replies printed into one block of the right size (src/util/json_print.c), on the real cJSON that
 * test_config_rename.c compiles into this program.
 */
// As in test_config_rename.c: test_config_schema.c has stand-ins of these names.
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject
#include "../vendor/cjson/cJSON.h"
#define __native_stub_cJSON_h
#include "../../src/util/json_print.c"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

static cJSON* sample(void) {
    cJSON* root = cJSON_CreateObject();
    cJSON* reply = cJSON_AddObjectToObject(root, "configList");
    cJSON_AddStringToObject(reply, "text", "quote \" slash \\ / \b\f\n\r\t \x01\x1f\x7f \xc3\xa9");
    cJSON_AddStringToObject(reply, "", "");
    cJSON_AddStringToObject(reply, "a \"name\"\n", "x");
    cJSON_AddNumberToObject(reply, "zero", 0);
    cJSON_AddNumberToObject(reply, "ten", 10);
    cJSON_AddNumberToObject(reply, "min", INT_MIN);
    cJSON_AddNumberToObject(reply, "max", INT_MAX);
    cJSON_AddNumberToObject(reply, "beyond", 9007199254740991.0);
    cJSON_AddNumberToObject(reply, "fraction", -1.0 / 3.0);
    cJSON_AddNumberToObject(reply, "tiny", -2.2250738585072014e-308);
    cJSON_AddBoolToObject(reply, "yes", 1);
    cJSON_AddBoolToObject(reply, "no", 0);
    cJSON_AddItemToObject(reply, "none", cJSON_CreateNull());
    cJSON_AddItemToObject(reply, "raw", cJSON_CreateRaw("[1,{\"a\":2}]"));
    cJSON* list = cJSON_AddArrayToObject(reply, "list");
    for (int i = -3; i < 12; i++) cJSON_AddItemToArray(list, cJSON_CreateNumber(i * 111));
    cJSON_AddItemToArray(list, cJSON_CreateObject());
    cJSON_AddItemToArray(list, cJSON_CreateArray());
    return root;
}

void test_json_print_is_what_cjson_prints(void) {
    cJSON* root = sample();
    char* expected = cJSON_PrintUnformatted(root);
    char* text = json_print_compact(root);
    TEST_ASSERT_EQUAL_STRING(expected, text);
    free(text);

    for (size_t room = 0; room <= 8; room++) {
        char* block = json_print_with_room(root, room);
        TEST_ASSERT_EQUAL_STRING(expected, block + room);
        free(block);
    }

    // An item inside a tree is printed alone, without its name and what follows it.
    cJSON* inner = cJSON_GetObjectItem(root->child, "list");
    char* inner_expected = cJSON_PrintUnformatted(inner);
    text = json_print_compact(inner);
    TEST_ASSERT_EQUAL_STRING(inner_expected, text);

    free(text);
    free(inner_expected);
    free(expected);
    cJSON_Delete(root);
    TEST_ASSERT_NULL(json_print_compact(NULL));
}

// Whole numbers and texts are counted exactly, so a large reply is not given room it does not need.
void test_json_print_counts_exactly(void) {
    cJSON* root = cJSON_CreateObject();
    char name[16];
    for (int i = 0; i < 200; i++) {
        snprintf(name, sizeof(name), "key%d", i);
        cJSON_AddNumberToObject(root, name, i * 7919 - 500000);
    }
    char* text = json_print_compact(root);
    size_t hint = json_print_size_hint(root);
    // The terminator, and a few bytes that cJSON asks for beyond what it writes.
    TEST_ASSERT_GREATER_THAN_size_t(strlen(text) + 5, hint);
    TEST_ASSERT_LESS_OR_EQUAL_size_t(strlen(text) + 20, hint);
    free(text);
    cJSON_Delete(root);
}

// Numbers no estimate foresees: the text is still whole.
void test_json_print_longer_than_counted(void) {
    cJSON* root = cJSON_CreateArray();
    // -0.0 is counted as "0"; cJSON prints "-0".
    for (int i = 0; i < 100; i++) cJSON_AddItemToArray(root, cJSON_CreateNumber(-0.0));
    char* expected = cJSON_PrintUnformatted(root);
    char* block = json_print_with_room(root, 4);
    TEST_ASSERT_EQUAL_STRING(expected, block + 4);
    free(block);
    free(expected);
    cJSON_Delete(root);
}
