#ifndef __ui__knob_light_h
#define __ui__knob_light_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * The knob's RGB light. Every colour and brightness change in src/ goes through here, so that
 * clients can be told the colour the light has (getState knobLight, the knob_light event): the
 * automatic mode's arousal colour, the mode colours, a plugin's set_led_color, the boot colours,
 * the mark blink. A native test fails if src/ calls eom_hal_set_encoder_rgb or
 * eom_hal_set_encoder_brightness anywhere else (test_knob_light.c).
 *
 * Any task may set or read it: the colour is one 32-bit word, which the ESP32 writes and reads
 * whole.
 */
void knob_light_set(uint8_t r, uint8_t g, uint8_t b);
void knob_light_set_brightness(uint8_t brightness);

/** The colour as 0xRRGGBB, as last set; 0 (off) before the first, or at brightness 0. */
uint32_t knob_light_get(void);

/** "#rrggbb" into out (8 bytes). */
void knob_light_format(uint32_t colour, char out[8]);

/**
 * When to tell clients (the knob_light event): on a change, at most every
 * KNOB_LIGHT_REPORT_MIN_MS, and the latest colour always follows once that time has passed.
 */
#define KNOB_LIGHT_REPORT_MIN_MS 200

typedef struct {
    bool sent_any;
    uint32_t sent;    // the colour last reported
    uint32_t sent_ms; // when
} knob_light_report_t;

/** True if `colour` should be reported now; then it counts as reported. */
bool knob_light_report_due(knob_light_report_t* r, uint32_t colour, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
