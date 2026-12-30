#include "config.h"
#include "menus/common.h"
#include "menus/plugin_update_menu.h"
#include "esp_log.h"
#include "ui/input.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "update_manager.h"
#include "update_session.h"
#include "util/i18n.h"
#include "util/update_feed.h"
#include <stdio.h>
#include <string.h>

static const char* TAG = "update_menu";

static void on_update_progress(um_progress_event_t evt, int current, int total, void* arg) {
    (void)arg;
    switch (evt) {
    case UM_PROG_PREFLIGHT_DONE: {
        ui_toast_blocking("%s", _("Installing..."));
        break;
    }

    case UM_PROG_PAYLOAD_DATA: {
        ui_toast_set_progress(current, total);
        break;
    }

    case UM_PROG_PAYLOAD_DONE: {
        ui_toast_blocking("%s", _("Verifying..."));
        break;
    }

    default: return;
    }
}

static void on_install(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    if (!update_session_is(UPDATE_BY_MENU)) return;
    ui_toast_blocking("%s", _("Preparing..."));
    esp_err_t err;
    if (item->arg) {
        err = update_manager_update_from_storage(item->arg, on_update_progress, NULL);
    } else {
        err = update_manager_update_from_web(on_update_progress, NULL, NULL);
    }
    if (err != ESP_OK) {
        ui_toast(_("Failed: %s\nRetry or BACK to resume."), esp_err_to_name(err));
        return;
    }

    ui_toast_blocking("%s", _("Update successful.\nRestarting..."));
    update_session_restart();
}

static void on_local_update_found(const um_update_info_t* info, void* arg) {
    ui_menu_t* m = (ui_menu_t*)arg;
    char label[UI_MENU_TITLE_MAX] = "SD: ";
    strlcat(label, info->version, UI_MENU_TITLE_MAX);

    char* path = strdup(info->path);
    if (!path) {
        ESP_LOGE(TAG, "Unable to allocate SD update path");
        return;
    }
    ui_menu_item_t* item = ui_menu_add_item(m, label, on_install, path);
    if (!item) {
        free(path);
        return;
    }
    item->freer = free;
}

static void prepare_update(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    if (!menu_prepare_update(UPDATE_BY_MENU, NULL)) return;
    ui_menu_clear(m);

    um_update_status_t online_status = UM_UPDATE_NOT_CHECKED;
    um_update_status_t local_status = UM_UPDATE_NOT_CHECKED;

    menu_toast_wait(_("Checking for updates..."));
    online_status = update_manager_check_online_updates();

    if (online_status == UM_UPDATE_AVAILABLE) {
        ui_menu_add_item(m, _("Update via Internet"), on_install, NULL);
    }

    local_status = update_manager_list_local_updates(on_local_update_found, (void*)m);

    if (online_status != UM_UPDATE_AVAILABLE && local_status != UM_UPDATE_AVAILABLE) {
        // Not checked: the online check failed (no Wi-Fi, no answer, a feed it cannot read).
        ui_toast(
            "%s", online_status == UM_UPDATE_NOT_CHECKED
                      ? _("Online check failed.\nNone on the SD card.")
                      : _("No updates found.")
        );
        return;
    }

    ui_toast_clear();
}

// Beta Updates is no setting of its own: it is which of the project's two addresses
// remote_update_url holds. Read afresh each time the menu opens (the web page can change it too).
static bool beta_updates;

static void on_beta_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (!final) return;
    char url[128];
    snprintf(url, sizeof(url), "%s%s", REMOTE_UPDATE_URL, value ? UPDATE_BETA_SUFFIX : "");
    set_config_value("remote_update_url", url, NULL);
    beta_updates = update_feed_channel(Config.remote_update_url, REMOTE_UPDATE_URL) == UPDATE_CHANNEL_BETA;
    if (beta_updates != (value != 0)) {
        ui_toast("%s", _("Not changed:\nlow memory."));
        return;
    }
    on_config_save(value, final, arg);
}

static const ui_input_toggle_t BETA_UPDATES_INPUT = {
    ToggleInputValues("Beta Updates", &beta_updates, on_beta_save),
    .input.help = "Also offer versions that are still being tested. They can have faults. "
                  "When you turn this off, you keep your version until a newer final one is out.",
};

static void add_beta_row(const ui_menu_t* m) {
    update_channel_t channel = update_feed_channel(Config.remote_update_url, REMOTE_UPDATE_URL);
    beta_updates = channel == UPDATE_CHANNEL_BETA;
    ui_menu_item_t* item = ui_menu_add_input(m, (ui_input_t*)&BETA_UPDATES_INPUT);
    if (item == NULL || channel == UPDATE_CHANNEL_STABLE || channel == UPDATE_CHANNEL_BETA) return;
    // An address the user set, or cleared to turn online updates off, is not overwritten from here.
    item->on_select = NULL;
    item->why_disabled = channel == UPDATE_CHANNEL_OFF ? _("Online updates are\nturned off.")
                                                       : _("Your own update\naddress is set.");
}

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    // Selecting it first stops the motor and accessories and saves a recording (prepare_update).
    ui_menu_add_item(m, _("Check for Updates"), prepare_update, NULL);
    ui_menu_add_item(m, _("Update Plugins"), plugin_update_menu_select, NULL);
    add_beta_row(m);
}

static void on_close(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    update_session_end(UPDATE_BY_MENU);
    plugin_update_menu_close();
}

DYNAMIC_MENU_BASE(UPDATE_MENU, "Update", on_open, .on_close = on_close);
