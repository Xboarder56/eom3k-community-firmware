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

/**
 * Remove deprecated edge timing and random delay config keys (license review, v1.3.0).
 */
migration_result_t migrate_to_4(cJSON* root) {
    cJSON_DeleteItemFromObject(root, "motor_start_speed");
    cJSON_DeleteItemFromObject(root, "edge_delay");
    cJSON_DeleteItemFromObject(root, "max_additional_delay");
    cJSON_DeleteItemFromObject(root, "minimum_on_time");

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
 * Point devices at this fork's feed under its new address: the repository was renamed, and GitHub
 * Pages does not redirect, so 2.1.0's default (and its test channel) no longer serve updates.
 * Only those two exact strings are replaced, with or without one trailing slash; any other value,
 * an empty one (update checks off) included, is left alone.
 */
migration_result_t migrate_to_6(cJSON* root) {
    static const struct {
        const char* from;
        const char* suffix;
    } map[] = {
        { FORMER_REMOTE_UPDATE_URL, "" },
        { FORMER_REMOTE_UPDATE_URL "/", "" },
        { FORMER_REMOTE_UPDATE_URL "/test", "/test" },
        { FORMER_REMOTE_UPDATE_URL "/test/", "/test" },
    };
    cJSON* url = cJSON_GetObjectItem(root, "remote_update_url");

    if (!cJSON_IsString(url) || url->valuestring == NULL) return MIGRATION_COMPLETE;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strcmp(url->valuestring, map[i].from) != 0) continue;
        char next[128];
        snprintf(next, sizeof(next), "%s%s", REMOTE_UPDATE_URL, map[i].suffix);
        cJSON_ReplaceItemInObject(root, "remote_update_url", cJSON_CreateString(next));
        break;
    }

    return MIGRATION_COMPLETE;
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