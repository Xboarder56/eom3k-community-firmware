#include "ui/knob_light.h"

#ifndef KNOB_LIGHT_NATIVE_TEST
// Named through a macro: PlatformIO's library finder reads #include lines whatever the #ifdef
// around them, and would link the ESP32 HAL into the native test.
#define KNOB_LIGHT_HAL_HEADER "eom-hal.h"
#include KNOB_LIGHT_HAL_HEADER
#else
// The native test (test_knob_light.c) supplies these; the real header needs the display driver.
void eom_hal_set_encoder_rgb(uint8_t r, uint8_t g, uint8_t b);
void eom_hal_set_encoder_brightness(uint8_t bright);
#endif

static volatile uint32_t colour = 0;
static volatile uint8_t brightness = 255;

void knob_light_set(uint8_t r, uint8_t g, uint8_t b) {
    colour = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    eom_hal_set_encoder_rgb(r, g, b);
}

void knob_light_set_brightness(uint8_t level) {
    brightness = level;
    eom_hal_set_encoder_brightness(level);
}

uint32_t knob_light_get(void) {
    return brightness == 0 ? 0 : colour;
}

void knob_light_format(uint32_t c, char out[8]) {
    static const char hex[] = "0123456789abcdef";
    out[0] = '#';
    for (int i = 0; i < 6; i++) out[1 + i] = hex[(c >> (20 - 4 * i)) & 0xF];
    out[7] = '\0';
}

bool knob_light_report_due(knob_light_report_t* r, uint32_t c, uint32_t now_ms) {
    if (r->sent_any && c == r->sent) return false;
    // Unsigned difference: right across the 32-bit millisecond clock's wrap.
    if (r->sent_any && (uint32_t)(now_ms - r->sent_ms) < KNOB_LIGHT_REPORT_MIN_MS) return false;
    r->sent_any = true;
    r->sent = c;
    r->sent_ms = now_ms;
    return true;
}
