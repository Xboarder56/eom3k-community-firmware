#include "ui/control_lock.h"
#include "ui/ui.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "polyfill.h"
#include "system/event_manager.h"
#include "util/control_lock_state.h"
#include <string.h>

static const char* TAG = "ui:control_lock";

// Hold BACK+OK together for this long to force-unlock, regardless of what
// engaged the lock or why.
#define ESCAPE_COMBO (EOM_HAL_BUTTON_BACK | EOM_HAL_BUTTON_OK)
#define ESCAPE_HOLD_MS 5000UL

// Engaged and released from several tasks: a plugin's handler (lock_controls, on the plugin task),
// the web server (setLock), the main task (a plugin turned off, plugin_config_change) and the UI
// task (the escape hatch). The state changes in a critical section of its own, which takes no other
// lock and runs no code but the state's (no log, no event), so it adds no lock order; the log and
// the event follow outside it, with a copy of the state taken inside it.
static portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
static control_lock_state_t _state;
static unsigned long _combo_start_ms; // UI task only

void control_lock_init(void) {
    portENTER_CRITICAL(&_mux);
    control_lock_state_init(&_state);
    portEXIT_CRITICAL(&_mux);
    _combo_start_ms = 0;
}

static uint32_t report_seq(void* ctx) {
    (void)ctx;
    portENTER_CRITICAL(&_mux);
    uint32_t seq = _state.seq;
    portEXIT_CRITICAL(&_mux);
    return seq;
}

static void report_take(control_lock_snapshot_t* out, void* ctx) {
    (void)ctx;
    portENTER_CRITICAL(&_mux);
    control_lock_state_snapshot(&_state, out);
    portEXIT_CRITICAL(&_mux);
}

// The event carries the copy, on this task's stack: every handler uses it before it returns
// (api/broadcast.c copies the reason into its message; plugins get only the flag).
static void report_send(const control_lock_snapshot_t* snap, void* ctx) {
    (void)ctx;
    if (snap->locked) {
        ESP_LOGI(TAG, "Controls locked: %s", snap->reason);
        event_manager_dispatch(EVT_LOCK_CHANGED, (void*)snap->reason, 1);
    } else {
        ESP_LOGI(TAG, "Controls unlocked");
        event_manager_dispatch(EVT_LOCK_CHANGED, NULL, 0);
    }
}

// After a change: reports the state as the change left it (copied in the same critical section),
// and again if another task changed it meanwhile, so the last lock_changed out is the state.
static void report(const control_lock_snapshot_t* changed) {
    ui_redraw_all(); // the button labels read LOCKED while locked
    control_lock_snapshot_t snap = *changed;
    control_lock_publish(&snap, report_seq, report_take, report_send, NULL);
}

void control_lock_engage_owned(const char* reason, const char* owner) {
    control_lock_snapshot_t snap;
    portENTER_CRITICAL(&_mux);
    control_lock_state_engage(&_state, reason, owner);
    control_lock_state_snapshot(&_state, &snap);
    portEXIT_CRITICAL(&_mux);

    report(&snap);
}

void control_lock_engage(const char* reason) {
    control_lock_engage_owned(reason, NULL);
}

void control_lock_release(void) {
    control_lock_snapshot_t snap;
    portENTER_CRITICAL(&_mux);
    bool was = control_lock_state_release(&_state);
    control_lock_state_snapshot(&_state, &snap);
    portEXIT_CRITICAL(&_mux);
    if (was) report(&snap);
}

bool control_lock_release_if_owner(const char* owner) {
    control_lock_snapshot_t snap;
    portENTER_CRITICAL(&_mux);
    bool released = control_lock_state_release_if_owner(&_state, owner);
    control_lock_state_snapshot(&_state, &snap);
    portEXIT_CRITICAL(&_mux);
    if (released) report(&snap);
    return released;
}

bool control_lock_held_by(const char* owner) {
    portENTER_CRITICAL(&_mux);
    bool held = control_lock_state_held_by(&_state, owner);
    portEXIT_CRITICAL(&_mux);
    return held;
}

bool control_lock_is_locked(void) {
    return _state.locked;
}

bool control_lock_get(char* reason, size_t size) {
    portENTER_CRITICAL(&_mux);
    bool locked = _state.locked;
    if (reason != NULL && size > 0) {
        strncpy(reason, _state.reason, size - 1);
        reason[size - 1] = '\0';
    }
    portEXIT_CRITICAL(&_mux);
    return locked;
}

void control_lock_tick(void) {
    uint8_t state = eom_hal_get_button_state();

    if ((state & ESCAPE_COMBO) != ESCAPE_COMBO) {
        _combo_start_ms = 0;
        return;
    }

    if (_combo_start_ms == 0) {
        _combo_start_ms = millis();
        return;
    }

    if (_state.locked && millis() - _combo_start_ms >= ESCAPE_HOLD_MS) {
        ESP_LOGW(TAG, "Escape-hatch combo held: force unlocking");
        control_lock_release();
    }
}
