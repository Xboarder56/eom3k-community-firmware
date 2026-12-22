#ifndef __system__plugin_install_h
#define __system__plugin_install_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/plugin_live.h"
#include "util/transfer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Puts a plugin's file on the SD card, for whoever brings it: the WebSocket (pluginInstall,
 * api/plugins.c) or the device's own Update Plugins (system/plugin_update.c).
 *
 * The file is put together beside its place (plugin.part), checked as it comes and once more as it
 * reads back from the card, and only then takes the place of the old one, which steps aside
 * (plugin.prev) until it has. A power cut at any moment leaves the old file or the new one:
 * plugin_install_restore() at the next start undoes a step that was cut short.
 *
 * One file at a time. Not for several tasks at once: the web server's task uses it, and the main
 * task only in update mode, when no command runs (update_mode.h).
 */

#define PLUGIN_INSTALL_PATH_MAX 128

typedef struct {
    bool replaces; // the target existed when this began
    char name[TRANSFER_PLUGIN_NAME_MAX + 1];
    char target[PLUGIN_INSTALL_PATH_MAX]; // where the plugin file goes, ending in ".json"
    char temp[PLUGIN_INSTALL_PATH_MAX];   // where it is put together
    transfer_upload_t upload;
    plugin_live_job_t job; // what the main task is asked to do with the finished file
} plugin_install_file_t;

typedef enum {
    PLUGIN_INSTALL_OK = 0,
    PLUGIN_INSTALL_NO_MEMORY,
    PLUGIN_INSTALL_TOO_LARGE,
    PLUGIN_INSTALL_NO_TARGET, // the loaded plugin's file cannot be replaced from here
    PLUGIN_INSTALL_NO_FOLDER, // its folder could not be made
    PLUGIN_INSTALL_CARD,      // the card could not be written, or did not keep what was written
    PLUGIN_INSTALL_OFFSET,    // not the offset expected next: the file goes on from there
    PLUGIN_INSTALL_OVERFLOW,  // more data than announced: the file goes on
    PLUGIN_INSTALL_CONTENT,   // not a plugin's JSON
    PLUGIN_INSTALL_CRC,
    PLUGIN_INSTALL_NAME, // it has another name inside
    PLUGIN_INSTALL_INCOMPLETE,
} plugin_install_err_t;

/**
 * Begins the file of plugin `name` (a valid name) of `size` bytes. One left unfinished ends here.
 * `mount` is the card's mount point, `loaded` the file the plugin is loaded from, NULL if it is not:
 * the new file takes that one's place, wherever it is, otherwise <mount>/plugins/<name>/plugin.json.
 */
plugin_install_err_t plugin_install_begin(
    const char* mount, const char* name, const char* loaded, uint32_t size, bool has_crc,
    uint32_t crc
);

/**
 * The next `len` bytes (at most TRANSFER_CHUNK_MAX), which belong at `offset`. After any error but
 * the two that say so the file is given up.
 */
plugin_install_err_t plugin_install_add(uint32_t offset, const uint8_t* data, size_t len);

/** With all of it there: is it the plugin that was announced? If not, it is given up. */
plugin_install_err_t plugin_install_check(void);

/** Checks what the card holds and puts it in place. False (and given up): the old file is there. */
bool plugin_install_place(void);

/**
 * The request to load the file, for action_manager: NULL if its path is too long for one, so that
 * it loads at the next restart. Filled in here, `announce` is the caller's. After
 * plugin_install_check().
 */
plugin_live_job_t* plugin_install_job(void);

/** Gives up the file under way, if there is one. */
void plugin_install_abandon(void);

/** Frees what is known of a file that has ended (placed or given up); not one under way. */
void plugin_install_release(void);

/** The file under way, NULL if there is none. */
const plugin_install_file_t* plugin_install_current(void);

/** As above, or the one that has just ended, until plugin_install_release(). */
const plugin_install_file_t* plugin_install_last(void);

/** Is a file under way, and has some of it come within the last 30 s? Any task. */
bool plugin_install_active(void);

/**
 * At the start, before the plugins in `folder` (<mount>/plugins) are loaded: puts back every old
 * file whose replacement was cut short between its two renames. Not next to a plugin.off: that
 * plugin was removed.
 */
void plugin_install_restore(const char* folder);

#ifdef __cplusplus
}
#endif

#endif
