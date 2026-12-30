#include "system/stop_report.h"
#include "api/index.h"
#include "calibration.h"
#include "system/event_manager.h"
#include "ui/ui.h"

// As of the last call. Main task.
static uint32_t stops_seen, own_stops_seen;
static bool was_running;
// A stop of the device's own whose reason is still to be shown; OC_STOP_USER: none.
static orgasm_stop_cause_t to_show = OC_STOP_USER;

void stop_report_init(void) {
    orgasm_control_stop_counts(&stops_seen, &own_stops_seen);
    was_running = false;
}

void stop_report(void (*show)(orgasm_stop_cause_t cause)) {
    // A stop ends Calibrate's motor check (the motor is already off: the stop wrote 0 at once).
    // One from a client that ended a running session (as seen on this pass or the last; read
    // before the count) is reported as EVT_USER_STOP, here and not by the command: resends find
    // nothing running and are not reported. The STOP button knows whether something ran; with a
    // client's stop in the same pass, one report says "button".
    bool running = orgasm_control_session_running();
    uint32_t stops, own_stops;
    orgasm_control_stop_counts(&stops, &own_stops);
    bool remote_stop = api_edging_take_remote_stop();
    bool button_stop = ui_take_stop_button();
    const char* stopped_by = button_stop ? "button" : "remote";
    if (stops != stops_seen) {
        // A stop the device made itself (a pressure sensor fault, the watchdog) is not a
        // client's. Counted, not told by the last stop's cause, so a client's stop in the same
        // pass as one of those (before or after it) is still reported. One for a phone that
        // was lost while it drove the motor is the device's own too, but reported, as "link"
        // (doc/BLE.md 10).
        bool client_stop = stops - stops_seen > own_stops - own_stops_seen;
        stops_seen = stops;
        own_stops_seen = own_stops;
        calibration_stop_motor();
        orgasm_stop_cause_t own = orgasm_control_take_stop_cause();
        if (own != OC_STOP_USER) to_show = own;
        bool phone_lost = own == OC_STOP_PHONE_LOST;
        if (phone_lost && !client_stop && !remote_stop && !button_stop) stopped_by = "link";
        if ((was_running || running) && (client_stop || phone_lost)) remote_stop = true;
    }
    if (show != NULL && to_show != OC_STOP_USER) {
        show(to_show);
        to_show = OC_STOP_USER;
    }
    if (remote_stop || button_stop) event_manager_dispatch(EVT_USER_STOP, (void*)stopped_by, 0);
    was_running = running && !remote_stop && !button_stop;
}

void stop_report_before_wait(void) {
    stop_report(NULL);
    orgasm_control_stop_before_wait();
    stop_report(NULL);
}
