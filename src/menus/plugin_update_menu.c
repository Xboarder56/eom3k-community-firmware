#include "menus/plugin_update_menu.h"
#include "actions/http.h"
#include "api/broadcast.h"
#include "api/index.h"
#include "data_logger.h"
#include "eom-hal.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "menus/common.h"
#include "orgasm_control.h"
#include "system/action_manager.h"
#include "system/plugin_update.h"
#include "ui/control_lock.h"
#include "ui/toast.h"
#include "update_session.h"
#include "util/i18n.h"
#include "util/plugin_title.h"
#include "version.h"
#include "wifi_manager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* TAG = "plugin_update_menu";

#define TITLE_MAX 32

// The installed plugins, with what the list says of each, from the moment it was read until the
// menu closes. Names of its own: a plugin that is replaced takes its texts with it.
typedef struct {
    char name[TRANSFER_PLUGIN_NAME_MAX + 1];
    char title[TITLE_MAX + 1];
    char from[TRANSFER_PLUGIN_VERSION_MAX + 1];
} own_t;
static struct {
    size_t count;
    own_t* own;
    plugin_update_item_t* items;
} found;

void plugin_update_menu_close(void) {
    free(found.own);
    free(found.items);
    memset(&found, 0, sizeof(found));
}

static bool _has_permission(const void* plugin, const char* permission) {
    return mta_check_permission((mta_plugin_t*)plugin, permission);
}

/** Notes the installed plugins. Not one that pluginRemove has turned off: it stays off. */
static bool note_installed(void) {
    plugin_update_menu_close();
    size_t count = action_manager_get_plugin_count();
    found.own = calloc(count, sizeof(own_t));
    found.items = calloc(count, sizeof(plugin_update_item_t));
    if (found.own == NULL || found.items == NULL) return false;

    for (size_t i = 0; i < count; i++) {
        mta_plugin_t* plugin = action_manager_get_plugin(i);
        const char* name = mta_plugin_get_name(plugin);
        if (name == NULL || strlen(name) > TRANSFER_PLUGIN_NAME_MAX) continue;
        if (action_manager_plugin_removed(plugin)) continue;

        const plugin_about_t* about = action_manager_get_plugin_about(plugin);
        own_t* own = &found.own[found.count];
        snprintf(own->name, sizeof(own->name), "%s", name);
        const char* title = plugin_title(mta_plugin_get_display_name(plugin), name);
        snprintf(own->title, sizeof(own->title), "%s", title);
        snprintf(own->from, sizeof(own->from), "%s", about->version);
        found.items[found.count++] = (plugin_update_item_t){
            .name = own->name,
            .title = own->title,
            .version = own->from,
            // Until the plugins are loaded these stay where they are: only this task replaces one.
            .path = action_manager_get_plugin_path(name),
            .warning_id = about->warning_id,
            .plugin = plugin,
        };
    }
    return true;
}

// ---- what may be going on ----

static const char* refusal;

/** Update mode would end it: say so instead. NULL if nothing is going on. */
static bool something_runs(void) {
    if (orgasm_control_session_running()) {
        refusal = _("Stop the motor or\nsession first.");
    } else if (data_logger_is_recording() || data_logger_file_open()) {
        refusal = _("Stop the recording\nfirst.");
    } else if (control_lock_is_locked()) {
        refusal = _("The controls are\nlocked.");
    } else if (api_plugin_install_active() || action_manager_live_busy()) {
        refusal = _("A plugin is being\ninstalled.");
    } else {
        refusal = NULL;
    }
    return refusal != NULL;
}

static bool memory_ok(void) {
    size_t free_heap = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "Free heap %u, largest block %u", (unsigned)free_heap, (unsigned)largest);
    if (free_heap >= PLUGIN_UPDATE_MIN_FREE && largest >= PLUGIN_UPDATE_MIN_BLOCK) return true;
    ui_toast("%s", _("Low memory.\nRestart the device\nand try again."));
    return false;
}

static const char* error_text(plugin_update_error_t err) {
    switch (err) {
    case PLUGIN_UPDATE_NO_MEMORY: return _("Low memory.");
    case PLUGIN_UPDATE_NO_ANSWER: return _("No answer from\nGitHub.");
    case PLUGIN_UPDATE_REFUSED: return _("Not found on\nGitHub.");
    case PLUGIN_UPDATE_NEWER: return _("Update the\nfirmware first.");
    case PLUGIN_UPDATE_CARD: return _("The SD card could\nnot be written.");
    default: return _("Damaged download.");
    }
}

// ---- the rows ----

static void on_item(const ui_menu_t* m, const ui_menu_item_t* row, UI_MENU_ARG_TYPE arg) {
    const plugin_update_item_t* item = row->arg;

    switch (item->state) {
    case PLUGIN_UPDATE_READY:
        ui_toast("%s\n%s -> %s", item->title, item->version, item->to);
        break;
    case PLUGIN_UPDATE_ASKS_MORE:
        // Four lines: what fits the screen without turning the knob.
        ui_toast(
            "%s\n%s\n%s\n%s", item->title, _("asks for more:"), item->detail, _("Use the web page.")
        );
        break;
    case PLUGIN_UPDATE_NEW_WARNING:
        ui_toast("%s\n%s\n%s", item->title, _("has a new warning."), _("Use the web page."));
        break;
    case PLUGIN_UPDATE_FIRMWARE:
        ui_toast("%s %s\n%s\n%s", item->title, item->to, _("needs firmware"), item->detail);
        break;
    case PLUGIN_UPDATE_RUNNING:
        ui_toast("%s %s\n%s", item->title, item->to, _("runs now."));
        break;
    case PLUGIN_UPDATE_AT_RESTART:
        ui_toast("%s %s\n%s", item->title, item->to, _("runs after the\nnext restart."));
        break;
    case PLUGIN_UPDATE_FAILED:
        ui_toast("%s\n%s\n%s", item->title, _("not updated:"), error_text(item->error));
        break;
    default: ui_toast("%s\n%s", item->title, _("not tried.")); break;
    }
}

static void add_row(const ui_menu_t* m, const char* before, plugin_update_item_t* item, bool to) {
    char label[UI_MENU_TITLE_MAX];
    snprintf(
        label, sizeof(label), "%s%s%s%s", before, item->title, to ? " " : "", to ? item->to : ""
    );
    ui_menu_add_item(m, label, on_item, item);
}

static void on_restart(const ui_menu_t* m, const ui_menu_item_t* row, UI_MENU_ARG_TYPE arg) {
    if (!update_session_is(UPDATE_BY_MENU)) return;
    ui_toast_blocking("%s", _("Restarting..."));
    update_session_restart();
}

// ---- the update ----

static size_t total, now_at, last_shown;

static void on_progress(size_t at, uint32_t received, uint32_t size) {
    if (at != last_shown) {
        last_shown = at;
        now_at++;
        ui_toast_blocking(
            "%s %d/%d\n%s", _("Updating"), (int)now_at, (int)total, found.items[at].title
        );
    }
    ui_toast_set_progress((int)received, (int)size);
}

/**
 * The new file is in place: into the running device, or at the next start. In a frame of its own: its
 * request is not on the stack below the HTTPS connection.
 */
static __attribute__((noinline)) void load(plugin_update_item_t* item) {
    ui_toast_blocking("%s\n%s", _("Loading"), item->title);
    plugin_live_job_t job = { .size = item->size };
    snprintf(job.path, sizeof(job.path), "%s", item->path);
    snprintf(job.name, sizeof(job.name), "%s", item->name);
    snprintf(job.version, sizeof(job.version), "%s", item->to);
    // The plugin they belong to goes.
    item->path = item->warning_id = NULL;
    item->plugin = NULL;

    plugin_live_report_t report = { .result = PLUGIN_LIVE_LOAD_FAILED };
    action_manager_load_here(&job, &report);
    bool loaded = report.result == PLUGIN_LIVE_LOADED;
    item->state = loaded ? PLUGIN_UPDATE_RUNNING : PLUGIN_UPDATE_AT_RESTART;
    api_broadcast_plugin_installed(job.name, job.version, job.size, loaded);
}

static void on_update(const ui_menu_t* m, const ui_menu_item_t* row, UI_MENU_ARG_TYPE arg) {
    if (!update_session_is(UPDATE_BY_MENU) || !memory_ok()) return;

    const plugin_update_env_t env = {
        .mount = eom_hal_get_sd_mount_point(),
        .firmware = EOM_VERSION + (EOM_VERSION[0] == 'v'),
        .has_permission = _has_permission,
        .progress = on_progress,
    };
    now_at = 0;
    last_shown = SIZE_MAX;
    // One HTTPS connection for all files, which is closed again when this returns: loading them
    // has its memory.
    plugin_update_run(&env, found.items, found.count);
    for (size_t i = 0; i < found.count; i++) {
        if (found.items[i].state == PLUGIN_UPDATE_PLACED) load(&found.items[i]);
    }

    int running = 0, waiting = 0, failed = 0;
    ui_menu_clear(m);
    for (size_t i = 0; i < found.count; i++) {
        plugin_update_item_t* item = &found.items[i];
        switch (item->state) {
        case PLUGIN_UPDATE_NONE: break;
        case PLUGIN_UPDATE_RUNNING:
            running++;
            add_row(m, "", item, true);
            break;
        case PLUGIN_UPDATE_AT_RESTART:
            waiting++;
            add_row(m, "", item, true);
            break;
        default:
            failed++;
            add_row(m, "! ", item, false);
        }
    }
    if (waiting > 0) ui_menu_add_item(m, _("Restart now"), on_restart, NULL);

    ui_toast("%s %d", _("Updated:"), running + waiting);
    if (waiting > 0) ui_toast_append("%s %d", _("After a restart:"), waiting);
    if (failed > 0) ui_toast_append("%s %d", _("Not updated:"), failed);
}

void plugin_update_menu_select(
    const ui_menu_t* m, const ui_menu_item_t* row, UI_MENU_ARG_TYPE arg
) {
    if (action_manager_get_plugin_count() == 0) {
        ui_toast("%s", _("No plugins loaded"));
        return;
    }
    if (eom_hal_get_sd_size_bytes() <= 0) {
        ui_toast("%s", _("No SD card."));
        return;
    }
    if (wifi_manager_get_status() != WIFI_MANAGER_CONNECTED) {
        ui_toast("%s", _("No Wi-Fi."));
        return;
    }
    if (!menu_prepare_update(UPDATE_BY_MENU, something_runs)) {
        if (refusal != NULL) ui_toast("%s", refusal);
        return;
    }
    if (!memory_ok()) return;

    menu_toast_wait(_("Getting the list..."));
    // A plugin's own HTTPS request may still be under way: one such connection at a time.
    action_http_wait_tls_idle(10000);
    const plugin_update_env_t env = {
        .mount = eom_hal_get_sd_mount_point(),
        .firmware = EOM_VERSION + (EOM_VERSION[0] == 'v'),
        .has_permission = _has_permission,
    };
    plugin_update_error_t err = note_installed()
                                    ? plugin_update_check(&env, found.items, found.count)
                                    : PLUGIN_UPDATE_NO_MEMORY;
    if (err != PLUGIN_UPDATE_OK) {
        ui_toast("%s", error_text(err));
        return;
    }

    size_t held = 0;
    total = 0;
    for (size_t i = 0; i < found.count; i++) {
        if (found.items[i].state == PLUGIN_UPDATE_READY) total++;
        else if (found.items[i].state != PLUGIN_UPDATE_NONE) held++;
    }
    ui_menu_clear(m);
    if (total > 0) {
        char label[UI_MENU_TITLE_MAX];
        snprintf(label, sizeof(label), "%s (%d)", _("Update now"), (int)total);
        ui_menu_add_item(m, label, on_update, NULL);
    }
    for (size_t i = 0; i < found.count; i++) {
        plugin_update_item_t* item = &found.items[i];
        if (item->state == PLUGIN_UPDATE_READY) add_row(m, "", item, true);
        else if (item->state != PLUGIN_UPDATE_NONE) add_row(m, "! ", item, false);
    }
    if (total > 0) {
        ui_toast_clear();
    } else if (held > 0) {
        ui_toast("%s", _("No update here.\nSelect one to see\nwhy."));
    } else {
        ui_toast("%s", _("All plugins are\nup to date."));
    }
}
