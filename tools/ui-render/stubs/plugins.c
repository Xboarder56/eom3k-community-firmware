/* Pretend plugins, so Plugin Settings and a plugin's config menu can be drawn (host_plugins of
 * them; 0 unless a render state asks). "Example Plugin" has an int and a bool setting. Harness
 * data, not a real plugin. */
#include "host.h"
#include "system/action_manager.h"
#include <string.h>
#include "system/plugin_update.h"
#define FAKES 6
static int fake[FAKES];
static const char* const fake_names[FAKES] = { "Example Plugin", "No-Config Plugin", "DG-Lab Coyote 3", "Post-Orgasm Torture", "MagBound Lock", "SeriousKit Pulse" };
static int fake_int = 3; static bool fake_bool = true;
WEAK size_t action_manager_get_plugin_count(void) { return host_plugins; }
WEAK mta_plugin_t* action_manager_get_plugin(size_t i) { return i < FAKES ? (mta_plugin_t*)&fake[i] : NULL; }
WEAK const char* mta_plugin_get_display_name(mta_plugin_t* p) { return fake_names[(int*)p - fake]; }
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
/* Update > Update Plugins: what the project's list says of them, and how the run ends. */
WEAK const plugin_about_t* action_manager_get_plugin_about(const mta_plugin_t* p) { static const plugin_about_t a = { "0.9.1", "" }; return &a; }
int host_list_error;   /* plugin_update_error_t of the check */
int host_list_updates; /* 0: none newer; 1: some of each kind; 2: only ones that are not made here */
int host_run_ends;     /* 0: all placed; 1: the connection breaks at the second */
int host_loads_fail;   /* that many of the new files are not loaded now */
WEAK plugin_update_error_t plugin_update_check(const plugin_update_env_t* env, plugin_update_item_t* items, size_t count) {
    host_wait();
    static const struct { plugin_update_state_t state; const char* to; const char* detail; } list[FAKES] = {
        { PLUGIN_UPDATE_NONE, "", "" }, { PLUGIN_UPDATE_READY, "1.0.0", "" }, { PLUGIN_UPDATE_READY, "0.10.2-rc.1", "" },
        { PLUGIN_UPDATE_ASKS_MORE, "0.4.0", "arousal:write" }, { PLUGIN_UPDATE_NEW_WARNING, "0.4.0", "" }, { PLUGIN_UPDATE_FIRMWARE, "0.2.0", "2.1.4" } };
    if (host_list_error) return (plugin_update_error_t)host_list_error;
    for (size_t i = 0; i < count && host_list_updates; i++) {
        if (host_list_updates == 2 && list[i].state == PLUGIN_UPDATE_READY) continue;
        items[i].state = list[i].state; items[i].size = 8000;
        strlcpy(items[i].to, list[i].to, sizeof items[i].to); strlcpy(items[i].detail, list[i].detail, sizeof items[i].detail);
    }
    return PLUGIN_UPDATE_OK;
}
WEAK size_t plugin_update_run(const plugin_update_env_t* env, plugin_update_item_t* items, size_t count) {
    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        if (items[i].state != PLUGIN_UPDATE_READY) continue;
        env->progress(i, 0, items[i].size); env->progress(i, 5000, items[i].size); host_wait();
        if (host_run_ends && n) { items[i].state = PLUGIN_UPDATE_FAILED; items[i].error = PLUGIN_UPDATE_NO_ANSWER; continue; }
        items[i].state = PLUGIN_UPDATE_PLACED; n++;
    }
    return n;
}
WEAK void action_manager_load_here(const plugin_live_job_t* job, plugin_live_report_t* r) { r->result = host_loads_fail-- > 0 ? PLUGIN_LIVE_LOW_MEMORY : PLUGIN_LIVE_LOADED; }
