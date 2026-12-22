#ifndef __util__plugin_list_h
#define __util__plugin_list_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * The list of published plugins, as the device reads it for Update Plugins: a small text made for
 * it beside the web page's index.json (tools/plugin_index.py in eom3k-community-plugins). It is read
 * a piece at a time and never held whole:
 *
 *   eom-plugins 1
 *   coyote-driver<TAB>0.1.1<TAB>2.1.3<TAB>8455<TAB>d2387a69<TAB>a5c25a3e<TAB>["ble:write","ble:read"]
 *   ...
 *   end 13
 *
 * one line per plugin: its name, its version, the oldest firmware it runs on, its file's size and
 * CRC-32, the number of its warning (nothing if it has none) and its permissions. The last line
 * counts them, so that a list cut short is noticed.
 *
 * It comes from the network: anything that is not exactly this ends the reading. No dependencies but
 * util/transfer.h, so the native tests build this file as it is.
 */

#define PLUGIN_LIST_LINE_MAX 400
#define PLUGIN_LIST_PLUGINS_MAX 200

/** One line of it, checked. The texts lie in the reader and hold until the callback returns. */
typedef struct {
    const char* name;
    const char* version;
    const char* firmware;
    const char* warning_id;
    const char* permissions; // a JSON array of plain strings
    uint32_t size;
    uint32_t crc32;
} plugin_list_entry_t;

typedef enum {
    PLUGIN_LIST_READING = 0,
    PLUGIN_LIST_BROKEN,
    PLUGIN_LIST_NEWER, // of a later format: made for newer firmware
    PLUGIN_LIST_ENDED, // the last line was read and its count is right
} plugin_list_state_t;

typedef struct {
    void (*on_entry)(const plugin_list_entry_t* entry, void* arg);
    void* arg;
    plugin_list_state_t state;
    bool begun;
    uint16_t count;
    uint16_t len;
    char line[PLUGIN_LIST_LINE_MAX + 1];
} plugin_list_t;

void plugin_list_begin(
    plugin_list_t* list, void (*on_entry)(const plugin_list_entry_t* entry, void* arg), void* arg
);

/** The next bytes. False once nothing more can come of it. */
bool plugin_list_feed(plugin_list_t* list, const char* data, size_t len);

/** Is `text` a version as SemVer has it, of at most 23 characters: 1.2.3 or 1.2.3-rc.1? */
bool plugin_version_valid(const char* text);

/**
 * Compares two valid versions as SemVer does: 2.1.0-rc.9 < 2.1.0-rc.10 < 2.1.0 < 2.1.1. What follows
 * a "+" does not count (the firmware's own version may have it). Below, at or above 0 as strcmp.
 */
int plugin_version_compare(const char* a, const char* b);

typedef enum {
    PLUGIN_FIRMWARE_OK = 0,
    // This is a test version of the very firmware the plugin needs: it may lack what it uses.
    PLUGIN_FIRMWARE_EARLY,
    PLUGIN_FIRMWARE_OLD,
} plugin_firmware_t;

/** May a plugin that needs firmware `needed` run on `running`? */
plugin_firmware_t plugin_firmware_fits(const char* needed, const char* running);

/**
 * The first permission in `wanted` (a JSON array of strings) that `has` does not know, into `out`
 * (shortened if it is too long). False if there is none: nothing new is asked for. A text it cannot
 * read counts as new, with "?" in `out`. "" is an empty list.
 */
bool plugin_permissions_new(
    const char* wanted, bool (*has)(const void* arg, const char* permission), const void* arg,
    char* out, size_t out_size
);

#ifdef __cplusplus
}
#endif

#endif
