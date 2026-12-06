/**
 * Settings renamed during the 2.1.1 test builds (src/util/config_rename.c): a config file that
 * still uses an old name keeps its value under the new one. Also the update address migrations
 * (src/config/system/migrate.c, 5 and 6).
 *
 * Runs on the real cJSON: the copy in the WAMR submodule (1.7.16; the firmware uses ESP-IDF's
 * 1.7.15, whose object functions used here behave the same). It is always checked out, so the
 * native tests need no ESP-IDF download.
 *
 * The range checks that follow on the device (src/config_defs.c) need the device's libraries and
 * are not run here; a carried-over value reaches them by the same path as the new key.
 */

// test_config_schema.c, built into the same program, defines its own stand-ins for these cJSON
// functions. Give the real ones other names in this file so the two do not clash.
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#include "../../components/wamr/test-tools/host-tool/external/cJSON/cJSON.c"
#pragma GCC diagnostic pop

// The real cJSON.h is in; skip the stand-in header (stubs/cJSON.h) that config_rename.h would
// otherwise find on the include path.
#define __native_stub_cJSON_h
#include "../../src/util/config_rename.c"

// The config migrations (src/config/system/migrate.c), on the same real cJSON.
#include "../../src/config/system/migrate.c"

#include <stdlib.h>
#include <string.h>
#include <unity.h>

// Parse, rename, and give back the result as compact JSON (caller frees).
static char* renamed(const char* json, int* moved) {
    cJSON* root = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL(root);
    *moved = config_rename_old_keys(root);
    char* out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    TEST_ASSERT_NOT_NULL(out);
    return out;
}

static void expect(const char* json, const char* want, int want_moved) {
    int moved = -1;
    char* out = renamed(json, &moved);
    TEST_ASSERT_EQUAL_STRING(want, out);
    TEST_ASSERT_EQUAL_INT(want_moved, moved);
    free(out);
}

void test_rename_every_old_key_keeps_its_value_and_type(void) {
    cJSON* root = cJSON_Parse(
        "{\"$version\":5,\"arousal_peak_gate\":90,\"arousal_trough_relax_s\":20,"
        "\"arousal_count_rising\":true,\"od_rebaseline_ms\":120000,"
        "\"od_rebaseline_all_states\":true,\"sensitivity_threshold\":600}"
    );
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_INT(5, config_rename_old_keys(root));

    const char* gone[] = { "arousal_peak_gate", "arousal_trough_relax_s", "arousal_count_rising",
                           "od_rebaseline_ms", "od_rebaseline_all_states" };
    for (size_t i = 0; i < sizeof(gone) / sizeof(gone[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(cJSON_HasObjectItem(root, gone[i]), gone[i]);
    }

    cJSON* item = cJSON_GetObjectItem(root, "arousal_peak_min_amplitude");
    TEST_ASSERT_TRUE(cJSON_IsNumber(item));
    TEST_ASSERT_EQUAL_INT(90, item->valueint);
    item = cJSON_GetObjectItem(root, "arousal_drift_follow_s");
    TEST_ASSERT_TRUE(cJSON_IsNumber(item));
    TEST_ASSERT_EQUAL_INT(20, item->valueint);
    item = cJSON_GetObjectItem(root, "od_auto_rezero_ms");
    TEST_ASSERT_TRUE(cJSON_IsNumber(item));
    TEST_ASSERT_EQUAL_INT(120000, item->valueint);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "arousal_early_stop")));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "od_auto_rezero_before_orgasm")));

    // Untouched.
    TEST_ASSERT_EQUAL_INT(5, cJSON_GetObjectItem(root, "$version")->valueint);
    TEST_ASSERT_EQUAL_INT(600, cJSON_GetObjectItem(root, "sensitivity_threshold")->valueint);
    cJSON_Delete(root);
}

void test_rename_false_and_out_of_range_values_are_carried_as_they_are(void) {
    // The range checks come after, on the device; here the value must arrive unchanged.
    expect(
        "{\"arousal_count_rising\":false,\"arousal_trough_relax_s\":2,\"od_rebaseline_ms\":1000}",
        "{\"arousal_drift_follow_s\":2,\"arousal_early_stop\":false,\"od_auto_rezero_ms\":1000}", 3
    );
}

void test_rename_new_key_wins_when_both_are_present(void) {
    expect(
        "{\"arousal_peak_gate\":90,\"arousal_peak_min_amplitude\":40,"
        "\"od_auto_rezero_before_orgasm\":false,\"od_rebaseline_all_states\":true}",
        "{\"arousal_peak_min_amplitude\":40,\"od_auto_rezero_before_orgasm\":false}", 0
    );
}

void test_rename_current_file_is_left_alone(void) {
    expect(
        "{\"$version\":5,\"arousal_early_stop\":true,\"od_auto_rezero_ms\":0}",
        "{\"$version\":5,\"arousal_early_stop\":true,\"od_auto_rezero_ms\":0}", 0
    );
    expect("{}", "{}", 0);
}

void test_rename_ignores_anything_but_an_object(void) {
    TEST_ASSERT_EQUAL_INT(0, config_rename_old_keys(NULL));
    cJSON* array = cJSON_Parse("[{\"arousal_peak_gate\":1}]");
    TEST_ASSERT_EQUAL_INT(0, config_rename_old_keys(array));
    cJSON_Delete(array);
}

// ---- migrations of remote_update_url ----

#define NEW_URL "https://xboarder56.github.io/eom3k-community-firmware"
#define OLD_URL "https://xboarder56.github.io/edge-o-matic-3000"
#define MAUSTEC_URL "http://us-central1-maustec-io.cloudfunctions.net/gh-release-embedded-bridge"

// remote_update_url after migrate_to_6 alone (caller frees).
static char* url_after_6(const char* url) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddItemToObject(root, "remote_update_url", cJSON_CreateString(url));
    TEST_ASSERT_EQUAL(MIGRATION_COMPLETE, migrate_to_6(root));
    cJSON* item = cJSON_GetObjectItem(root, "remote_update_url");
    TEST_ASSERT_TRUE(cJSON_IsString(item));
    char* out = strdup(item->valuestring);
    cJSON_Delete(root);
    return out;
}

static void expect_url(const char* from, const char* want) {
    char* got = url_after_6(from);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, from);
    free(got);
}

void test_migrate_6_moves_the_former_feed_addresses(void) {
    TEST_ASSERT_EQUAL_STRING(NEW_URL, REMOTE_UPDATE_URL);
    TEST_ASSERT_EQUAL_INT(6, SYSTEM_CONFIG_FILE_VERSION);
    expect_url(OLD_URL, NEW_URL);
    expect_url(OLD_URL "/", NEW_URL);
    expect_url(OLD_URL "/test", NEW_URL "/test");
    expect_url(OLD_URL "/test/", NEW_URL "/test");
}

void test_migrate_6_leaves_other_values_alone(void) {
    const char* keep[] = {
        "", NEW_URL, NEW_URL "/test", MAUSTEC_URL, "https://example.org/feed",
        OLD_URL "//", OLD_URL "/test//", OLD_URL "/beta", "http://xboarder56.github.io/edge-o-matic-3000",
        "https://Xboarder56.github.io/edge-o-matic-3000", OLD_URL " ", " " OLD_URL,
    };
    for (size_t i = 0; i < sizeof(keep) / sizeof(keep[0]); i++) expect_url(keep[i], keep[i]);

    // Not a string, or absent: nothing added, nothing changed.
    cJSON* root = cJSON_Parse("{\"remote_update_url\":5}");
    TEST_ASSERT_EQUAL(MIGRATION_COMPLETE, migrate_to_6(root));
    TEST_ASSERT_EQUAL_INT(5, cJSON_GetObjectItem(root, "remote_update_url")->valueint);
    cJSON_Delete(root);
    root = cJSON_Parse("{\"sensitivity_threshold\":600}");
    TEST_ASSERT_EQUAL(MIGRATION_COMPLETE, migrate_to_6(root));
    TEST_ASSERT_FALSE(cJSON_HasObjectItem(root, "remote_update_url"));
    cJSON_Delete(root);
}

// The whole chain, from a file's $version to the current one.
static void expect_chain(const char* json, migration_result_t want_res, const char* want_url) {
    cJSON* root = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_MESSAGE(want_res, config_system_migrate(root), json);
    TEST_ASSERT_EQUAL_INT_MESSAGE(SYSTEM_CONFIG_FILE_VERSION, cJSON_GetObjectItem(root, "$version")->valueint, json);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want_url, cJSON_GetObjectItem(root, "remote_update_url")->valuestring, json);
    TEST_ASSERT_EQUAL_INT_MESSAGE(600, cJSON_GetObjectItem(root, "sensitivity_threshold")->valueint, json);
    cJSON_Delete(root);
}

void test_migrate_chain_to_6(void) {
    // A 2.1.0 file (version 5) on either channel.
    expect_chain("{\"$version\":5,\"sensitivity_threshold\":600,\"remote_update_url\":\"" OLD_URL "\"}", MIGRATION_COMPLETE, NEW_URL);
    expect_chain("{\"$version\":5,\"sensitivity_threshold\":600,\"remote_update_url\":\"" OLD_URL "/test\"}", MIGRATION_COMPLETE, NEW_URL "/test");
    // Older files: 5 then 6; an old file with the former address skips 5 and is moved by 6.
    expect_chain("{\"$version\":4,\"sensitivity_threshold\":600,\"remote_update_url\":\"" MAUSTEC_URL "\"}", MIGRATION_COMPLETE, NEW_URL);
    expect_chain("{\"$version\":2,\"sensitivity_threshold\":600,\"remote_update_url\":\"" OLD_URL "/\"}", MIGRATION_COMPLETE, NEW_URL);
    // A custom address and an empty one stay through the chain.
    expect_chain("{\"$version\":3,\"sensitivity_threshold\":600,\"remote_update_url\":\"https://example.org/feed\"}", MIGRATION_COMPLETE, "https://example.org/feed");
    expect_chain("{\"$version\":5,\"sensitivity_threshold\":600,\"remote_update_url\":\"\"}", MIGRATION_COMPLETE, "");
    // A current file is not migrated again.
    expect_chain("{\"$version\":6,\"sensitivity_threshold\":600,\"remote_update_url\":\"" OLD_URL "\"}", MIGRATION_NOT_RUN, OLD_URL);
    // A newer file is refused, as before.
    cJSON* root = cJSON_Parse("{\"$version\":7}");
    TEST_ASSERT_EQUAL(MIGRATION_ERR_TOO_NEW, config_system_migrate(root));
    cJSON_Delete(root);
}
