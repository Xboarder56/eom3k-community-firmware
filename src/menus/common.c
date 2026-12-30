#include "menus/common.h"
#include "bluetooth_manager.h"
#include "drivers/plugin_driver.h"
#include "orgasm_control.h"
#include "system/stop_report.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "update_session.h"
#include "util/i18n.h"

// The last menu_stop_before_wait() ended a session, and no message has said so yet. Main task.
static bool stopped_session;

void menu_stop_before_wait(void) {
    ui_inputs_wait();
    if (orgasm_control_session_running()) stopped_session = true;
    stop_report_before_wait();
    plugin_driver_wait_sent(1000);
}

void menu_toast_wait(const char* text) {
    if (stopped_session) {
        ui_toast_blocking("%s\n%s", _("Motor stopped, now in manual."), text);
    } else {
        ui_toast_blocking("%s", text);
    }
    stopped_session = false;
}

bool menu_disconnect_accessories(void) {
    if (!bluetooth_manager_has_connections()) return true;

    menu_toast_wait(_("Disconnecting accessories..."));
    bool done = bluetooth_manager_disconnect_all();
    ui_toast_clear();

    if (!done) ui_toast("%s", _("Couldn't disconnect accessories. Try again."));
    return done;
}

void menu_toast_bluetooth_start_failed(void) {
    switch (bluetooth_manager_start_error()) {
    case BLUETOOTH_START_LOW_MEMORY:
        ui_toast("%s", _("Bluetooth off:\nlow memory."));
        break;
    case BLUETOOTH_START_INIT_FAILED:
        ui_toast("%s", _("Bluetooth off:\nstart failed."));
        break;
    default:
        ui_toast("%s", _("Bluetooth off."));
        break;
    }
}

bool menu_prepare_update(update_session_owner_t who, bool (*refuse)(void)) {
    switch (update_session_prepare(who, refuse)) {
    case UPDATE_PREPARED: return true;
    case UPDATE_ACCESSORY_NO_ANSWER:
        ui_toast("%s", _("No accessory answer.\nUnplugged? Retry,\nor BACK to resume."));
        return false;
    case UPDATE_ACCESSORY_FAILED:
        ui_toast("%s", _("Accessory stop failed. Retry or BACK to resume."));
        return false;
    case UPDATE_RECORDING_SAVING:
        // "Recording stopped." replaces this message when it is; selecting the item again then
        // goes on (update mode is entered again, and leaving the menu leaves it, as after the
        // accessory refusals above).
        ui_toast("%s", _("Saving recording.\nRetry when stopped,\nor BACK to resume."));
        return false;
    case UPDATE_REFUSED:       // the caller's own reason
    case UPDATE_TOY_CONNECTED: // it has said so
        return false;
    default: ui_toast("%s", _("Device busy. Try again.")); return false;
    }
}
