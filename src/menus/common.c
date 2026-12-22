#include "menus/common.h"
#include "bluetooth_manager.h"
#include "drivers/plugin_driver.h"
#include "orgasm_control.h"
#include "ui/toast.h"
#include "util/i18n.h"

// The last menu_stop_before_wait() ended a session, and no message has said so yet. Main task.
static bool stopped_session;

void menu_stop_before_wait(void) {
    if (orgasm_control_session_running()) stopped_session = true;
    orgasm_control_stop_before_wait();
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
