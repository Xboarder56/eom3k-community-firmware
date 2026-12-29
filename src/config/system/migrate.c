/**
 * @file migrate.c
 * @brief System Config Migrations
 *
 * Config migrations happen on JSON data, which are called during any deserialization operation to
 * ensure an old configuration file is compatible with any changes to the config datastructure or
 * function.
 *
 * Please define each migration as `void migrate_to_X(cJSON* root)` where X is your new version.
 * Additionally, be sure to update the current version macro in the config header file alongside the
 * base struct.
 *
 * Please note: Migrations are NOT required if you are adding a new configuration option, or
 * removing an option. The only use case for a migration is if you are renaming an option and wish
 * to preserve the value, or if you are changing the function of an option and need to reprocess it
 * (such as changing units).
 *
 * Please note that the JSON root passed into this may be a partial structure, and so you should
 * only operate on keys that you check to be present.
 *
 */

#include "config.h"
#include "config_defs.h"
#include "util/update_feed.h"
#include <stdio.h>
#include <string.h>

migration_result_t migrate_to_1(cJSON* root) {
    // noop
    return MIGRATION_COMPLETE;
}

migration_result_t migrate_to_2(cJSON* root) {
    // noop (legacy migration removed in v1.3.0)
    return MIGRATION_COMPLETE;
}

/**
 * Remove clench detector and post-orgasm torture config keys (features removed in v1.3.0).
 */
migration_result_t migrate_to_3(cJSON* root) {
    // Clench detector keys
    cJSON_DeleteItemFromObject(root, "clench_pressure_sensitivity");
    cJSON_DeleteItemFromObject(root, "max_clench_duration_ms");
    cJSON_DeleteItemFromObject(root, "clench_time_to_orgasm_ms");
    cJSON_DeleteItemFromObject(root, "clench_time_threshold_ms");
    cJSON_DeleteItemFromObject(root, "clench_detector_in_edging");
    cJSON_DeleteItemFromObject(root, "clench_threshold_2_orgasm");

    // Post-orgasm torture keys
    cJSON_DeleteItemFromObject(root, "use_post_orgasm");
    cJSON_DeleteItemFromObject(root, "auto_edging_duration_minutes");
    cJSON_DeleteItemFromObject(root, "post_orgasm_duration_seconds");
    cJSON_DeleteItemFromObject(root, "edge_menu_lock");
    cJSON_DeleteItemFromObject(root, "post_orgasm_menu_lock");

    return MIGRATION_COMPLETE;
}

// Give a number to the setting that took over from old_key, unless the file has that one already.
// old_key is gone afterwards either way.
static void _carry_number(cJSON* root, const char* old_key, const char* new_key) {
    cJSON* old = cJSON_GetObjectItem(root, old_key);
    if (cJSON_IsNumber(old) && !cJSON_HasObjectItem(root, new_key)) {
        cJSON_AddItemToObject(root, new_key, cJSON_CreateNumber(old->valuedouble));
    }
    cJSON_DeleteItemFromObject(root, old_key);
}

/**
 * Edge timing and random delay keys of 0.x to 1.2.0, replaced in v1.3.0. The settings that replaced
 * them mean the same, in the same units (0.6.4 and 1.2.0: milliseconds, and a speed of 0-255), so
 * they get the values. The range check follows, as for any file: the hold-off is at most
 * AROUSAL_HOLDOFF_MS_MAX, and Motor Min Speed is lowered to Motor Max Speed.
 */
migration_result_t migrate_to_4(cJSON* root) {
    _carry_number(root, "motor_start_speed", "motor_min_speed");
    _carry_number(root, "edge_delay", "cooldown_delay_ms");
    _carry_number(root, "max_additional_delay", "cooldown_random_ms");
    _carry_number(root, "minimum_on_time", "arousal_holdoff_ms");

    return MIGRATION_COMPLETE;
}

/**
 * Point devices still using the upstream Maus-Tec update service at this fork's update feed.
 * Only the exact old default is replaced; a custom remote_update_url is left alone.
 */
migration_result_t migrate_to_5(cJSON* root) {
    cJSON* url = cJSON_GetObjectItem(root, "remote_update_url");

    if (cJSON_IsString(url) && url->valuestring != NULL &&
        !strcmp(url->valuestring, LEGACY_REMOTE_UPDATE_URL)) {
        cJSON_ReplaceItemInObject(root, "remote_update_url", cJSON_CreateString(REMOTE_UPDATE_URL));
    }

    return MIGRATION_COMPLETE;
}

/**
 * remote_update_url `from` and its "/test" become REMOTE_UPDATE_URL and its beta channel. Only those
 * two exact strings, with or without one trailing slash. True if it was replaced.
 */
static bool _move_address(cJSON* root, const char* from) {
    static const struct {
        const char* old;
        const char* suffix;
    } ends[] = { { "", "" }, { "/", "" }, { "/test", UPDATE_BETA_SUFFIX }, { "/test/", UPDATE_BETA_SUFFIX } };
    cJSON* url = cJSON_GetObjectItem(root, "remote_update_url");
    size_t len = strlen(from);

    if (!cJSON_IsString(url) || url->valuestring == NULL) return false;
    if (strncmp(url->valuestring, from, len) != 0) return false;
    for (size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++) {
        if (strcmp(url->valuestring + len, ends[i].old) != 0) continue;
        char next[128];
        snprintf(next, sizeof(next), "%s%s", REMOTE_UPDATE_URL, ends[i].suffix);
        cJSON* item = cJSON_CreateString(next);
        if (item == NULL) return false; // no memory: the old address still works
        cJSON_ReplaceItemInObject(root, "remote_update_url", item);
        return true;
    }
    return false;
}

/**
 * Point devices at this fork's feed under its new address: the repository was renamed, and GitHub
 * Pages does not redirect, so 2.1.0's default (and its test channel) no longer serve updates.
 * Only those two exact strings are replaced, with or without one trailing slash; any other value,
 * an empty one (update checks off) included, is left alone.
 */
migration_result_t migrate_to_6(cJSON* root) {
    _move_address(root, FORMER_REMOTE_UPDATE_URL);

    return MIGRATION_COMPLETE;
}

bool config_move_update_address(cJSON* root) {
    return _move_address(root, REMOTE_UPDATE_SITE);
}

migration_result_t config_system_migrate(cJSON* root) {
    START_MIGRATION();

    // List all migration calls below, in numeric order:
    MIGRATE(1);
    MIGRATE(2);
    MIGRATE(3);
    MIGRATE(4);
    MIGRATE(5);
    MIGRATE(6);

    END_MIGRATION();
}