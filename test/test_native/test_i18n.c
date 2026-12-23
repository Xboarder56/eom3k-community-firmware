/**
 * Changing the language (src/util/i18n.c): each dictionary is freed once, and a file that cannot be
 * used leaves English. Built on the real cJSON that test_config_rename.c compiles into this program.
 */
// As in test_config_rename.c: test_config_schema.c has stand-ins of these names.
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#include "../vendor/cjson/cJSON.h"
#define __native_stub_cJSON_h
#include "config.h"

#include <stdlib.h>
#include <string.h>
#include <unity.h>

// i18n.c's own globals and what it needs, under names of this file.
static config_t i18n_config;
static int trees; // dictionaries parsed and not deleted
static cJSON* counted_parse(const char* text) {
    cJSON* tree = cJSON_Parse(text);
    if (tree != NULL) trees++;
    return tree;
}
static void counted_delete(cJSON* tree) {
    if (tree != NULL) trees--;
    cJSON_Delete(tree);
}
static size_t i18n_read_file(const char* path, char** data);

#define __util__fs_h
#define fs_read_file i18n_read_file
#define fs_write_file(path, data) ((void)(path), (void)(data))
#define Config i18n_config
#define cJSON_Parse counted_parse
#define cJSON_Delete counted_delete
#define TAG I18N_TAG
#include "../../src/util/i18n.c"
#undef cJSON_Parse
#undef cJSON_Delete

static size_t i18n_read_file(const char* path, char** data) {
    const char* text = NULL;
    if (strstr(path, "de.json")) text = "{\"language\":\"Deutsch\",\"keys\":{\"Saved!\":\"Gespeichert!\"}}";
    if (strstr(path, "fr.json")) text = "{\"language\":\"Fran\",\"keys\":{\"Saved!\":\"Enregistre!\"}}";
    if (strstr(path, "ru.json")) text = "{\"keys\":{\"Saved!\":\"\u0421\u043e\u0445\u0440\",\"STOP\":\"\u0421\u0442\u043e\u043f\",\"AUTO\":\"AUTO\"}}";
    if (strstr(path, "numbers.json")) text = "{\"language\":5,\"keys\":{\"Saved!\":7}}";
    if (strstr(path, "old.json")) text = "{\"Saved!\":\"Alt!\"}";
    if (strstr(path, "array.json")) text = "[1,2]";
    if (strstr(path, "broken.json")) text = "{\"keys\":{";
    if (strstr(path, "formats.json"))
        text = "{\"keys\":{\"Threshold: %d\":\"Limit: %s\",\"Failed to connect:\\n%s\":\"Nicht verbunden:\\n%s\",\"%d of %s\":\"%s: %d\",\"SAVED!\":\"%n\",\"saved!\":\"klein\"}}";
    if (strstr(path, "badkeys.json")) text = "{\"keys\":7,\"Saved!\":\"Sept!\"}";
    *data = NULL;
    if (text == NULL) return 0;
    *data = malloc(strlen(text) + 1);
    strcpy(*data, text);
    return strlen(text) + 1;
}

// As the Language menu does it (src/menus/ui_language_menu.c).
static void pick(const char* file, esp_err_t want, const char* saved) {
    strcpy(i18n_config.language_file_name, file);
    i18n_deinit();
    TEST_ASSERT_EQUAL_INT_MESSAGE(want, i18n_init(), file);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(saved, _("Saved!"), file);
    // A text the dictionary does not have, twice: it is not added.
    TEST_ASSERT_EQUAL_STRING("Not there", _("Not there"));
    TEST_ASSERT_EQUAL_STRING("Not there", _("Not there"));
    TEST_ASSERT_NULL_MESSAGE(real_cJSON_GetObjectItem(keys, "Not there"), file);
    TEST_ASSERT_EQUAL_INT_MESSAGE(want == ESP_OK && file[0] != '\0' ? 1 : 0, trees, file);
}

void test_i18n_changing_the_language(void) {
    trees = 0;
    pick("", ESP_OK, "Saved!");
    pick("de.json", ESP_OK, "Gespeichert!");
    pick("fr.json", ESP_OK, "Enregistre!");
    pick("de.json", ESP_OK, "Gespeichert!");
    pick("", ESP_OK, "Saved!");
    pick("", ESP_OK, "Saved!");
    pick("old.json", ESP_OK, "Alt!");
    pick("badkeys.json", ESP_OK, "Sept!");
    pick("numbers.json", ESP_OK, "Saved!");
    i18n_deinit();
    i18n_deinit();
    TEST_ASSERT_EQUAL_INT(0, trees);
}

void test_i18n_a_file_that_cannot_be_used_leaves_english(void) {
    trees = 0;
    static const struct { const char* file; esp_err_t err; } bad[] = {
        { "gone.json", ESP_ERR_NOT_FOUND },
        { "array.json", ESP_ERR_INVALID_ARG },
        { "broken.json", ESP_FAIL },
        { "ru.json", ESP_ERR_NOT_SUPPORTED }, // letters the fonts do not have
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        pick("de.json", ESP_OK, "Gespeichert!");
        pick(bad[i].file, bad[i].err, "Saved!");
        pick(bad[i].file, bad[i].err, "Saved!");
        pick("fr.json", ESP_OK, "Enregistre!");
    }
    i18n_deinit();
    TEST_ASSERT_EQUAL_INT(0, trees);
}

// A translation is used as the format of a printf: one whose % parts are other than the English
// text's read arguments that are not there, and the device crashed at that text.
void test_i18n_format_fits(void) {
    static const struct { const char *english, *text; bool fits; } c[] = {
        { "Saved!", "Gespeichert!", true },
        { "Threshold: %d", "Limit: %d", true },
        { "Threshold: %d", "Limit: %3d", true },
        { "Threshold: %d", "Limit: %u", true },
        { "Threshold: %d", "Limit: %s", false },
        { "Threshold: %d", "Limit: %f", false },
        { "Threshold: %d", "Limit: %d %d", false },
        { "Threshold: %d", "Limit: %n", false },
        { "Threshold: %d", "Limit: %*d", false },
        { "Threshold: %d", "Limit: %1$d", false },
        { "Threshold: %d", "Limit: %lld", false },
        { "Threshold: %d", "Limit", true }, // fewer: what is left over is not read
        { "Threshold: %d", "Limit: %d %", false },
        { "%d%% of %s", "%d %% von %s", true },
        { "%s: %d", "%d: %s", false },
        { "Disconnected.", "100 %sicher", false },
        { "%.1f s", "%.2f Sek.", true },
        { "%s", "%ls", false },
        { "%s", "%hs", false },
        { "%c", "%lc", false },
        { "%ld", "%ld", true },
        { "%ld", "%d", false },
        { "%d", "%ld", false },
        { "%zu", "%zu", true },
        { "%d", "%hd", true },
        { "Threshold: %D", "%n", false }, // neither is known
        { "Threshold: %D", "%*d", false },
        { "Threshold: %D", "%D", false },
        { "%p", "%p", false },
    };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        TEST_ASSERT_EQUAL_MESSAGE(c[i].fits, i18n_format_fits(c[i].english, c[i].text), c[i].text);
    }
}

void test_i18n_a_text_with_another_format_stays_english(void) {
    strcpy(i18n_config.language_file_name, "formats.json");
    i18n_init();
    TEST_ASSERT_EQUAL_STRING("Threshold: %d", _("Threshold: %d"));
    TEST_ASSERT_EQUAL_STRING("%d of %s", _("%d of %s"));
    TEST_ASSERT_EQUAL_STRING("Saved!", _("Saved!")); // another spelling of a key is another key
    TEST_ASSERT_EQUAL_STRING("klein", _("saved!"));
    TEST_ASSERT_EQUAL_STRING("SAVED!", _("SAVED!"));
    TEST_ASSERT_EQUAL_STRING("Nicht verbunden:\n%s", _("Failed to connect:\n%s"));
    pick("", ESP_OK, "Saved!");
}
