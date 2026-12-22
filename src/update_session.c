#include "update_session.h"
#include "accessory_driver.h"
#include "bluetooth_manager.h"
#include "config.h"
#include "data_logger.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "menus/common.h"
#include "orgasm_control.h"
#include "system/event_manager.h"
#include "system/websocket_handler.h"
#include "ui/toast.h"
#include "update_mode.h"
#include "util/i18n.h"

// Whom update mode is on for. Main task.
static update_session_owner_t owner = UPDATE_BY_NOBODY;
// Bluetooth was stopped for this update and is started again when it ends.
static bool bt_paused;

update_prepared_t update_session_prepare(update_session_owner_t who, bool (*refuse)(void)) {
    if (owner != UPDATE_BY_NOBODY && owner != who) return UPDATE_BUSY;
    if (refuse != NULL && refuse()) return UPDATE_REFUSED;

    // Disconnecting accessories below blocks this task, so the control loop does not run
    // meanwhile: stop the motor and edging first, but only if there is anything to wait for, so a
    // refused update does not end a session for nothing.
    // Toys and wired accessories get speed 0 before the wait too.
    if (bluetooth_manager_has_connections()) menu_stop_before_wait();

    // Some BLE drivers run independent patterns. There is no shared stop/ack command, so
    // disconnect them; losing the link is what stops them. Each plugin's disconnect handler runs
    // on the plugin task, so this must finish before update mode pauses it. Pairing starts from
    // the main UI, on this task, so no new connection can start meanwhile. One that won't
    // disconnect: refuse (the helper says so), since Bluetooth must stop for the update.
    if (!menu_disconnect_accessories()) return UPDATE_TOY_CONNECTED;
    // A client can have started something in those seconds.
    if (refuse != NULL && refuse()) return UPDATE_REFUSED;
    // update_mode_enter() waits up to 2 s for background work (a WebSocket command, the plugin
    // task, a restart) and the buttons are not read meanwhile: nothing may be running then. A
    // refused update ("Device busy") so ends a session too; the user chose the update.
    menu_stop_before_wait();
    if (!update_mode_enter()) {
        // On a second try it was on, and is off now.
        update_session_end(who);
        return UPDATE_BUSY;
    }
    owner = who;
    // A command that was under way when update mode came on has ended now; it may have started
    // the motor.
    if (refuse != NULL && refuse()) {
        update_session_end(who);
        return UPDATE_REFUSED;
    }

    // Again now that update mode is on: it refuses any new motor start from here on.
    orgasm_control_set_motor_speed(0);
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    accessory_halt_t halted = accessory_driver_halt();
    // It could be running still; if it does not answer the retry either, it is unplugged.
    if (halted == ACCESSORY_HALT_NO_ANSWER) return UPDATE_ACCESSORY_NO_ANSWER;
    if (halted != ACCESSORY_HALT_OK) return UPDATE_ACCESSORY_FAILED;

    // The stop returns at once and the file is saved behind it: the update waits until it is
    // closed, without holding up the main loop.
    data_logger_stop_recording();
    if (data_logger_file_open()) return UPDATE_RECORDING_SAVING;

    // HTTPS needs more memory than is free while Bluetooth runs alongside plugins. No accessory
    // is connected (checked above), so stop Bluetooth for the update and start it again at its end.
    // If it still won't stop (deinit refuses while a connection is up), an online update may run
    // out of memory, as it did before Bluetooth was paused here.
    if (bluetooth_manager_is_running()) {
        ui_toast_blocking("%s", _("Pausing Bluetooth..."));
        bt_paused = bluetooth_manager_deinit();
    }
    return UPDATE_PREPARED;
}

bool update_session_is(update_session_owner_t who) {
    return owner == who;
}

void update_session_end(update_session_owner_t who) {
    if (owner != who || who == UPDATE_BY_NOBODY) return;
    owner = UPDATE_BY_NOBODY;
    update_mode_leave();
    if (bt_paused) {
        bt_paused = false;
        if (!bluetooth_manager_start()) menu_toast_bluetooth_start_failed();
    }
    // Update mode pauses plugin event delivery, so plugins may have missed mode changes while it
    // was on (update_session_prepare() switches to manual before and again after entering it; a
    // plugin tracking a session, or smart-lock ending a game, would act on stale state). Send the
    // current mode now.
    event_manager_dispatch(EVT_MODE_SET, NULL, orgasm_control_get_output_mode());
}

void update_session_restart(void) {
    // Within the wait that was here already: a settings save still running ends first, and no
    // other starts and is cut short by the restart. A web page also has the time to read that the
    // restart comes.
    TickType_t begin = xTaskGetTickCount();
    config_flush_for_restart(3000);
    TickType_t spent = xTaskGetTickCount() - begin;
    if (spent < pdMS_TO_TICKS(3000)) vTaskDelay(pdMS_TO_TICKS(3000) - spent);
    // The clients see the connection end now, not after a TCP timeout.
    websocket_close_all(500);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}
