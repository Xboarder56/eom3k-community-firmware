/**
 * Settings renamed during the 2.1.1 test builds (src/util/config_rename.c): a config file that
 * still uses an old name keeps its value under the new one. Also the migrations of the
 * edge timing settings and the update address (src/config/system/migrate.c, 4 to 6).
 *
 * Runs on the real cJSON: the copy in test/vendor/cjson (1.7.16; the firmware uses ESP-IDF's
 * 1.7.15, whose object functions used here behave the same), so the native tests need no
 * ESP-IDF download and no submodule.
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
#include "../vendor/cjson/cJSON.c"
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

#define SITE "https://xboarder56.github.io/eom3k-community-firmware"
#define NEW_URL SITE "/firmware"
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
    expect_url(OLD_URL "/test", NEW_URL "/beta");
    expect_url(OLD_URL "/test/", NEW_URL "/beta");
}

void test_migrate_6_leaves_other_values_alone(void) {
    const char* keep[] = {
        "", NEW_URL, NEW_URL "/beta", MAUSTEC_URL, "https://example.org/feed",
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

// The address up to 2.1.3-rc.4, in a file of any version.
void test_the_feeds_address_moves_at_every_load(void) {
    static const struct {
        const char* from;
        const char* want; // NULL: left alone
    } map[] = {
        { SITE, NEW_URL }, { SITE "/", NEW_URL }, { SITE "/test", NEW_URL "/beta" }, { SITE "/test/", NEW_URL "/beta" },
        { NEW_URL, NULL }, { NEW_URL "/beta", NULL }, { NEW_URL "/", NULL }, { "", NULL }, { "https://example.org/feed", NULL },
        { SITE "//", NULL }, { SITE "/replay", NULL }, { SITE "x", NULL }, { "https://xboarder56.github.io", NULL }, { OLD_URL, NULL },
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        cJSON* root = cJSON_Parse("{\"$version\":6,\"sensitivity_threshold\":180}");
        cJSON_AddItemToObject(root, "remote_update_url", cJSON_CreateString(map[i].from));
        TEST_ASSERT_EQUAL_MESSAGE(map[i].want != NULL, config_move_update_address(root), map[i].from);
        const char* want = map[i].want != NULL ? map[i].want : map[i].from;
        TEST_ASSERT_EQUAL_STRING_MESSAGE(want, cJSON_GetObjectItem(root, "remote_update_url")->valuestring, map[i].from);
        TEST_ASSERT_FALSE_MESSAGE(config_move_update_address(root), "once is enough");
        // The file's version stays: 2.1.2 calls a newer one unusable.
        TEST_ASSERT_EQUAL_INT(6, cJSON_GetObjectItem(root, "$version")->valueint);
        TEST_ASSERT_EQUAL_INT(180, cJSON_GetObjectItem(root, "sensitivity_threshold")->valueint);
        cJSON_Delete(root);
    }
    cJSON* root = cJSON_Parse("{\"remote_update_url\":5}");
    TEST_ASSERT_FALSE(config_move_update_address(root));
    cJSON_Delete(root);
    root = cJSON_Parse("{}");
    TEST_ASSERT_FALSE(config_move_update_address(root));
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
    expect_chain("{\"$version\":5,\"sensitivity_threshold\":600,\"remote_update_url\":\"" OLD_URL "/test\"}", MIGRATION_COMPLETE, NEW_URL "/beta");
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

// ---- migration 4: the edge timing settings of 0.x and 1.x ----

// The whole chain on `json`, then the four settings that took over (-1: not in the file).
static void expect_timing(const char* json, int min_speed, int delay, int random_ms, int holdoff) {
    static const char* const old_keys[] = { "motor_start_speed", "edge_delay",
                                            "max_additional_delay", "minimum_on_time" };
    static const char* const new_keys[] = { "motor_min_speed", "cooldown_delay_ms",
                                            "cooldown_random_ms", "arousal_holdoff_ms" };
    const int want[] = { min_speed, delay, random_ms, holdoff };
    cJSON* root = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_MESSAGE(MIGRATION_COMPLETE, config_system_migrate(root), json);
    for (size_t i = 0; i < 4; i++) {
        TEST_ASSERT_FALSE_MESSAGE(cJSON_HasObjectItem(root, old_keys[i]), old_keys[i]);
        cJSON* item = cJSON_GetObjectItem(root, new_keys[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(want[i], item == NULL ? -1 : item->valueint, new_keys[i]);
    }
    cJSON_Delete(root);
}

void test_migrate_4_carries_the_edge_timing_over(void) {
    // 0.6.4's defaults (no $version), a 1.2.0 file (version 2).
    expect_timing(
        "{\"motor_max_speed\":128,\"motor_start_speed\":10,\"edge_delay\":10000,"
        "\"max_additional_delay\":10000,\"minimum_on_time\":1000}",
        10, 10000, 10000, 1000
    );
    expect_timing(
        "{\"$version\":2,\"motor_start_speed\":25,\"edge_delay\":10000,"
        "\"max_additional_delay\":0,\"minimum_on_time\":2500}",
        25, 10000, 0, 2500
    );
}

void test_migrate_4_never_replaces_a_new_setting(void) {
    expect_timing(
        "{\"$version\":2,\"motor_start_speed\":25,\"motor_min_speed\":0,\"edge_delay\":10000,"
        "\"cooldown_delay_ms\":3000,\"max_additional_delay\":9000,\"cooldown_random_ms\":0,"
        "\"minimum_on_time\":500,\"arousal_holdoff_ms\":700}",
        0, 3000, 0, 700
    );
}

void test_migrate_4_adds_nothing_that_is_not_there(void) {
    // Missing or not a number: the new settings are left to their defaults.
    expect_timing("{\"$version\":2,\"edge_delay\":4000}", -1, 4000, -1, -1);
    expect_timing("{\"$version\":2,\"edge_delay\":\"4000\",\"minimum_on_time\":null}", -1, -1, -1, -1);
    // From version 4 on the old names mean nothing and are not looked at.
    cJSON* root = cJSON_Parse("{\"$version\":5,\"edge_delay\":4000}");
    TEST_ASSERT_EQUAL(MIGRATION_COMPLETE, config_system_migrate(root));
    TEST_ASSERT_FALSE(cJSON_HasObjectItem(root, "cooldown_delay_ms"));
    cJSON_Delete(root);
}

// ---- a file made by hand, with nothing but the network in it ----

// config.json written on a computer: two keys, no $version (or the current one, or Wi-Fi off).
// The conversions that run before the settings are read leave both as they are. So the device
// has a network at its first start with that card, and WiFi Setup's offer does not come up
// (util/wifi_setup_core.c, ws_offer; the settings themselves take a missing key's default).
void test_migrate_keeps_the_network_of_a_file_made_by_hand(void) {
    static const char* const files[] = {
        "{\"wifi_ssid\":\"Hazelnut\",\"wifi_key\":\"walnut-tree-42\"}",
        "{\"wifi_ssid\":\"Hazelnut\",\"wifi_key\":\"walnut-tree-42\",\"wifi_on\":false}",
        "{\"$version\":6,\"wifi_ssid\":\"Hazelnut\",\"wifi_key\":\"walnut-tree-42\"}",
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        cJSON* root = cJSON_Parse(files[i]);
        TEST_ASSERT_NOT_NULL_MESSAGE(root, files[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, config_rename_old_keys(root), files[i]);
        // No $version counts as the oldest: every migration runs over the file (the device says
        // that the file was updated, and writes the version at its next save).
        migration_result_t want = i == 2 ? MIGRATION_NOT_RUN : MIGRATION_COMPLETE;
        TEST_ASSERT_EQUAL_MESSAGE(want, config_system_migrate(root), files[i]);
        const cJSON* ssid = cJSON_GetObjectItem(root, "wifi_ssid");
        const cJSON* key = cJSON_GetObjectItem(root, "wifi_key");
        TEST_ASSERT_TRUE_MESSAGE(cJSON_IsString(ssid) && cJSON_IsString(key), files[i]);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("Hazelnut", ssid->valuestring, files[i]);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("walnut-tree-42", key->valuestring, files[i]);
        // Wi-Fi is not turned on behind the owner's back, nor off.
        const cJSON* on = cJSON_GetObjectItem(root, "wifi_on");
        TEST_ASSERT_TRUE_MESSAGE(i == 1 ? cJSON_IsFalse(on) : on == NULL, files[i]);
        cJSON_Delete(root);
    }
}
