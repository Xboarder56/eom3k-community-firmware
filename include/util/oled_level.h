#ifndef __util__oled_level_h
#define __util__oled_level_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * The OLED's brightness when lit and when dimmed (screen_dim_seconds, and the screensaver), as
 * SSD1306 commands. The contrast alone (0x81) barely shows on these panels: from 255 to 0 the
 * screen gets only a little darker. The dim level therefore also shortens the pre-charge period
 * (0xD9) and lowers the VCOMH deselect level (0xDB), which is what makes the difference visible.
 * Lit puts back the pre-charge and VCOMH that u8g2's init sequence for this panel sets
 * (u8x8_d_ssd1306_128x64_noname: 0xD9 0xF1, 0xDB 0x40) and full contrast, as a wake always did.
 * Plain data so the native tests can check it (test_oled_level.c).
 */
typedef enum {
    OLED_LEVEL_LIT = 0,
    OLED_LEVEL_DIM = 1,
} oled_level_t;

// Command, argument pairs.
#define OLED_LEVEL_CMD_BYTES 6

#define OLED_LIT_CONTRAST 0xFF
#define OLED_LIT_PRECHARGE 0xF1 // u8g2's init value
#define OLED_LIT_VCOMH 0x40     // u8g2's init value
#define OLED_DIM_CONTRAST 0x00
#define OLED_DIM_PRECHARGE 0x11 // the shortest valid: one clock in each phase (0 is invalid)
#define OLED_DIM_VCOMH 0x00     // about 0.65 x Vcc, the lowest

/** The commands for `level` into out (OLED_LEVEL_CMD_BYTES); returns how many bytes. */
size_t oled_level_commands(oled_level_t level, uint8_t out[OLED_LEVEL_CMD_BYTES]);

#ifdef __cplusplus
}
#endif

#endif
