#include "util/i18n.h"
#include "cJSON.h"
#include "config.h"
#include "esp_err.h"
#include "esp_log.h"
#include "util/fs.h"
#include "util/utf8.h"
#include <stdio.h>

static const char* TAG = "i18n";

#ifdef I18N_USE_CJSON_DICT
static cJSON* language = NULL;
static cJSON* keys = NULL;
#else
#include "util/hashmap.h"
static hashmap_t* dict;
#endif

bool i18n_can_show(const cJSON* root) {
    const cJSON* texts = cJSON_GetObjectItem(root, "keys");
    if (!cJSON_IsObject(texts)) texts = root;
    int shown = 0, blank = 0;
    for (const cJSON* text = texts->child; text != NULL; text = text->next) {
        if (!cJSON_IsString(text)) continue;
        if (utf8_can_show(text->valuestring)) {
            shown++;
        } else {
            blank++;
        }
    }
    return blank <= shown;
}

esp_err_t i18n_load(const char* filename) {
    char full_path[CONFIG_PATH_MAX];
    snprintf(full_path, CONFIG_PATH_MAX, "/sdcard/%s", filename);

    ESP_LOGI(TAG, "Loading language dictionary: %s", full_path);

    char* buffer;
    fs_read_file(full_path, &buffer);
    if (buffer == NULL) return ESP_ERR_NOT_FOUND;
    ESP_LOGD(TAG, "Parsing Language Dict: %s", buffer);

    cJSON* root = cJSON_Parse(buffer);
    free(buffer);

    if (!cJSON_IsObject(root)) {
        ESP_LOGE(TAG, "Language dictionary invalid: %s", full_path);
        esp_err_t err = root == NULL ? ESP_FAIL : ESP_ERR_INVALID_ARG;
        cJSON_Delete(root);
        return err;
    }

    if (!i18n_can_show(root)) {
        ESP_LOGE(TAG, "The screen's fonts lack this language's letters: %s", full_path);
        cJSON_Delete(root);
        return ESP_ERR_NOT_SUPPORTED;
    }

#ifndef I18N_USE_CJSON_DICT
    // Load in entries:
    cJSON* entries = cJSON_GetObjectItem(root, "keys");
    for (cJSON* key = entries != NULL ? entries->child : NULL; key != NULL; key = key->next) {
        if (cJSON_IsString(key)) hashmap_insert(dict, key->string, key->valuestring);
    }

    cJSON_Delete(root);
#else
    language = root;
    keys = cJSON_GetObjectItem(root, "keys");
    // Fallback for older, improperly formatted files.
    if (!cJSON_IsObject(keys)) keys = root;
#endif
    return ESP_OK;
}

// todo: ensure re-entrant
// After a failed load there is no dictionary: every text is shown in English, and i18n_deinit() and
// another i18n_init() are safe.
esp_err_t i18n_init(void) {
    esp_err_t err = ESP_OK;

#ifndef I18N_USE_CJSON_DICT
    hashmap_init(&dict, 64);
#endif

    if (Config.language_file_name[0] != '\0') {
        err = i18n_load(Config.language_file_name);
    }

    return err;
}

void i18n_deinit(void) {
#ifndef I18N_USE_CJSON_DICT
    hashmap_deinit(&dict);
#else
    // Cleared first: _() must not find the dictionary that is going, now or if the next load fails.
    cJSON* old = language;
    language = NULL;
    keys = NULL;
    cJSON_Delete(old);
#endif
}

void i18n_dump(void) {
    if (Config.language_file_name[0] == '\0') return;
#ifdef I18N_USE_CJSON_DICT
    char* buffer = cJSON_Print(language);
    fs_write_file(Config.language_file_name, buffer);
    cJSON_free(buffer);
#endif
}

// A text the file does not have. It is not kept: with a small file that was nearly every text, about
// 100 bytes each. Only a build for translators collects them, into the file.
static void i18n_miss(const char* key) {
#if defined(I18N_USE_CJSON_DICT) && defined(I18N_WRITE_BACK_UNKNOWN_KEYS)
    if (keys == NULL) return;
    ESP_LOGD(TAG, "I18N MISS: \"%s\"", key);
    cJSON_AddStringToObject(keys, key, "");
    i18n_dump();
#endif
}

const char* _(const char* str) {
    if (Config.language_file_name[0] == '\0') return str;

#ifdef I18N_USE_CJSON_DICT
    cJSON* obj = cJSON_GetObjectItem(keys, str);
    const char* value = cJSON_IsString(obj) ? obj->valuestring : NULL;
#else
    const char* value = hashmap_find(dict, str);
#endif

    if (value == NULL) {
        i18n_miss(str);
        return str;
    }

    if (value[0] == '\0') {
        return str;
    }

    return value;
}