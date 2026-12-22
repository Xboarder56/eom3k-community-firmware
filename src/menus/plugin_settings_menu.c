#include "eom-hal.h"
#include "menus/index.h"
#include "system/action_manager.h"
#include "system/plugin_config_remote.h"
#include "ui/input_helpers.h"
#include "ui/menu.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include "util/plugin_config.h"
#include "util/plugin_title.h"
#include <esp_log.h>
#include <stdlib.h>
#include <string.h>

static const char* TAG = "menu:plugin_settings";

// Static storage for plugin config menu (non-const so title can be modified)
static void on_plugin_config_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg);
static ui_menu_item_list_t PLUGIN_CONFIG_MENU_CONTAINER = { .first = NULL, .count = 0 };
static ui_menu_t PLUGIN_CONFIG_MENU = {
    .title = "",
    .flags = { .translate_title = 1 },
    .on_open = on_plugin_config_open,
    .on_close = NULL,
    .dynamic_items = &PLUGIN_CONFIG_MENU_CONTAINER,
    .static_items = {},
};

// Static storage for plugin config input, populated on-demand in the select callback.
static ui_input_any_t _plugin_config_input;
static ui_input_value_any_t _plugin_config_value;

// Input field definition for menu item context pointer
typedef struct {
    mta_plugin_t* plugin;
    char field_name[64];
    mta_config_type_t type;
    int min;
    int max;
    bool has_min;
    bool has_max;
    int default_int; // schema default (int fields)
} config_field_context_t;

/**
 * @brief Generic save callback for config fields, updates plugin state and saves to SD card.
 *
 * @param value
 * @param arg
 */
static void on_config_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (!final) return;

    config_field_context_t* ctx = (config_field_context_t*)arg;
    if (!ctx || !ctx->plugin) {
        ESP_LOGE(TAG, "on_config_save: invalid context or plugin");
        return;
    }

    // The same change as pluginConfigSet (system/plugin_config_remote.h): under the plugin's lock,
    // put back whole if it cannot be completed, and turning off the plugin that has the motor
    // stops it.
    cJSON* values = cJSON_CreateObject();
    bool added = false;
    switch (ctx->type) {
    case MTA_CONFIG_TYPE_BOOL:
        added = values != NULL && cJSON_AddBoolToObject(values, ctx->field_name, value != 0) != NULL;
        break;
    case MTA_CONFIG_TYPE_INT:
        added = values != NULL &&
                cJSON_AddNumberToObject(values, ctx->field_name, (double)value) != NULL;
        break;
    default:
        ESP_LOGW(TAG, "on_config_save: unsupported config type %d", ctx->type);
        cJSON_Delete(values);
        return;
    }
    if (!added) {
        cJSON_Delete(values);
        ui_toast(_("Update failed"));
        return;
    }

    ESP_LOGD(
        TAG,
        "Saving config field '%s' for plugin '%s'",
        ctx->field_name,
        mta_plugin_get_name(ctx->plugin)
    );

    // No SD card: as before, the value is used until the next restart and the card writer says
    // "Save failed".
    plugin_config_report_t report;
    plugin_config_change(ctx->plugin, values, false, false, &report);
    cJSON_Delete(values);

    switch (report.result) {
    case PLUGIN_CONFIG_OK:
        ESP_LOGD(TAG, "Saved config field '%s'", ctx->field_name);
        // Written in the background: "Save failed" replaces this if that goes wrong, and comes by
        // itself without a card.
        if (eom_hal_get_sd_size_bytes() > 0) ui_toast(_("Saved!"));
        break;
    case PLUGIN_CONFIG_SAVE_FAILED:
        ESP_LOGE(TAG, "Failed to save plugin config to SD card");
        ui_toast(_("Save failed"));
        break;
    case PLUGIN_CONFIG_BUSY:
        ESP_LOGW(TAG, "Plugin busy: field '%s' not changed", ctx->field_name);
        ui_toast(_("Plugin busy"));
        break;
    default:
        ESP_LOGE(TAG, "Failed to set field '%s' (%d)", ctx->field_name, report.result);
        ui_toast(_("Update failed"));
        break;
    }
}

/**
 * @brief Plugin setting select callback, creates an input field based on the setting type.
 *
 * @param m
 * @param item
 * @param menu_arg
 */
static void
on_config_field_select(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE menu_arg) {
    config_field_context_t* ctx = (config_field_context_t*)item->arg;
    if (!ctx || !ctx->plugin) {
        ESP_LOGE(TAG, "on_config_field_select: invalid context or plugin");
        return;
    }

    mta_config_value_t current_value;
    if (!plugin_config_read_value(ctx->plugin, ctx->field_name, &current_value)) {
        ESP_LOGE(TAG, "Failed to get config value for field '%s'", ctx->field_name);
        ui_toast(_("Plugin busy"));
        return;
    }

    ESP_LOGD(TAG, "Opening input for field '%s', type %d", ctx->field_name, ctx->type);

    // Common fields
    _plugin_config_input.base.title = item->label;
    _plugin_config_input.base.help = NULL; // TODO: Store in ctx if needed
    _plugin_config_input.base.flags.translate_title = 0;

    // Set type-specific fields
    switch (ctx->type) {
    case MTA_CONFIG_TYPE_BOOL:
        _plugin_config_input.base.type = INPUT_TYPE_TOGGLE;
        _plugin_config_value.bool_val = current_value.value.bool_value;

        _plugin_config_input.toggle.value = &_plugin_config_value.bool_val;
        _plugin_config_input.toggle.on_save = on_config_save;
        break;

    case MTA_CONFIG_TYPE_INT:
        _plugin_config_input.base.type = INPUT_TYPE_NUMERIC;
        _plugin_config_value.int_val = current_value.value.int_value;

        _plugin_config_input.numeric.unit = "";
        _plugin_config_input.numeric.value = &_plugin_config_value.int_val;
        // A plugin whose default (or saved value) lies outside its own declared range would
        // otherwise trap the setting: the first turn snaps it to the bound and the default can
        // never be reached again (lovense-driver: max_level default 20, max 5). The range is
        // widened to include both, as pluginConfigSet checks it (util/plugin_config.h).
        int lo, hi;
        plugin_config_int_range(
            ctx->has_min, ctx->min, ctx->has_max, ctx->max, ctx->default_int,
            current_value.value.int_value, &lo, &hi
        );

        if (lo != (ctx->has_min ? ctx->min : INT_MIN) || hi != (ctx->has_max ? ctx->max : INT_MAX)) {
            ESP_LOGW(
                TAG, "Field '%s': declared range [%d, %d] excludes default/current; using [%d, %d]",
                ctx->field_name, ctx->min, ctx->max, lo, hi
            );
        }

        _plugin_config_input.numeric.min = lo;
        _plugin_config_input.numeric.max = hi;
        _plugin_config_input.numeric.step = 1;
        _plugin_config_input.numeric.on_save = on_config_save;
        _plugin_config_input.numeric.chart_getter = NULL;
        break;

    case MTA_CONFIG_TYPE_STRING:
        // TODO: Text input not yet implemented
        ESP_LOGW(TAG, "Text input not yet implemented for field '%s'", ctx->field_name);
        ui_toast("%s", _("Text input not supported"));
        return;
    }

    ESP_LOGD(TAG, "Opening input for field '%s'", ctx->field_name);
    ui_open_input(&_plugin_config_input.base, ctx);
}

// The settings found by the MTA iterator, added to the menu once the plugin's lock is given back
// (ui_menu_add_item takes the menu's own lock). The labels are the schema's, kept with the plugin.
#define POPULATE_FIELDS_MAX 32
typedef struct {
    mta_plugin_t* plugin;
    size_t count;
    config_field_context_t* fields[POPULATE_FIELDS_MAX];
    const char* labels[POPULATE_FIELDS_MAX];
} populate_context_t;

/**
 * Called by the MTA iterator for each config field, under the plugin's lock: notes it only.
 */
static void populate_config_field(const mta_config_field_info_t* field_info, void* user_data) {
    populate_context_t* ctx = (populate_context_t*)user_data;
    if (ctx->count >= POPULATE_FIELDS_MAX) {
        ESP_LOGW(TAG, "Too many config fields: '%s' left out", field_info->field_name);
        return;
    }

    // Allocate config item context
    config_field_context_t* field_ctx =
        (config_field_context_t*)malloc(sizeof(config_field_context_t));
    if (!field_ctx) {
        ESP_LOGE(TAG, "Failed to allocate context for field '%s'", field_info->field_name);
        return;
    }

    field_ctx->plugin = ctx->plugin;
    strncpy(field_ctx->field_name, field_info->field_name, sizeof(field_ctx->field_name) - 1);
    field_ctx->field_name[sizeof(field_ctx->field_name) - 1] = '\0';
    field_ctx->type = field_info->type;
    field_ctx->min = field_info->min;
    field_ctx->max = field_info->max;
    field_ctx->has_min = field_info->has_min;
    field_ctx->has_max = field_info->has_max;
    field_ctx->default_int = field_info->default_value.type == MTA_CONFIG_TYPE_INT
                                 ? field_info->default_value.value.int_value
                                 : 0;

    ctx->labels[ctx->count] = field_info->label ? field_info->label : field_info->field_name;
    ctx->fields[ctx->count++] = field_ctx;
}

static void on_plugin_config_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    mta_plugin_t* plugin = (mta_plugin_t*)arg;
    if (!plugin) {
        ESP_LOGE(TAG, "on_plugin_config_open: plugin is NULL");
        return;
    }

    const char* plugin_name =
        plugin_title(mta_plugin_get_display_name(plugin), mta_plugin_get_name(plugin));
    if (plugin_name[0] != '\0') {
        ESP_LOGI(TAG, "Opening config menu for plugin: %s", plugin_name);
        // Safe to write to title since PLUGIN_CONFIG_MENU is non-const
        snprintf(PLUGIN_CONFIG_MENU.title, UI_MENU_TITLE_MAX, "%s Config", plugin_name);
    }

    populate_context_t* ctx = calloc(1, sizeof(populate_context_t));
    if (ctx == NULL) {
        ui_toast(_("Update failed"));
        return;
    }
    ctx->plugin = plugin;
    if (!plugin_config_iterate(plugin, populate_config_field, ctx)) ui_toast(_("Plugin busy"));

    for (size_t i = 0; i < ctx->count; i++) {
        ESP_LOGD(TAG, "Adding config field '%s' (type %d)", ctx->fields[i]->field_name, ctx->fields[i]->type);
        ui_menu_item_t* item =
            ui_menu_add_item(m, ctx->labels[i], on_config_field_select, ctx->fields[i]);
        if (item) {
            item->freer = free; // Auto-cleanup context
            strncpy(item->select_str, _("EDIT"), UI_BUTTON_STR_MAX);
        } else {
            free(ctx->fields[i]);
        }
    }
    free(ctx);
}

static void on_plugin_select(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    mta_plugin_t* plugin = (mta_plugin_t*)item->arg;
    if (!plugin) {
        ESP_LOGE(TAG, "on_plugin_select: plugin is NULL");
        return;
    }

    if (!mta_plugin_has_config_schema(plugin)) {
        ui_toast("%s", _("No config available"));
        return;
    }

    ESP_LOGI(TAG, "Opening config for plugin: %s", mta_plugin_get_name(plugin));
    ui_open_menu(&PLUGIN_CONFIG_MENU, plugin);
}

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    size_t count = action_manager_get_plugin_count();

    ESP_LOGI(TAG, "Opening plugin settings menu, %zu plugins available", count);

    if (count == 0) {
        ESP_LOGW(TAG, "No plugins loaded");
        ui_toast("%s", _("No plugins loaded"));
        ui_close_menu();
        return;
    }

    for (size_t i = 0; i < count; i++) {
        mta_plugin_t* plugin = action_manager_get_plugin(i);
        const char* name =
            plugin_title(mta_plugin_get_display_name(plugin), mta_plugin_get_name(plugin));

        if (name[0] != '\0') {
            ESP_LOGD(TAG, "Adding plugin to menu: %s", name);
            ui_menu_item_t* item = ui_menu_add_item(m, name, on_plugin_select, plugin);
            // A plugin with settings opens a submenu of them.
            if (item != NULL && mta_plugin_has_config_schema(plugin)) item->flags.opens_menu = 1;
        } else {
            ESP_LOGW(TAG, "Plugin %zu has no name", i);
        }
    }
}

DYNAMIC_MENU(PLUGIN_SETTINGS_MENU, "Plugin Settings", on_open);

bool plugin_settings_menu_close(void) {
    if (!ui_menu_is_open(&PLUGIN_SETTINGS_MENU) && !ui_menu_is_open(&PLUGIN_CONFIG_MENU) &&
        !ui_input_is_open(&_plugin_config_input.base)) {
        return false;
    }
    ui_close_all();
    return true;
}
