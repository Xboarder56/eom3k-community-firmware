#ifndef __util__card_format_h
#define __util__card_format_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Main Menu > Format SD Card: what does not need the device or the file system. The formatting is in
 * system/card_format_fat.h, the card and its task in system/sd_format.h, the page in
 * menus/sd_format_menu.c. Native tests: test/test_native/test_card_format.c.
 */

/** Why it does not start now, the first reason that holds. */
typedef enum {
    CARD_FORMAT_MAY = 0,
    CARD_FORMAT_NO_LOCKED,
    CARD_FORMAT_NO_UPDATE,
    CARD_FORMAT_NO_SESSION,   // not in manual mode (a session, or a plugin has the motor), or the motor is on
    CARD_FORMAT_NO_RECORDING, // one runs or is still being saved
} card_format_may_t;

typedef struct {
    bool locked;
    bool updating;
    bool manual;
    uint8_t motor;
    bool recording;
} card_format_device_t;

card_format_may_t card_format_may(const card_format_device_t* d);

/** How a card is formatted: always FAT32, with one partition. */
typedef struct {
    uint32_t cluster_bytes;
    uint32_t align_sectors; // the files' area starts at a multiple of this (the cards' erase blocks)
} card_format_plan_t;

/**
 * For a card of this many 512-byte sectors. 32 KB clusters below 32 GB (GiB), 64 KB from there on, which
 * is the most FAT32 has: a recording grows by about 5 KB a second, so the table is written every 6 to
 * 13 seconds, and the larger the clusters the smaller the table that formatting has to write. Cards under
 * 3 GB get smaller ones, or they would have too few for FAT32.
 *
 * False: the card is too small (under about 50 MB), or larger than ESP-IDF's SD driver can count
 * (1 TiB; it keeps the sectors in an int).
 */
bool card_format_plan(uint32_t sectors, card_format_plan_t* plan);

/** What formatting writes, in sectors, near enough for a progress bar. `tables`: how many copies of the FAT. */
uint32_t card_format_work(uint32_t sectors, const card_format_plan_t* plan, unsigned tables);

/**
 * The first sector behind all that formatting writes: the tables, the first folder and those made in it, and
 * the settings. Rounded up, never beyond the card.
 */
uint32_t card_format_area(uint32_t sectors, const card_format_plan_t* plan, unsigned tables);

/** 0 to 99: 100 is only what card_format_fat() returns with. */
uint8_t card_format_percent(uint32_t done, uint32_t work);

/** The card's size as it is printed on it: "32 GB", "512 MB". */
void card_format_size_text(char* out, size_t size, uint32_t sectors);

#ifdef __cplusplus
}
#endif

#endif
