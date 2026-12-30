/* The control loop and the recording, as far as the screens read them. The state is set by
 * render.c (host_*); the rest of orgasm_control.h, orgasm_detection.h, data_logger.h,
 * update_mode.h is auto-stubbed (returns 0) if something calls it. */
#include "accessory_driver.h"
#include "config.h"
#include "host.h"
#define OC int /* orgasm_output_mode_t, an enum: the same size as int */
WEAK void orgasm_control_set_motor_speed(uint8_t s) { host_motor = host_stop_holds() ? 0 : s; }
int host_toy, host_waits, host_wait_toy;
char host_wait_text[257];
const char* ui_toast_get_str(void);
void host_wait(void) { host_waits++; snprintf(host_wait_text, sizeof host_wait_text, "%s", ui_toast_get_str()); if (host_toy > host_wait_toy) host_wait_toy = host_toy; }
WEAK void orgasm_control_stop_before_wait(void) { host_motor = 0; host_mode = 0; host_toy = 0; }
WEAK OC orgasm_control_get_output_mode(void) { return host_mode; }
int host_mode_motor; /* the motor when the mode was last set: what the plugins' "mode_set" handlers find */
WEAK void orgasm_control_set_output_mode(OC m) { host_mode = m; host_mode_motor = host_motor; }
WEAK void orgasm_control_start_session(bool client) { (void)client; host_mode = 1; }
WEAK bool orgasm_control_session_running(void) { return host_mode != 0 || host_motor > 0; }
WEAK uint16_t orgasm_control_get_last_pressure(void) { return host_pressure; }
WEAK uint16_t orgasm_control_get_average_pressure(void) { return host_pressure; }
WEAK uint16_t orgasm_control_get_arousal(void) { return (uint16_t)host_arousal; }
WEAK unsigned long orgasm_control_get_last_update_ms(void) { return (unsigned long)(host_clock_us / 1000); }
WEAK int orgasm_control_get_cal_scale_permille(void) { return 1000; }
/* The frame goes out over a bus shared with the SD card: ui.c asks for it here, drawing done. */
void (*host_on_draw)(void);
WEAK bool sd_display_bus_try_lock_for_display(void) { if (host_on_draw) host_on_draw(); return true; }
bool host_sensor_fault;
WEAK bool orgasm_control_sensor_fault(void) { return host_sensor_fault; }
bool host_arousal_still;
WEAK bool orgasm_control_updated(void) { return !host_arousal_still; }
int host_inflation_percent, host_inflation_status;
WEAK int orgasm_control_get_inflation_percent(void) { return host_inflation_percent; }
WEAK int orgasm_control_get_inflation_status(void) { return host_inflation_status; }
WEAK void orgasm_control_start_recording(void) { host_recording = true; }
WEAK void orgasm_control_stop_recording(void) { host_recording = false; }
WEAK bool orgasm_control_is_recording(void) { return host_recording; }
WEAK bool data_logger_is_recording(void) { return host_recording; }
WEAK bool data_logger_file_open(void) { return host_recording; }
WEAK void data_logger_start_recording(void) { host_recording = true; }
WEAK void data_logger_stop_recording(void) { host_recording = false; }
bool host_auto_recording;
extern void edging_stats_page_recording_stopped(void) __attribute__((weak));
WEAK void data_logger_stop_auto_recording(void) {
    if (!host_recording || !host_auto_recording) return;
    host_recording = host_auto_recording = false;
    if (edging_stats_page_recording_stopped) edging_stats_page_recording_stopped();
}
bool host_updating;
WEAK bool update_mode_active(void) { return host_updating; }
WEAK bool update_mode_enter(void) { host_wait(); return true; }
WEAK accessory_halt_t accessory_driver_halt(void) { return ACCESSORY_HALT_OK; }
WEAK void accessory_driver_list(void (*each)(const char*, void*), void* arg) {}
WEAK bool config_flush_for_restart(uint32_t timeout_ms) { return true; }
/* The limit the screens show: the setting itself, as with Limit Scaling off. */
WEAK int orgasm_control_get_arousal_threshold(void) { return Config.sensitivity_threshold; }
WEAK int orgasm_control_get_arousal_threshold_in_force(void) { return Config.sensitivity_threshold; }
WEAK int orgasm_control_get_effective_threshold(void) { return Config.sensitivity_threshold; }
WEAK void orgasm_control_set_arousal_threshold(int t) { Config.sensitivity_threshold = t; }
WEAK void orgasm_control_increment_arousal_threshold(int d) { Config.sensitivity_threshold += d; }
/* The calls that make the main task wait (check_menu_wait() in render.c). Not weak: they replace the
 * plain ones in radio.c. */
bool host_bt_linked;
bool bluetooth_manager_has_connections(void) { return host_bt_linked; }
bool bluetooth_manager_disconnect_all(void) { host_wait(); host_bt_linked = false; return true; }
int maus_bus_scan_bus_full(void* cb, void* arg) { host_wait(); return 0; }
/* The Bluetooth search: check_toy_names() in render.c says what it finds. One plugin takes names that begin with "Nova". */
void (*host_toy_found)(void* peer, void* arg);
void* host_toy_found_arg;
int bluetooth_manager_start_scan(void* on_result, void* arg) { host_toy_found = on_result; host_toy_found_arg = arg; return 0; }
bool plugin_driver_can_handle_name(const char* name) { return strncmp(name, "Nova", 4) == 0; }
int host_wifi_error, host_wifi_failure;
int wifi_manager_connect_to_ap(const char* ssid, const char* key) { host_wait(); host_wifi_connected = !host_wifi_error; return host_wifi_error; }
int wifi_manager_get_failure(void) { return host_wifi_failure; }
