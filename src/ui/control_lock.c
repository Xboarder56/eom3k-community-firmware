#include "ui/control_lock.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "polyfill.h"
#include "system/event_manager.h"
#include "util/control_lock_state.h"

static const char* TAG = "ui:control_lock";

// Hold BACK+OK together for this long to force-unlock, regardless of what
// engaged the lock or why.
#define ESCAPE_COMBO (EOM_HAL_BUTTON_BACK | EOM_HAL_BUTTON_OK)
#define ESCAPE_HOLD_MS 5000UL

// Engaged and released from several tasks: a plugin's handler (lock_controls, on the plugin task),
// the web server (setLock), the main task (a plugin turned off, plugin_config_change) and the UI
// task (the escape hatch). The state changes in a critical section of its own, which takes no other
// lock and runs no code but the state's (no log, no event), so it adds no lock order; the log and
// the event follow outside it.
static portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
static control_lock_state_t _state;
static unsigned long _combo_start_ms; // UI task only

void control_lock_init(void) {
    portENTER_CRITICAL(&_mux);
    control_lock_state_init(&_state);
    portEXIT_CRITICAL(&_mux);
    _combo_start_ms = 0;
}

void control_lock_engage_owned(const char* reason, const char* owner) {
    portENTER_CRITICAL(&_mux);
    control_lock_state_engage(&_state, reason, owner);
    portEXIT_CRITICAL(&_mux);

    ESP_LOGI(TAG, "Controls locked: %s", _state.reason);
    event_manager_dispatch(EVT_LOCK_CHANGED, _state.reason, 1);
}

void control_lock_engage(const char* reason) {
    control_lock_engage_owned(reason, NULL);
}

static void report_unlocked(void) {
    ESP_LOGI(TAG, "Controls unlocked");
    event_manager_dispatch(EVT_LOCK_CHANGED, NULL, 0);
}

void control_lock_release(void) {
    portENTER_CRITICAL(&_mux);
    bool was = control_lock_state_release(&_state);
    portEXIT_CRITICAL(&_mux);
    if (was) report_unlocked();
}

bool control_lock_release_if_owner(const char* owner) {
    portENTER_CRITICAL(&_mux);
    bool released = control_lock_state_release_if_owner(&_state, owner);
    portEXIT_CRITICAL(&_mux);
    if (released) report_unlocked();
    return released;
}

bool control_lock_is_locked(void) {
    return _state.locked;
}

const char* control_lock_get_reason(void) {
    return _state.reason;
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
