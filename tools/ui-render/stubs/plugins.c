/* Pretend plugins, so Plugin Settings and a plugin's config menu can be drawn (host_plugins of
 * them; 0 unless a render state asks). "Example Plugin" has an int and a bool setting. Harness
 * data, not a real plugin. */
#include "host.h"
#include "system/action_manager.h"
#include <string.h>
static int fake[2];
static int fake_int = 3; static bool fake_bool = true;
WEAK size_t action_manager_get_plugin_count(void) { return host_plugins; }
WEAK mta_plugin_t* action_manager_get_plugin(size_t i) { return i < 2 ? (mta_plugin_t*)&fake[i] : NULL; }
WEAK const char* mta_plugin_get_display_name(mta_plugin_t* p) { return p == (mta_plugin_t*)&fake[0] ? "Example Plugin" : "No-Config Plugin"; }
WEAK const char* mta_plugin_get_name(mta_plugin_t* p) { return mta_plugin_get_display_name(p); }
WEAK bool mta_plugin_has_config_schema(mta_plugin_t* p) { return p == (mta_plugin_t*)&fake[0]; }
WEAK void mta_plugin_iterate_config_fields(mta_plugin_t* p, mta_config_field_iterator_t it, void* ud) {
    mta_config_field_info_t a = { .field_name = "max_level", .type = MTA_CONFIG_TYPE_INT, .label = "Max Level", .min = 0, .max = 5, .has_min = true, .has_max = true };
    a.default_value.type = MTA_CONFIG_TYPE_INT; a.default_value.value.int_value = 3;
    mta_config_field_info_t b = { .field_name = "enabled", .type = MTA_CONFIG_TYPE_BOOL, .label = "Enabled" };
    b.default_value.type = MTA_CONFIG_TYPE_BOOL;
    it(&a, ud); it(&b, ud);
}
WEAK bool mta_plugin_get_config_value(mta_plugin_t* p, const char* f, mta_config_value_t* v) {
    if (!strcmp(f, "max_level")) { v->type = MTA_CONFIG_TYPE_INT; v->value.int_value = fake_int; }
    else { v->type = MTA_CONFIG_TYPE_BOOL; v->value.bool_value = fake_bool; }
    return true;
}
WEAK bool mta_plugin_set_config_value(mta_plugin_t* p, const char* f, const mta_config_value_t* v) { return true; }
WEAK bool action_manager_save_plugin_config(mta_plugin_t* p, void* ud) { return true; }
