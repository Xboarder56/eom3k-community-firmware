/*
 * The firmware's list of settings, as it is: this file includes src/config.c (every key, its
 * type and its default) and supplies the few functions that list calls, so the replay accepts
 * exactly the keys this firmware has, with this firmware's defaults.
 *
 * Not included: the range check of src/config_defs.c, which needs the device's libraries. A
 * value only has to fit its field (0 to 255 for an 8-bit setting).
 */
#include "replay.h"
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// src/config.c copies strings with strlcpy/strlcat, which not every C library has.
static size_t replay_strlcpy(char* dst, const char* src, size_t size) {
    size_t len = strlen(src);
    if (size > 0) {
        size_t n = len < size - 1 ? len : size - 1;
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return len;
}
static size_t replay_strlcat(char* dst, const char* src, size_t size) {
    size_t used = strlen(dst);
    return used < size ? used + replay_strlcpy(dst + used, src, size - used) : used + strlen(src);
}
#undef strlcpy
#undef strlcat
#define strlcpy replay_strlcpy
#define strlcat replay_strlcat

#include "../../src/config.c"

static const char* set_error;

// Never called: the replay passes no JSON document to the list.
cJSON* cJSON_GetObjectItem(const cJSON* object, const char* string) {
    return NULL;
}
cJSON* cJSON_AddStringToObject(cJSON* object, const char* name, const char* string) {
    return NULL;
}
cJSON* cJSON_AddNumberToObject(cJSON* object, const char* name, double number) {
    return NULL;
}
cJSON* cJSON_AddBoolToObject(cJSON* object, const char* name, int boolean) {
    return NULL;
}
bool cfg_json_string(const cJSON* item, const char* name, char* dst, size_t size) {
    return false;
}
bool cfg_json_string_ptr(const cJSON* item, const char* name, char** dst, const char* def) {
    return false;
}
bool cfg_json_int(const cJSON* item, const char* name, int* out) {
    return false;
}
bool cfg_json_bool(const cJSON* item, const char* name, bool* out) {
    return false;
}

// Text settings (Wi-Fi name and so on) play no part in a replay: accepted and dropped.
bool cfg_set_string(const char* in, const char* name, char* dst, size_t size) {
    return true;
}
bool cfg_set_string_ptr(const char* in, const char* name, char** dst, const char* def) {
    return true;
}
void cfg_reset_string_ptr(char** dst, const char* default_ptr) {
    *dst = (char*)default_ptr;
}

// As on the device (src/config_defs.c), but an unusable value is an error here, not a warning.
bool cfg_parse_int(const char* in, const char* name, int* out) {
    char* end = NULL;
    errno = 0;
    long value = strtol(in, &end, 0);
    while (end && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) end++;
    if (end == in || (end && *end != '\0') || errno == ERANGE || value < INT_MIN ||
        value > INT_MAX) {
        set_error = "not a whole number";
        return false;
    }
    *out = (int)value;
    return true;
}

bool cfg_reject_range(const char* name, int value) {
    set_error = "out of range for this setting";
    return false;
}

// The device takes anything but false/no/off/0 as true; the replay wants one of the usual words.
bool atob(const char* a) {
    if (!strcasecmp(a, "false") || !strcasecmp(a, "no") || !strcasecmp(a, "off") || !strcmp(a, "0"))
        return false;
    if (!strcasecmp(a, "true") || !strcasecmp(a, "yes") || !strcasecmp(a, "on") || !strcmp(a, "1"))
        return true;
    set_error = "not true or false";
    return true;
}

void cfg_schema_visit(void* visitor, const config_schema_item_t* item) {
    static const char* const TYPES[] = { "string", "int", "bool", "enum" };
    FILE* out = (FILE*)visitor;
    if (item->type == CONFIG_SCHEMA_STRING) {
        fprintf(out, "setting %s string - - -\n", item->key);
    } else {
        fprintf(
            out, "setting %s %s %d %d %d\n", item->key, TYPES[item->type], item->default_int,
            item->min, item->max
        );
    }
}

void replay_config_defaults(void) {
    memset(&Config, 0, sizeof(Config));
    _config_defs(CFG_SET, NULL, &Config, NULL, NULL, NULL, 0, NULL);
}

const char* replay_config_set(const char* key, const char* value) {
    set_error = NULL;
    if (!_config_defs(CFG_SET, NULL, &Config, key, value, NULL, 0, NULL)) return "unknown setting";
    return set_error;
}

void replay_config_list(FILE* out) {
    _config_defs(CFG_SCHEMA, NULL, &Config, NULL, NULL, (char*)out, 0, NULL);
}
