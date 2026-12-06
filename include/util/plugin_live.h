#ifndef __util__plugin_live_h
#define __util__plugin_live_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "util/plugin_files.h"
#include "util/transfer.h"

/**
 * Loading a plugin while the device runs, after pluginInstall has put its file on the card
 * (src/api/plugins.c asks, src/system/action_manager.c loads on the main task). The decisions are
 * plain data here so the native tests can run them: test_plugin_live.c.
 *
 * A new plugin is added; a plugin of the same name that is running is replaced only once the new
 * one has loaded completely, so a file the loader refuses (or a load cut short by the card or by
 * memory) leaves the old one running. The file stays installed whatever happens here: it loads at
 * the next restart if it did not load now.
 */

typedef enum {
    PLUGIN_LIVE_LOADED = 0,     // loaded now; a running plugin of that name was replaced
    PLUGIN_LIVE_LOW_MEMORY,     // free heap below the floor (plugin_live_heap_ok): not tried
    PLUGIN_LIVE_SESSION_ACTIVE, // automatic or plugin mode, or the motor, came on meanwhile
    PLUGIN_LIVE_IN_USE,         // the running plugin cannot be unloaded now (see action_manager)
    PLUGIN_LIVE_LOAD_FAILED,    // the loader gave nothing: the card failed, memory ran out, or
                                // the loader refused the plugin
    PLUGIN_LIVE_BUSY,           // the main task did not take the request in time
    PLUGIN_LIVE_UPDATING,       // a firmware update started meanwhile
    PLUGIN_LIVE_PENDING,        // the web server stopped waiting: the load may still be running;
                                // its result comes as the message and the plugin_installed event
} plugin_live_result_t;

// What a load ended with, for the reply, the message and the plugin_installed event.
typedef struct {
    plugin_live_result_t result;
    bool unloaded_old;     // a running plugin of that name was replaced
    uint32_t free_heap;    // free heap when the floor was checked (0 if it was not)
    uint32_t heap_needed;  // what the floor asked for (0 if it was not checked)
} plugin_live_report_t;

// One request: the plugin file that pluginInstall has put in place.
typedef struct plugin_live_job plugin_live_job_t;
struct plugin_live_job {
    char path[PLUGIN_FILE_PATH_MAX];                // the plugin file, e.g. /sdcard/plugins/foo/plugin.json
    char name[TRANSFER_PLUGIN_NAME_MAX + 1];        // the plugin's "name"
    char version[TRANSFER_PLUGIN_VERSION_MAX + 1];  // its "version", for the message and event
    uint32_t size;                                  // the file's size, for the event
    // Shows the message and sends the plugin_installed event once the load has ended (on the task
    // that ended it). May be NULL.
    void (*announce)(const plugin_live_job_t* job, const plugin_live_report_t* report);
};

/** The reply's loadError code for a result; NULL for PLUGIN_LIVE_LOADED. */
const char* plugin_live_code(plugin_live_result_t result);

/**
 * The free-heap floor for a live load: an estimate of the load's peak, plus a reserve that must
 * stay free for the rest of the device meanwhile.
 *
 * The part-by-part loader (mta_load_plugin_stream) holds, at its peak, the plugin built so far plus
 * its largest part (util/plugin_parts.h), as text and then as a cJSON tree. Measured on the host
 * with the device's heap model (MTA_LOAD_ARENA on) for the eleven plugins of eom-plugins, the peak
 * is 1.3 to 2.4 times the file's size (3.6 for a 712-byte one), so no factor of the size alone is
 * both safe and useful: the part decides. The estimate is
 *     the file's size (the plugin built: measured 0.63 to 1.31 times it)
 *   + 3 x the largest part (its text and tree: measured 2.4 to 4.5 times the part, the high ones
 *     small parts, which the slack covers)
 *   + PLUGIN_LIVE_SLACK_BYTES,
 * at least 1.14 times every measured peak (coyote-driver: 33220 measured, 38004 counted). A file
 * the scan cannot walk (part 0) is counted as read whole: 4 times its size plus the slack.
 *
 * PLUGIN_LIVE_RESERVE_BYTES stays free beyond that: at least 12 KB left for Wi-Fi, a reply and a
 * recording at the load's peak (owner, 2026-12-06). It is below the floor at which WebSocket
 * readings stop (WS_READINGS_MIN_FREE_HEAP, 20 KB): during a large load a client may miss
 * readings, which is all that floor is for. At 45 KB free (Wi-Fi, a client, a recording),
 * plugins up to about 15 KB (coyote-driver's shape) to 18 KB (smart-lock's) load live; ones
 * with a larger part relative to their size (hw-api-smoke-test's shape: about 10 KB), or larger
 * files, wait for the restart. A replace counts the running plugin as still there: it is freed
 * only after the new one loaded.
 */
#define PLUGIN_LIVE_RESERVE_BYTES 12288u
#define PLUGIN_LIVE_SLACK_BYTES 2048u
#define PLUGIN_LIVE_PART_FACTOR 3u
#define PLUGIN_LIVE_WHOLE_FACTOR 4u
// The largest free block must hold the loader's window and a part's text (or the whole text).
#define PLUGIN_LIVE_MIN_BLOCK_BYTES 4096u

/**
 * The free heap a load of a file of `file_size` bytes, whose largest part is `largest_part`
 * bytes (0: not known, counted as read whole), asks for.
 */
uint32_t plugin_live_heap_needed(uint32_t file_size, uint32_t largest_part);

/** The largest free block the same load needs. */
uint32_t plugin_live_block_needed(uint32_t file_size, uint32_t largest_part);

/** Whether that load may run now. */
bool plugin_live_heap_ok(
    uint32_t free_heap, uint32_t largest_block, uint32_t file_size, uint32_t largest_part
);

/**
 * The request from the web server task to the main task: one at a time. The caller holds a lock
 * around every call.
 *
 *   web server: post -> wait -> collect      (or withdraw, if the main task has not taken it)
 *   main task:  take -> load -> finish
 *
 * A request the main task has taken is waited for: the web server does not reply before the load
 * has ended. If even that wait runs out, the web server abandons it: the main task's finish then
 * ends it (its result is shown on the device and in the plugin_installed event only).
 */
typedef enum {
    PLUGIN_LIVE_IDLE = 0,
    PLUGIN_LIVE_POSTED,  // waiting for the main task
    PLUGIN_LIVE_RUNNING, // the main task is loading
    PLUGIN_LIVE_DONE,    // loaded or not: the result waits for the web server
} plugin_live_state_t;

typedef struct {
    plugin_live_state_t state;
    bool abandoned; // the web server stopped waiting for this request
    plugin_live_result_t result;
} plugin_live_box_t;

#define PLUGIN_LIVE_BOX_INIT { PLUGIN_LIVE_IDLE, false, PLUGIN_LIVE_LOADED }

/** A request is under way: another install or remove must wait. */
bool plugin_live_busy(const plugin_live_box_t* box);
/** Web server: a new request. False if one is under way. */
bool plugin_live_post(plugin_live_box_t* box);
/** Main task: take the request. False if there is none. */
bool plugin_live_take(plugin_live_box_t* box);
/** Main task: the load has ended. True if the web server is waiting for the result. */
bool plugin_live_finish(plugin_live_box_t* box, plugin_live_result_t result);
/** Web server, after waiting in vain for the take: true if withdrawn (the main task never sees it). */
bool plugin_live_withdraw(plugin_live_box_t* box);
/** Web server, after waiting in vain for the finish: the main task ends it. */
void plugin_live_abandon(plugin_live_box_t* box);
/** Web server: the result, once finished. False if not finished. */
bool plugin_live_collect(plugin_live_box_t* box, plugin_live_result_t* result);

#ifdef __cplusplus
}
#endif

#endif
