#include "menus/common.h"
#include "esp_log.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "update_manager.h"
#include "update_session.h"
#include "util/i18n.h"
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
    switch (update_session_prepare(UPDATE_BY_MENU, NULL)) {
    case UPDATE_PREPARED: break;
    case UPDATE_ACCESSORY_NO_ANSWER:
        ui_toast("%s", _("No accessory answer.\nUnplugged? Retry,\nor BACK to resume."));
        return;
    case UPDATE_ACCESSORY_FAILED:
        ui_toast("%s", _("Accessory stop failed. Retry or BACK to resume."));
        return;
    case UPDATE_RECORDING_SAVING:
        // "Recording stopped." replaces this message when it is; selecting the item again then
        // goes on (update mode is entered again, and leaving the menu leaves it, as after the
        // accessory refusals above).
        ui_toast("%s", _("Saving recording.\nRetry when stopped,\nor BACK to resume."));
        return;
    case UPDATE_TOY_CONNECTED: return; // it has said so
    default: ui_toast("%s", _("Device busy. Try again.")); return;
    }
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

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    // Selecting it first stops the motor and accessories and saves a recording (prepare_update).
    ui_menu_add_item(m, _("Check for Updates"), prepare_update, NULL);
}

static void on_close(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    update_session_end(UPDATE_BY_MENU);
}

DYNAMIC_MENU_BASE(UPDATE_MENU, "Update", on_open, .on_close = on_close);
