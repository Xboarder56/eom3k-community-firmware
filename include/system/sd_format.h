#ifndef __system__sd_format_h
#define __system__sd_format_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Formats the SD card, on a task of its own ("SDFORMAT", idle priority, made for it). The page is in
 * menus/sd_format_menu.c, the formatting in system/card_format_fat.h.
 *
 * The HAL mounts the card once, at power-on, and has no call for this. So its call to ESP-IDF's
 * esp_vfs_fat_sdspi_mount() is watched (linked with --wrap, src/CMakeLists.txt): it tells how the card is
 * connected and gives its handle, whether or not the mount works out. A card that could not be mounted
 * (exFAT, a Linux partition, one put in after the start) is started anew with the same settings.
 *
 * While it formats, no other task reaches the card (sd_display_bus_only_me). Once anything has been
 * written there is no way back but a restart, or another try: the HAL's mount is of the old file system.
 */

typedef enum {
    SD_FORMAT_IDLE = 0,
    SD_FORMAT_LOOKING, // is there a card, and how large?
    SD_FORMAT_FOUND,
    SD_FORMAT_RUNNING,
    SD_FORMAT_DONE,   // the card is ready: restart
    SD_FORMAT_REFUSED, // it ended before anything was written; `why`. The device goes on as before
    SD_FORMAT_FAILED, // the card cannot be read now: sd_format_start() again, or restart
} sd_format_state_t;

typedef enum {
    SD_FORMAT_WHY_NONE = 0,
    SD_FORMAT_NO_CARD,
    SD_FORMAT_CARD_GONE, // it was there at the start and does not answer now
    SD_FORMAT_BAD_SIZE,
    SD_FORMAT_BAD_CARD, // does not keep what is written at its end
    SD_FORMAT_NO_MEMORY,
} sd_format_why_t;

typedef struct {
    sd_format_state_t state;
    sd_format_why_t why;
    uint32_t sectors; // from SD_FORMAT_FOUND on
    uint8_t percent;
} sd_format_view_t;

/** The HAL connects its card in a way this can use. */
bool sd_format_possible(void);

/** Looks for the card; the answer is in the view. Never waits. */
void sd_format_look(void);

/**
 * Erases and formats the card, in update mode only (update_session.h): the motor is off, and nothing
 * else works on the card. After SD_FORMAT_FAILED: tries again, also with another card. Never waits.
 */
void sd_format_start(void);

sd_format_view_t sd_format_view(void);

#ifdef __cplusplus
}
#endif

#endif
