#include "menus/common.h"
#include "bluetooth_manager.h"
#include "drivers/plugin_driver.h"
#include "orgasm_control.h"
#include "ui/toast.h"
#include "util/i18n.h"

void menu_stop_before_wait(void) {
    orgasm_control_stop_before_wait();
    plugin_driver_wait_sent(1000);
}

bool menu_disconnect_accessories(void) {
    if (!bluetooth_manager_has_connections()) return true;

    ui_toast_blocking("%s", _("Disconnecting accessories..."));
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
