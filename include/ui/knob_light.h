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

/**
 * The start's light show: red, green, blue, KNOB_LIGHT_SHOW_STEP_MS each. Nothing waits for it: the
 * device starts meanwhile, and the show goes on over the main screen (up to 2.1.2 the start waited for
 * every colour). A colour set during it is kept and shown when it ends.
 *
 * knob_light_show_start: the start (main.c), with red.
 * knob_light_show_tick: now and then during the start, then on every pass of the main loop.
 * knob_light_show_yield: the main screen is there. From now on the next colour set ends the show at once:
 *   the light then has something to say (AUTO, a mark, a plugin's colour).
 */
#define KNOB_LIGHT_SHOW_STEP_MS 1000
void knob_light_show_start(uint32_t now_ms);
void knob_light_show_tick(uint32_t now_ms);
void knob_light_show_yield(void);

/** The colour the light has, as 0xRRGGBB; 0 (off) before the first is set, or at brightness 0. */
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
