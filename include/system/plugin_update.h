#ifndef __system__plugin_update_h
#define __system__plugin_update_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/transfer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Updates the installed plugins from the project's list, without a computer: Update > Update Plugins
 * (menus/plugin_update.c). The web page has its own way (Browse plugins, doc/WebUI.md); the rules are
 * the same: only a plugin that is installed, only to a newer version that runs on this firmware, and
 * not one that asks for more than before or comes with a new warning. Those are named, and left for
 * the web page, which shows what is new.
 *
 * Main task, in update mode (update_session.h): it blocks until it is done. One HTTPS connection at
 * a time, kept for all files; the list and the files go through a 2 KB buffer, straight to the card
 * (system/plugin_install.h). No firmware API but the HTTP client, so the native tests run it whole
 * against a pretend server.
 */

// Fixed in the firmware, not a setting: GitHub Pages of eom3k-community-plugins, as for the web page.
#define PLUGIN_UPDATE_SITE "https://xboarder56.github.io/eom3k-community-plugins/"
#define PLUGIN_UPDATE_LIST "device.txt"

// Free heap asked for before it connects: an HTTPS connection to GitHub Pages took a little over
// 42 KB at its peak, 6 KB of them the stack of a task this one does not need (actions/http.c), and
// 4 KB are used here. 8 KB stay for everything else. The largest block is TLS's receive buffer.
#define PLUGIN_UPDATE_MIN_FREE 50000
#define PLUGIN_UPDATE_MIN_BLOCK 20000

#define PLUGIN_UPDATE_DETAIL_MAX 47

typedef enum {
    PLUGIN_UPDATE_NONE = 0, // nothing newer in the list, or not in it
    PLUGIN_UPDATE_READY,
    // Newer, but not for here:
    PLUGIN_UPDATE_ASKS_MORE,   // detail: the first permission it does not have yet
    PLUGIN_UPDATE_NEW_WARNING,
    PLUGIN_UPDATE_FIRMWARE,    // detail: the firmware it needs
    // After plugin_update_run():
    PLUGIN_UPDATE_PLACED,     // on the card; the caller loads it and says which of the next two it is
    PLUGIN_UPDATE_RUNNING,
    PLUGIN_UPDATE_AT_RESTART,
    PLUGIN_UPDATE_FAILED,     // the old version is in place; why: `error`
    PLUGIN_UPDATE_NOT_TRIED,
} plugin_update_state_t;

typedef enum {
    PLUGIN_UPDATE_OK = 0,
    PLUGIN_UPDATE_NO_MEMORY,
    PLUGIN_UPDATE_NO_ANSWER, // no connection, a certificate that is not right, or it broke off
    PLUGIN_UPDATE_REFUSED,   // answered with an error: the list or file is not there
    PLUGIN_UPDATE_BROKEN,    // not the list, or not the file the list tells of
    PLUGIN_UPDATE_NEWER,     // the list is made for newer firmware
    PLUGIN_UPDATE_CARD,      // the card could not be written
} plugin_update_error_t;

/** One installed plugin. The caller fills in the first part; the texts it points to must stay. */
typedef struct {
    const char* name;
    const char* title; // what the user calls it
    const char* path;  // the file it is loaded from
    const char* version;
    const char* warning_id;
    const void* plugin; // for has_permission

    char to[TRANSFER_PLUGIN_VERSION_MAX + 1]; // the list's version
    char detail[PLUGIN_UPDATE_DETAIL_MAX + 1];
    uint32_t size;
    uint32_t crc32;
    plugin_update_state_t state;
    plugin_update_error_t error;
} plugin_update_item_t;

typedef struct {
    const char* mount;    // the card's mount point
    const char* firmware; // this firmware's version
    /** Does the installed plugin have this permission, itself or through "<group>:*"? */
    bool (*has_permission)(const void* plugin, const char* permission);
    /** Bytes of item `at` received so far, of `size`. */
    void (*progress)(size_t at, uint32_t received, uint32_t size);
} plugin_update_env_t;

/** Reads the list and gives every item its state. After an error all are PLUGIN_UPDATE_NONE. */
plugin_update_error_t plugin_update_check(
    const plugin_update_env_t* env, plugin_update_item_t* items, size_t count
);

/**
 * Downloads every item that is READY, checks it and puts it in place of the old file. A file that
 * is not right is that plugin's failure; anything else ends the run, the rest is NOT_TRIED. The
 * file's own permissions and warning decide, not the list's. Returns how many were placed.
 */
size_t plugin_update_run(const plugin_update_env_t* env, plugin_update_item_t* items, size_t count);

#ifdef __cplusplus
}
#endif

#endif
