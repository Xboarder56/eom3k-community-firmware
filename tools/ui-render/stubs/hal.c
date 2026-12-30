/* The EOM HAL calls the UI makes: a 128x64 u8g2 frame buffer, the button and knob handlers, and
 * a few readings. Anything else in eom-hal.h is auto-stubbed (returns 0) if something calls it. */
#include "host.h"
#include "system/motor_output.h"
#include <time.h>
int64_t host_clock_us = 5000000;
u8g2_t host_display;
eom_hal_button_callback_t host_button_cb;
eom_hal_encoder_callback_t host_encoder_cb;
uint8_t host_motor;
uint16_t host_pressure = 2870;
int host_arousal, host_mode, host_plugins;
size_t host_free_heap = 1 << 20;
bool host_recording, host_wifi_connected;
int64_t esp_timer_get_time(void) { return host_clock_us; }
/* The wall clock follows the pretend clock, so screens with a time are the same on every run. */
time_t time(time_t* t) { time_t v = 1796300000 + (time_t)(host_clock_us / 1000000); if (t) *t = v; return v; }
WEAK u8g2_t* eom_hal_get_display_ptr(void) { return &host_display; }
WEAK int eom_hal_get_display_width(void) { return 128; }
WEAK int eom_hal_get_display_height(void) { return 64; }
WEAK eom_hal_err_t eom_hal_register_button_handler(eom_hal_button_callback_t cb) { host_button_cb = cb; return 0; }
WEAK void eom_hal_register_encoder_handler(eom_hal_encoder_callback_t cb) { host_encoder_cb = cb; }
uint8_t host_buttons;
WEAK uint8_t eom_hal_get_button_state(void) { return host_buttons; }
WEAK const char* eom_hal_get_device_serial_const(void) { return "HOST-RENDER"; }
WEAK uint8_t motor_output_speed(void) { return host_motor; } /* system/motor_output.h: what the screens show */
int host_pulse_bpm;
WEAK motor_output_pulse_t motor_output_pulse(void) { return (motor_output_pulse_t){ .bpm = (uint16_t)host_pulse_bpm, .duty = host_pulse_bpm ? 50 : 0 }; }
WEAK void eom_hal_set_motor_speed(uint8_t s) { host_motor = s; }
int host_sensitivity = -1, host_led_brightness = -1;
WEAK void eom_hal_set_sensor_sensitivity(uint8_t s) { host_sensitivity = s; }
WEAK void eom_hal_set_encoder_brightness(uint8_t b) { host_led_brightness = b; }
WEAK uint16_t eom_hal_get_pressure_reading(void) { return host_pressure; }
const char* host_sd_root = "/nonexistent-sd";
WEAK const char* eom_hal_get_sd_mount_point(void) { return host_sd_root; }
WEAK long long int eom_hal_get_sd_size_bytes(void) { return 1000000; }

#include "esp_mac.h"
WEAK esp_err_t esp_read_mac(uint8_t* mac, esp_mac_type_t type) {
    static const uint8_t MAC[6] = { 0x02, 0x00, 0x5E, 0xAB, 0xCD, 0xEF };
    for (int i = 0; i < 6; i++) mac[i] = MAC[i];
    return ESP_OK;
}
