/**
 * Names and texts in flash are referred to, not copied, in cJSON trees (src/util/json_const.c), on
 * the real cJSON that test_config_rename.c compiles into this program.
 */
// As in test_config_rename.c: test_config_schema.c has stand-ins of these names.
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject
#include "../vendor/cjson/cJSON.h"
#define __native_stub_cJSON_h
// What the linker does for the firmware (--wrap): the wrapped names are cJSON's own functions.
#define __real_cJSON_AddItemToObject cJSON_AddItemToObject
#define __real_cJSON_CreateString cJSON_CreateString
#include "../../src/util/json_const.c"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

// "Flash" is one array here; everything else is memory that may change or go away.
static const char flash[] = "name\0text\0other";
#define F_NAME (flash)
#define F_TEXT (flash + 5)
#define F_OTHER (flash + 10)

bool esp_ptr_in_drom(const void* p) {
    return (uintptr_t)p >= (uintptr_t)flash && (uintptr_t)p < (uintptr_t)(flash + sizeof(flash));
}

void test_json_const_refers_to_texts_in_flash(void) {
    cJSON* root = cJSON_CreateObject();
    cJSON* item = __wrap_cJSON_AddStringToObject(root, F_NAME, F_TEXT);
    TEST_ASSERT_EQUAL_PTR(F_NAME, item->string);
    TEST_ASSERT_EQUAL_PTR(F_TEXT, item->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsString(item));
    TEST_ASSERT_EQUAL_PTR(item, cJSON_GetObjectItem(root, "NAME"));

    // A copy of the tree owns its texts; the names stay where they are.
    cJSON* copy = cJSON_Duplicate(root, 1);
    TEST_ASSERT_EQUAL_STRING("text", copy->child->valuestring);
    TEST_ASSERT_TRUE(copy->child->valuestring != F_TEXT);
    cJSON_Delete(copy);

    // Taken out, renamed and put back in.
    item = cJSON_DetachItemFromObject(root, "name");
    char name[] = "memory";
    TEST_ASSERT_TRUE(__wrap_cJSON_AddItemToObject(root, name, item));
    TEST_ASSERT_TRUE(item->string != name);
    TEST_ASSERT_TRUE(cJSON_ReplaceItemInObject(root, "memory", __wrap_cJSON_CreateString(F_OTHER)));
    char* text = cJSON_PrintUnformatted(root);
    TEST_ASSERT_EQUAL_STRING("{\"memory\":\"other\"}", text);
    free(text);
    cJSON_Delete(root); // frees neither text in flash (the C library would stop the program)
}

void test_json_const_copies_everything_else(void) {
    char name[] = "abc", text[] = "def";
    cJSON* root = cJSON_CreateObject();
    __wrap_cJSON_AddStringToObject(root, name, text);
    __wrap_cJSON_AddNumberToObject(root, name, 1.5);
    __wrap_cJSON_AddItemToObject(root, name, cJSON_CreateNull());
    memset(name, 'x', 3);
    memset(text, 'x', 3);
    char* out = cJSON_PrintUnformatted(root);
    TEST_ASSERT_EQUAL_STRING("{\"abc\":\"def\",\"abc\":1.5,\"abc\":null}", out);
    free(out);
    cJSON_Delete(root);
}

void test_json_const_adds_what_cjson_adds(void) {
    cJSON* root = cJSON_CreateObject();
    TEST_ASSERT_TRUE(cJSON_IsNull(__wrap_cJSON_AddNullToObject(root, F_NAME)));
    TEST_ASSERT_TRUE(cJSON_IsTrue(__wrap_cJSON_AddTrueToObject(root, F_NAME)));
    TEST_ASSERT_TRUE(cJSON_IsFalse(__wrap_cJSON_AddBoolToObject(root, F_NAME, 0)));
    TEST_ASSERT_TRUE(cJSON_IsTrue(__wrap_cJSON_AddBoolToObject(root, F_NAME, 1)));
    TEST_ASSERT_TRUE(cJSON_IsNumber(__wrap_cJSON_AddNumberToObject(root, F_NAME, -7)));
    TEST_ASSERT_TRUE(cJSON_IsString(__wrap_cJSON_AddStringToObject(root, F_NAME, "x")));
    cJSON* list = __wrap_cJSON_AddArrayToObject(root, F_NAME);
    cJSON_AddItemToArray(list, __wrap_cJSON_CreateString(F_TEXT));
    TEST_ASSERT_TRUE(cJSON_IsObject(__wrap_cJSON_AddObjectToObject(list, F_OTHER)));
    char* out = cJSON_PrintUnformatted(root);
    TEST_ASSERT_EQUAL_STRING(
        "{\"name\":null,\"name\":true,\"name\":false,\"name\":true,\"name\":-7,\"name\":\"x\","
        "\"name\":[\"text\",{}]}",
        out
    );
    free(out);
    cJSON_Delete(root);

    // Nowhere to put it, no name or no text: nothing is added, nothing is lost.
    TEST_ASSERT_NULL(__wrap_cJSON_AddNumberToObject(NULL, F_NAME, 1));
    TEST_ASSERT_NULL(__wrap_cJSON_AddObjectToObject(NULL, F_NAME));
    root = cJSON_CreateObject();
    TEST_ASSERT_NULL(__wrap_cJSON_AddNumberToObject(root, NULL, 1));
    TEST_ASSERT_NULL(__wrap_cJSON_AddStringToObject(root, F_NAME, NULL));
    TEST_ASSERT_FALSE(__wrap_cJSON_AddItemToObject(root, F_NAME, NULL));
    TEST_ASSERT_EQUAL(0, cJSON_GetArraySize(root));
    cJSON_Delete(root);
}
