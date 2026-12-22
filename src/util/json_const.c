/**
 * Names and texts that are constants of the firmware are not copied into cJSON trees.
 *
 * cJSON_AddNumberToObject(reply, "motor", 5) takes a block of 44 bytes for the item and copies the
 * name into another of 16 to 28 bytes, although "motor" lies in flash and stays there. Almost every
 * name in our replies is such a constant, and many values are ("runMode": "AUTOMATIC"). cJSON can
 * refer to a text it does not own; the functions below, which stand in for cJSON's own of the same
 * names (-Wl,--wrap, src/CMakeLists.txt), do that for a text in flash and leave any other to cJSON.
 *
 * Nothing changes for the code that uses them: such an item is freed, printed, duplicated and
 * replaced as any other. Only cJSON_SetValuestring() refuses to change one; nothing here calls it.
 */
#include "cJSON.h"
#include "esp_idf_version.h"
#include <stdbool.h>
#if ESP_IDF_VERSION_MAJOR >= 5
#include "esp_memory_utils.h"
#else
#include "soc/soc_memory_types.h"
#endif

cJSON_bool __real_cJSON_AddItemToObject(cJSON* object, const char* name, cJSON* item);
cJSON* __real_cJSON_CreateString(const char* text);

cJSON_bool __wrap_cJSON_AddItemToObject(cJSON* object, const char* name, cJSON* item) {
    // cJSON_AddItemToObjectCS: "constant string", the name is used where it is.
    return esp_ptr_in_drom(name) ? cJSON_AddItemToObjectCS(object, name, item)
                                 : __real_cJSON_AddItemToObject(object, name, item);
}

cJSON* __wrap_cJSON_CreateString(const char* text) {
    return esp_ptr_in_drom(text) ? cJSON_CreateStringReference(text)
                                 : __real_cJSON_CreateString(text);
}

// The new item, or NULL with nothing added: as cJSON's functions that do both.
static cJSON* _add(cJSON* object, const char* name, cJSON* item) {
    if (__wrap_cJSON_AddItemToObject(object, name, item)) return item;
    cJSON_Delete(item);
    return NULL;
}

cJSON* __wrap_cJSON_AddNullToObject(cJSON* object, const char* name) {
    return _add(object, name, cJSON_CreateNull());
}

cJSON* __wrap_cJSON_AddTrueToObject(cJSON* object, const char* name) {
    return _add(object, name, cJSON_CreateTrue());
}

cJSON* __wrap_cJSON_AddBoolToObject(cJSON* object, const char* name, cJSON_bool value) {
    return _add(object, name, cJSON_CreateBool(value));
}

cJSON* __wrap_cJSON_AddNumberToObject(cJSON* object, const char* name, double number) {
    return _add(object, name, cJSON_CreateNumber(number));
}

cJSON* __wrap_cJSON_AddStringToObject(cJSON* object, const char* name, const char* text) {
    return _add(object, name, __wrap_cJSON_CreateString(text));
}

cJSON* __wrap_cJSON_AddObjectToObject(cJSON* object, const char* name) {
    return _add(object, name, cJSON_CreateObject());
}

cJSON* __wrap_cJSON_AddArrayToObject(cJSON* object, const char* name) {
    return _add(object, name, cJSON_CreateArray());
}
