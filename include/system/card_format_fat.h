#ifndef __system__card_format_fat_h
#define __system__card_format_fat_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Formats a card as FAT32 with FatFs and puts the settings file on it. No SD driver and no task in here,
 * so that tools/sd-format-test runs it against card images on a computer.
 *
 * A power cut at any moment leaves a card that either cannot be read at all or is complete, with the
 * settings on it: sector 0, without which no file system is found, is emptied first and written last. In
 * between it is kept in memory. Otherwise a cut just before the settings are written would leave a good,
 * empty card, and the next start would put the default settings on it.
 *
 * Every write is read back and compared: ESP-IDF 6.1's sdmmc_write_sectors() can say yes to a write of
 * several sectors that failed (sdmmc_cmd.c: the answer to "how many were written?" replaces the error).
 */

/** The card: whole 512-byte sectors. Both return false on an error. */
typedef struct {
    bool (*read)(void* ctx, uint8_t* data, uint32_t sector, uint32_t count);
    bool (*write)(void* ctx, const uint8_t* data, uint32_t sector, uint32_t count);
    void (*progress)(void* ctx, uint8_t percent); // after each write; may be NULL
    void* ctx;
    uint32_t sectors;
} card_format_media_t;

typedef enum {
    CARD_FORMAT_OK = 0,
    // Nothing was erased:
    CARD_FORMAT_SIZE,   // too small, or too large
    CARD_FORMAT_MEMORY,
    CARD_FORMAT_FALSE, // it has no memory of its own at the end of the size it claims, or cannot be written
    // The card is empty now, or cannot be read:
    CARD_FORMAT_WRITE,  // the card refused a write or a read
    CARD_FORMAT_VERIFY, // what was written does not read back
} card_format_result_t;

/**
 * `name` ("/config.json"): the settings file, `text` its `len` bytes. `work`: a buffer of whole
 * sectors for the writes; the larger the faster, and one the SD card's DMA can read.
 */
card_format_result_t card_format_fat(
    const card_format_media_t* media, const char* name, const char* text, size_t len, uint8_t* work,
    size_t work_len
);

#ifdef __cplusplus
}
#endif

#endif
