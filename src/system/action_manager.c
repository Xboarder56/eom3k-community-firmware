#include "system/action_manager.h"
#include "update_mode.h"
#include "actions/http.h"
#include "assets/icons.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "menus/index.h"
#include "orgasm_control.h"
#include "ui/control_lock.h"
#include "ui/graphics.h"
#include "util/plugin_live.h"
#include "util/plugin_toast.h"
#include "util/plugin_parts.h"
#include "util/plugin_about.h"
#include "../../lib/mt-actions/include/mt_actions.h"
#include "actions/index.h"
#include "cJSON.h"
#include "eom-hal.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "system/event_manager.h"
#include "system/plugin_config_remote.h"
#include "system/sd_writer.h"
#include "ui/toast.h"
#include "util/json_scan.h"
#include "util/file_replace.h"
#include "util/list.h"
#include "util/name_cut.h"
#include "util/plugin_files.h"
#include "util/i18n.h"
#include "util/strcase.h"
#include "util/transfer.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <esp_log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "util/idf_compat.h"

static const char* TAG = "system:action_manager";

typedef struct {
    mta_plugin_t* plugin;
    mta_scope_t* scope; // NULL for ble_driver plugins (scope is per-instance)
    char* path;         // the file it was loaded from
    plugin_about_t about; // its version and its warning's number
    bool removed;         // pluginRemove has turned its file off: it only runs until the restart
} plugin_entry_t;

static list_t _plugins = LIST_DEFAULT();

#define PLUGIN_DIR "plugins"
#define PLUGINCFG_DIR "plugincfg"

/**
 * An install sets the old plugin.json aside as plugin.prev while the new one takes its place
 * (src/api/plugins.c). A power cut between the two renames leaves only plugin.prev: put it back,
 * so the plugin that was installed before still loads. Not if there is a plugin.off: the plugin
 * was removed (pluginRemove), and a plugin.prev left beside it must not bring it back.
 */
static void restore_previous(const char* file) {
    // On the heap, as long as the path needs: a long folder name (up to 255 characters on FAT)
    // must not skip the restore.
    size_t size = strlen(file) + 1;
    char* prev = malloc(size);
    char* off = malloc(size);
    struct stat st;

    if (prev == NULL || off == NULL ||
        !plugin_file_swap_ext(prev, size, file, PLUGIN_FILE_JSON, PLUGIN_FILE_PREV) ||
        !plugin_file_swap_ext(off, size, file, PLUGIN_FILE_JSON, PLUGIN_FILE_OFF)) {
        if (prev == NULL || off == NULL) ESP_LOGE(TAG, "Out of memory checking %s", file);
        free(prev);
        free(off);
        return;
    }
    bool json_exists = stat(file, &st) == 0;
    bool prev_exists = !json_exists && stat(prev, &st) == 0;
    bool off_exists = prev_exists && stat(off, &st) == 0;

    if (off_exists) {
        ESP_LOGW(TAG, "Not restoring %s: the plugin was removed (%s)", prev, off);
    } else if (plugin_file_restore_prev(json_exists, prev_exists, off_exists)) {
        if (rename(prev, file) == 0) {
            ESP_LOGW(TAG, "Restored %s from an install that did not finish", file);
        } else {
            ESP_LOGE(TAG, "Could not restore %s from %s", file, prev);
        }
    }
    free(prev);
    free(off);
}

/**
 * Start-up guard (util/plugin_files.h): an NVS entry names the plugin file being loaded, so that
 * the next boot knows if this one ended there. NVS, not the card: an NVS write is atomic, and a
 * file written to the card at a power cut can leave the FAT damaged. Cleared after every load,
 * failed or not; a load that fails without crashing is not the guard's business.
 */
#define GUARD_NVS_NAMESPACE "eom_boot"
#define GUARD_NVS_KEY "plugin_load"

typedef struct {
    uint8_t count;
    char path[PLUGIN_FILE_PATH_MAX];
} guard_entry_t;

static nvs_handle_t _guard_nvs = 0;
static guard_entry_t _guard_last;               // what the last boot left; count 0 if nothing
static char _skipped_path[PLUGIN_FILE_PATH_MAX]; // turned off at this boot, "" if none
static const char* _skipped_reason = NULL;
static bool _skipped_off = false;

static void guard_clear(void);

static void guard_set(const char* path) {
    if (!_guard_nvs) return;
    if (strlen(path) >= sizeof(((guard_entry_t*)0)->path)) {
        // A shortened path would name another file, or none. This plugin goes unguarded, and the
        // entry of the one before goes, so that a crash here is not put down to that one.
        ESP_LOGW(TAG, "Start-up guard: path too long, not guarded: %s", path);
        guard_clear();
        return;
    }
    guard_entry_t entry = { 0 };
    entry.count = plugin_guard_next_count(
        path, _guard_last.count > 0 ? _guard_last.path : NULL, _guard_last.count
    );
    strlcpy(entry.path, path, sizeof(entry.path));
    if (nvs_set_blob(_guard_nvs, GUARD_NVS_KEY, &entry, sizeof(entry)) != ESP_OK ||
        nvs_commit(_guard_nvs) != ESP_OK) {
        ESP_LOGW(TAG, "Start-up guard: could not note %s", path);
    }
}

static void guard_clear(void) {
    if (!_guard_nvs) return;
    if (nvs_erase_key(_guard_nvs, GUARD_NVS_KEY) == ESP_OK) nvs_commit(_guard_nvs);
}

typedef enum { GUARD_OFF_RENAMED, GUARD_OFF_GONE, GUARD_OFF_FAILED } guard_off_t;

// The file the last boot ended in turned off: renamed to .off as pluginRemove does.
static guard_off_t guard_turn_off(const char* file) {
    char off[PLUGIN_FILE_PATH_MAX], prev[PLUGIN_FILE_PATH_MAX];
    struct stat st;
    if (!plugin_file_swap_ext(off, sizeof(off), file, PLUGIN_FILE_JSON, PLUGIN_FILE_OFF) ||
        !plugin_file_swap_ext(prev, sizeof(prev), file, PLUGIN_FILE_JSON, PLUGIN_FILE_PREV)) {
        return GUARD_OFF_FAILED;
    }
    if (stat(file, &st) != 0) return GUARD_OFF_GONE;
    // FAT cannot rename onto a file. The plugin.prev goes too, so the boot cannot put it back.
    unlink(off);
    if (rename(file, off) != 0) return GUARD_OFF_FAILED;
    unlink(prev);
    return GUARD_OFF_RENAMED;
}

static void guard_check(void) {
    _guard_last.count = 0;
    if (nvs_open(GUARD_NVS_NAMESPACE, NVS_READWRITE, &_guard_nvs) != ESP_OK) {
        ESP_LOGW(TAG, "Start-up guard off: NVS not available");
        _guard_nvs = 0;
        return;
    }
    size_t size = sizeof(_guard_last);
    if (nvs_get_blob(_guard_nvs, GUARD_NVS_KEY, &_guard_last, &size) != ESP_OK ||
        size != sizeof(_guard_last)) {
        _guard_last.count = 0;
        return;
    }
    _guard_last.path[sizeof(_guard_last.path) - 1] = '\0';

    esp_reset_reason_t reset = esp_reset_reason();
    bool crashed = reset == ESP_RST_PANIC || reset == ESP_RST_INT_WDT ||
                   reset == ESP_RST_TASK_WDT || reset == ESP_RST_WDT;
    plugin_guard_action_t action = plugin_guard_action(
        _guard_last.path, eom_hal_get_sd_mount_point(), crashed, _guard_last.count
    );

    if (action == PLUGIN_GUARD_RETRY) {
        ESP_LOGW(
            TAG, "The last boot was switched off while loading %s; loading it again", _guard_last.path
        );
        return;
    }
    guard_clear();
    if (action != PLUGIN_GUARD_DISABLE) {
        _guard_last.count = 0;
        return;
    }

    guard_off_t off = guard_turn_off(_guard_last.path);
    if (off == GUARD_OFF_GONE) {
        ESP_LOGW(TAG, "The last boot ended while loading %s, which is gone now", _guard_last.path);
        _guard_last.count = 0;
        return;
    }
    strlcpy(_skipped_path, _guard_last.path, sizeof(_skipped_path));
    _skipped_reason = crashed ? "crash" : "powerOff";
    _skipped_off = off == GUARD_OFF_RENAMED;
    _guard_last.count = 0;
    ESP_LOGE(
        TAG,
        "The last boot %s while loading %s (reset reason %d): %s",
        crashed ? "crashed" : "was switched off twice",
        _skipped_path,
        (int)reset,
        _skipped_off ? "renamed to .off, not loaded" : "could not rename it, not loaded"
    );
    const char* shown = _skipped_path + strlen(eom_hal_get_sd_mount_point()) + strlen("/plugins/");
    ui_toast(
        "%s\n%s\n%s",
        _("Boot failed in plugin:"),
        shown,
        _skipped_off ? _("Turned off.") : _("Skipped.")
    );
}

const char* action_manager_get_skipped_plugin(const char** reason, bool* turned_off) {
    if (_skipped_path[0] == '\0') return NULL;
    if (reason) *reason = _skipped_reason;
    if (turned_off) *turned_off = _skipped_off;
    return _skipped_path;
}

static void load_guarded(const char* file) {
    // Turned off at this boot but still there: the rename failed.
    if (_skipped_path[0] != '\0' && !strcmp(file, _skipped_path)) return;
    guard_set(file);
    action_manager_load_plugin(file);
    guard_clear();
}

void action_manager_load_all_plugins(void) {
    DIR* d;
    struct dirent* dir;
    char* path = NULL;
    asiprintf(&path, "%s/%s", eom_hal_get_sd_mount_point(), PLUGIN_DIR);
    if (path == NULL) return;

    guard_check();
    d = opendir(path);

    if (d) {
        while ((dir = readdir(d)) != NULL) {
            // Flat file: /plugins/foo.json
            if (dir->d_type == DT_REG && !strcmp(dir->d_name + strlen(dir->d_name) - 5, ".json") &&
                dir->d_name[0] != '.') {
                char* file = NULL;
                asiprintf(&file, "%s/%s", path, dir->d_name);
                if (file == NULL) break;

                load_guarded(file);
                free(file);
            }

            // Named subfolder: /plugins/foo/plugin.json
            if (dir->d_type == DT_DIR && dir->d_name[0] != '.') {
                char* file = NULL;
                asiprintf(&file, "%s/%s/plugin.json", path, dir->d_name);
                if (file != NULL) {
                    restore_previous(file);
                    FILE* probe = fopen(file, "r");
                    if (probe != NULL) {
                        fclose(probe);
                        load_guarded(file);
                    }
                    free(file);
                }
            }
        }

        closedir(d);
    }

    // Also an entry for a file that is gone now: nothing to blame at the next boot. But a file
    // that could not be turned off stays noted as if switched off twice, so that every start
    // skips it and tries the rename again, instead of crashing every other start.
    guard_clear();
    if (_skipped_path[0] != '\0' && !_skipped_off && _guard_nvs) {
        guard_entry_t entry = { .count = PLUGIN_GUARD_POWER_OFFS };
        strlcpy(entry.path, _skipped_path, sizeof(entry.path));
        if (nvs_set_blob(_guard_nvs, GUARD_NVS_KEY, &entry, sizeof(entry)) == ESP_OK) {
            nvs_commit(_guard_nvs);
        }
    }
    if (_guard_nvs) nvs_close(_guard_nvs);
    _guard_nvs = 0;
    free(path);
}

// Live loading (action_manager_live_load): what holds a running plugin outside this file. Defined
// after the loading code; a host test supplies its own.
static bool live_in_use(mta_plugin_t* plugin, const char* name);
static void live_release(mta_plugin_t* plugin);
static void live_forget(mta_plugin_t* plugin);

// 0: every plugin file is read whole and parsed as one tree, as before 2.1.1-dev.17.
#ifndef PLUGIN_LOAD_IN_PARTS
#define PLUGIN_LOAD_IN_PARTS 1
#endif

/**
 * The file a plugin is read from in parts. Plain read() and lseek(), not stdio: nothing is
 * buffered, so the loader's own 512-byte window and the part it is parsing are all that is held.
 */
typedef struct {
    int fd;
    long at; // where the next read() starts, -1 if not known
} plugin_file_t;

static size_t plugin_file_read(void* user, size_t offset, void* buffer, size_t size) {
    plugin_file_t* file = (plugin_file_t*)user;

    if (file->at != (long)offset) {
        file->at = -1;
        if (lseek(file->fd, (off_t)offset, SEEK_SET) != (off_t)offset) return 0;
    }

    size_t done = 0;

    while (done < size) {
        ssize_t got = read(file->fd, (char*)buffer + done, size - done);
        // 0: the file is shorter than it was. Under 0: the card does not answer (pulled out).
        if (got <= 0) {
            file->at = -1;
            return done;
        }
        done += (size_t)got;
    }

    file->at = (long)(offset + size);
    return size;
}

/**
 * Loads the plugin from its file a part at a time (mta_load_plugin_stream): the file is never
 * in memory whole, as text or as a cJSON tree. Gives the plugin mta_load_plugin() gives for the
 * same file. NULL if it is not loaded this way; *whole says whether reading it whole
 * (load_whole) may still load it. `about` gets what else the file says, if it is loaded.
 */
static mta_plugin_t* load_in_parts(const char* path, bool* whole, plugin_about_t* about) {
    *whole = true;
    int fd = open(path, O_RDONLY);

    if (fd < 0) {
        ESP_LOGE(TAG, "Failed to open plugin file: %s", path);
        *whole = false;
        return NULL;
    }

    mta_plugin_t* plugin = NULL;
    off_t size = lseek(fd, 0, SEEK_END);

    // A file larger than an upload may be (48 KB) is left to the whole-file path, which loads it
    // if there is memory for four times its size: what loaded before still loads, and nothing
    // larger than before does. Loaded in parts, a file of any size would fit until the plugin
    // itself had taken the memory the rest of the firmware needs.
    if (size > 0 && size <= TRANSFER_PLUGIN_MAX_BYTES) {
        plugin_file_t file = { .fd = fd, .at = -1 };
        mta_source_t source = {
            .read = plugin_file_read,
            .user = &file,
            .size = (size_t)size,
            .max_depth = TRANSFER_PLUGIN_MAX_DEPTH,
        };
        mta_load_result_t result = mta_load_plugin_stream(&plugin, &source);

        if (result == MTA_LOAD_READ_FAILED) {
            ESP_LOGE(TAG, "Failed to read plugin file (card removed?): %s", path);
            *whole = false;
        } else if (result == MTA_LOAD_NOT_LOADED) {
            // Reading it whole needs more memory, not less.
            ESP_LOGE(TAG, "Out of memory, or over a plugin limit: %s", path);
            ESP_LOGE(
                TAG,
                "Free memory: %u, largest free block: %u",
                (unsigned)esp_get_free_heap_size(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT)
            );
            *whole = false;
        } else if (result != MTA_LOAD_OK) {
            ESP_LOGW(TAG, "Not loaded in parts, reading it whole: %s", path);
        } else {
            plugin_about_read(plugin_file_read, &file, (size_t)size, about);
        }
    }

    // Closed before the settings file is opened.
    close(fd);
    return plugin;
}

/**
 * Loads the plugin by reading its file whole and parsing it as one cJSON tree: the way every
 * plugin was loaded before 2.1.1-dev.17. Kept for what load_in_parts() does not take: a file
 * that is not one JSON object, is malformed (this path says where), is nested too deep or is
 * larger than an upload. Needs about four times the file's size.
 */
static mta_plugin_t* load_whole(const char* path) {
    long fsize;
    size_t result;
    char* buffer = NULL;
    cJSON* plugin_json = NULL;
    mta_plugin_t* plugin = NULL;
    FILE* f = fopen(path, "r");

    if (!f) {
        ESP_LOGE(TAG, "Failed to open plugin file: %s", path);
        return NULL;
    }

    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    rewind(f);

    // ftell gives -1 if the size could not be read: the buffer and the read below must not be
    // sized from that.
    if (fsize < 0) {
        ESP_LOGE(TAG, "Failed to read the size of plugin file: %s", path);
        goto cleanup;
    }

    buffer = (char*)malloc(fsize + 1);

    if (!buffer) {
        ESP_LOGE(TAG, "Failed to allocate memory for plugin file buffer: %s", path);
        goto cleanup;
    }

    result = fread(buffer, 1, fsize, f);
    buffer[fsize] = '\0';

    // The file is not needed again. Closed here, its read buffer is not held while the plugin is
    // parsed and loaded (the point of least free memory), and it is not open at the same time
    // as the settings file below.
    fclose(f);
    f = NULL;

    if (result != fsize) {
        ESP_LOGE(TAG, "Failed to read entire plugin file: %s", path);
        goto cleanup;
    }

    // An upload deeper than this is refused, but a file copied onto the card is not checked
    // there. cJSON recurses once per level, on the stack of the task that loads plugins.
    int depth = json_scan_depth(buffer, fsize);
    if (depth > TRANSFER_PLUGIN_MAX_DEPTH) {
        ESP_LOGE(
            TAG,
            "Plugin file nested %d levels deep, at most %d: not loaded: %s",
            depth,
            TRANSFER_PLUGIN_MAX_DEPTH,
            path
        );
        goto cleanup;
    }

    plugin_json = cJSON_ParseWithLength(buffer, fsize);

    if (plugin_json == NULL) {
        ESP_LOGE(TAG, "Failed to parse plugin JSON: %s", path);
        const char* error_ptr = cJSON_GetErrorPtr();
        if (error_ptr) {
            ESP_LOGE(TAG, "Error before: %s", error_ptr);
        }
        goto cleanup;
    }

    // Everything mta_load_plugin needs is duplicated out of buffer via cJSON
    // already; drop it now instead of holding it until cleanup so it isn't
    // resident alongside the cJSON tree during parsing.
    free(buffer);
    buffer = NULL;

    mta_load_plugin(&plugin, plugin_json);

cleanup:
    // mta_load_plugin has fully copied what it needs out of the cJSON tree (including
    // duplicating the config schema): freed here, it is not kept through the config-file read
    // and the duplicate check.
    cJSON_Delete(plugin_json);
    free(buffer);
    if (f) fclose(f);
    return plugin;
}

static void entry_free(plugin_entry_t* entry) {
    if (entry->scope) mta_scope_destroy(entry->scope);
    mta_plugin_free(entry->plugin);
    free(entry->plugin);
    free(entry->path);
    free(entry);
}

/**
 * Loads the plugin in `path` with its saved settings and scope, as an entry that is not in the
 * list yet. NULL if it did not load. On the paths that drop the plugin, mta_plugin_free releases
 * what it holds and free() the struct itself, as mt-actions does when a load fails (load_abandon).
 */
static plugin_entry_t* load_entry(const char* path, bool whole_ok) {
    ESP_LOGI(TAG, "Loading plugin: %s", path);
    mta_plugin_t* plugin = NULL;
    bool whole = true;
    plugin_about_t about = { "", "" };

#if PLUGIN_LOAD_IN_PARTS
    plugin = load_in_parts(path, &whole, &about);
#endif
    // whole_ok false: the caller counted on the part-by-part loader's memory (a live load).
    if (plugin == NULL && whole && !whole_ok) {
        ESP_LOGW(TAG, "Not loaded in parts, and not read whole now: %s", path);
        return NULL;
    }
    if (plugin == NULL && whole) plugin = load_whole(path);

    if (plugin == NULL) {
        ESP_LOGE(TAG, "Failed to load plugin: %s", path);
        return NULL;
    }

    // Load user config from /plugincfg/<name>.json
    const char* plugin_name = mta_plugin_get_name(plugin);
    cJSON* user_config = NULL;

    if (plugin_name) {
        char* config_path = NULL;
        asiprintf(
            &config_path, "%s/%s/%s.json", eom_hal_get_sd_mount_point(), PLUGINCFG_DIR, plugin_name
        );

        if (config_path) {
            // Or <name>.json.tmp, if a save was cut short after it removed <name>.json.
            FILE* cfg_file = file_replace_open_read(config_path);
            if (cfg_file) {
                fseek(cfg_file, 0, SEEK_END);
                long cfg_size = ftell(cfg_file);
                rewind(cfg_file);

                char* cfg_buffer = cfg_size >= 0 ? (char*)malloc(cfg_size + 1) : NULL;
                if (cfg_buffer) {
                    size_t cfg_read = fread(cfg_buffer, 1, cfg_size, cfg_file);
                    cfg_buffer[cfg_size] = '\0';

                    if (cfg_read == cfg_size) {
                        user_config = cJSON_ParseWithLength(cfg_buffer, cfg_size);
                    }

                    free(cfg_buffer);
                }

                fclose(cfg_file);
            }

            free(config_path);
        }
    }

    mta_plugin_set_config(plugin, user_config);
    if (user_config) cJSON_Delete(user_config);

    plugin_entry_t* entry = malloc(sizeof(plugin_entry_t));

    if (!entry) {
        ESP_LOGE(
            TAG,
            "Failed to allocate (%zu) memory for plugin entry: %s",
            sizeof(plugin_entry_t),
            path
        );
        ESP_LOGE(TAG, "Free memory: %zu", esp_get_free_heap_size());
        ESP_LOGE(
            TAG, "Largest free block: %zu", heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT)
        );
        mta_plugin_free(plugin);
        free(plugin);
        return NULL;
    }

    entry->plugin = plugin;
    entry->scope = NULL;
    entry->about = about;
    entry->removed = false;
    entry->path = strdup(path);

    if (entry->path == NULL) {
        ESP_LOGE(TAG, "Out of memory for the path of plugin: %s", path);
        mta_plugin_free(plugin);
        free(plugin);
        free(entry);
        return NULL;
    }

    const char* plugin_type = mta_plugin_get_type(plugin);

    if (!plugin_type || strcmp(plugin_type, "ble_driver") != 0) {
        entry->scope = mta_scope_create();
        if (entry->scope) {
            mta_init_scope_from_plugin_vars(plugin, entry->scope);
        }
    }

    return entry;
}

static void log_loaded(const plugin_entry_t* entry) {
    const char* plugin_name = mta_plugin_get_name(entry->plugin);
    ESP_LOGI(TAG, "Plugin '%s' loaded successfully from: %s", plugin_name, entry->path);
    ESP_LOGI(
        TAG,
        "Heap after loading '%s': free %u, lowest since boot %u",
        plugin_name,
        esp_get_free_heap_size(),
        esp_get_minimum_free_heap_size()
    );
}

void action_manager_load_plugin(const char* path) {
    plugin_entry_t* entry = load_entry(path, true);
    if (entry == NULL) return;

    // Reject duplicate plugin names (e.g. both flat file and subfolder present).
    const char* plugin_name = mta_plugin_get_name(entry->plugin);
    if (plugin_name && action_manager_find_plugin(plugin_name)) {
        ESP_LOGW(TAG, "Plugin '%s' already loaded, skipping duplicate from: %s", plugin_name, path);
        entry_free(entry);
        return;
    }

    if (list_add(&_plugins, (void*)entry) == NULL) {
        ESP_LOGE(TAG, "Out of memory for the list entry of plugin: %s", path);
        entry_free(entry);
        return;
    }
    log_loaded(entry);
}

/**
 * Plugins are loaded, replaced and freed on the main task only. Other tasks walk the list too:
 * the web server (pluginList, pluginEvent, an event such as mode_set dispatched there), the plugin
 * task (an event a driver plugin causes is dispatched to the feature plugins there) and the
 * Bluetooth host (scan results). They do so between action_manager_read_begin() and _end(), and a
 * replaced entry is freed only once no task is between the two: until then it waits as _retired.
 *
 * A replace stores the new entry in the old one's list node with one pointer write, so a walk sees
 * either the old plugin or the new one, never neither or both; a new plugin's node is complete
 * before it is linked in.
 */
static volatile int _readers = 0;
static plugin_entry_t* _retired = NULL; // main task only

void action_manager_read_begin(void) {
    __atomic_add_fetch(&_readers, 1, __ATOMIC_SEQ_CST);
}

void action_manager_read_end(void) {
    __atomic_sub_fetch(&_readers, 1, __ATOMIC_SEQ_CST);
}

static void free_retired(void) {
    if (_retired == NULL || __atomic_load_n(&_readers, __ATOMIC_SEQ_CST) != 0) return;
    // A request the old plugin started on another task after it was replaced: its response
    // goes nowhere, not to whatever is allocated at this address next.
    live_forget(_retired->plugin);
    // No handler of it runs any more. A replace is refused while a plugin has the motor, but it may
    // have taken it since.
    orgasm_control_plugin_gone(_retired->plugin);
    ESP_LOGI(TAG, "Freed the replaced plugin from: %s", _retired->path);
    entry_free(_retired);
    _retired = NULL;
}

// The node of plugin `name`, ignoring case as FAT does (action_manager_get_plugin_path).
static list_node_t* find_node(const char* name) {
    for (list_node_t* node = _plugins._first; node != NULL; node = node->next) {
        plugin_entry_t* entry = (plugin_entry_t*)node->data;
        const char* n = entry ? mta_plugin_get_name(entry->plugin) : NULL;
        if (n && strcasecmp(n, name) == 0) return node;
    }
    return NULL;
}

static bool list_append(plugin_entry_t* entry) {
    list_node_t* node = (list_node_t*)malloc(sizeof(list_node_t));
    if (node == NULL) return false;
    node->data = entry;
    node->next = NULL;
    // The node is complete before another task can reach it.
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (_plugins._last != NULL) {
        _plugins._last->next = node;
    } else {
        _plugins._first = node;
    }
    _plugins._last = node;
    return true;
}

/**
 * Loads plugin `name` from `path` while the device runs, next to a running plugin of that name if
 * there is one, which it then replaces: a plugin that does not load leaves the old one running.
 * Main task, outside every read section.
 */
static void live_swap(const char* path, const char* name, plugin_live_report_t* report) {
    struct stat st;

    free_retired();
    if (_retired != NULL) {
        // Another task is still walking the list since the last replace.
        report->result = PLUGIN_LIVE_BUSY;
        return;
    }
    if (stat(path, &st) != 0 || st.st_size <= 0) {
        ESP_LOGE(TAG, "Live load: cannot read %s", path);
        report->result = PLUGIN_LIVE_LOAD_FAILED;
        return;
    }

    uint32_t size = (uint32_t)st.st_size;
    // The largest part the loader will hold (util/plugin_parts.h): one read of the file, no
    // allocation. 0 (not a text it walks, or the card failed): counted as read whole.
    uint32_t part = 0;
    if (size <= TRANSFER_PLUGIN_MAX_BYTES) {
        int fd = open(path, O_RDONLY);
        if (fd >= 0) {
            plugin_file_t file = { .fd = fd, .at = -1 };
            part = (uint32_t)plugin_largest_part(plugin_file_read, &file, size);
            close(fd);
        }
    }
    uint32_t largest = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
    report->free_heap = (uint32_t)esp_get_free_heap_size();
    report->heap_needed = plugin_live_heap_needed(size, part);
    if (!plugin_live_heap_ok(report->free_heap, largest, size, part)) {
        ESP_LOGW(
            TAG, "Live load of %s refused: free heap %u (largest block %u), needs %u (largest part %u)",
            path, (unsigned)report->free_heap, (unsigned)largest, (unsigned)report->heap_needed,
            (unsigned)part
        );
        report->result = PLUGIN_LIVE_LOW_MEMORY;
        return;
    }

    list_node_t* node = find_node(name);
    plugin_entry_t* old = node != NULL ? (plugin_entry_t*)node->data : NULL;

    if (old != NULL && live_in_use(old->plugin, mta_plugin_get_name(old->plugin))) {
        report->result = PLUGIN_LIVE_IN_USE;
        return;
    }

    // Read whole only if that was what the floor counted (part 0).
    plugin_entry_t* entry = load_entry(path, part == 0);
    if (entry == NULL) {
        report->result = PLUGIN_LIVE_LOAD_FAILED;
        return;
    }

    // The upload checked the file's "name"; the loader must have read the same.
    const char* loaded_name = mta_plugin_get_name(entry->plugin);
    if (loaded_name == NULL || strcasecmp(loaded_name, name) != 0) {
        ESP_LOGE(TAG, "Live load: %s gave plugin '%s', not '%s'", path, loaded_name ? loaded_name : "", name);
        entry_free(entry);
        report->result = PLUGIN_LIVE_LOAD_FAILED;
        return;
    }

    if (old != NULL) {
        live_release(old->plugin);
        // live_in_use refused a plugin holding the controls lock, but it runs on its own task and
        // may have locked them since: its lock goes with it (the new one does not know of it).
        // Before the swap, which nothing can fail after: once the new plugin is in the list, a
        // lock of the same name may be its own.
        const char* old_name = mta_plugin_get_name(old->plugin);
        if (old_name != NULL && control_lock_release_if_owner(old_name)) {
            ESP_LOGI(TAG, "The replaced plugin held the control lock: unlocked");
        }
        __atomic_store_n(&node->data, (void*)entry, __ATOMIC_SEQ_CST);
        _retired = old;
        report->unloaded_old = true;
        ESP_LOGI(TAG, "Plugin '%s' replaced", loaded_name);
        free_retired();
    } else if (!list_append(entry)) {
        ESP_LOGE(TAG, "Out of memory for the list entry of plugin: %s", path);
        entry_free(entry);
        report->result = PLUGIN_LIVE_LOAD_FAILED;
        return;
    }

    log_loaded(entry);
    report->result = PLUGIN_LIVE_LOADED;
}

void action_manager_dispatch_event(const char* event, int arg) {
    if (update_mode_active() || strncmp("EVT_", event, 4)) return;

    // Raised from inside a plugin's handler (request_motor_control sets the output mode, which
    // sends EVT_MODE_SET): dispatched on this task once that handler has returned, not inside it.
    // Inside it, every plugin's handler would start every other's afresh, without end when they
    // answer each other's event. The motor change itself is already made; only the plugins hear
    // of it later. "Later" is still before this loop (if the handler ran from it) goes on to the
    // next plugin: mt-actions makes the kept dispatch when the handler's own invoke returns, so
    // the next plugin's handler sees the mode it announced, as before.
    if (mta_defer_dispatch(action_manager_dispatch_event, event, arg)) return;

    // evt_name will hold the string representation of the event name in snake_case.
    // This runs for every event, the main loop's tick included, so the name is built on the
    // stack: the firmware's own names fit (the longest is 14 characters). A longer one gets a
    // heap block.
    size_t evt_name_len = strlen(event + 4);
    char evt_name_buf[32];
    char* evt_name = evt_name_buf;

    if (evt_name_len >= sizeof(evt_name_buf)) {
        evt_name = (char*)malloc(evt_name_len + 1);
        if (evt_name == NULL) return;
    }

    for (size_t i = 0; i < evt_name_len; i++) {
        evt_name[i] = tolower((unsigned char)(event[4 + i]));
    }

    evt_name[evt_name_len] = '\0';

    plugin_entry_t* entry = NULL;

    action_manager_read_begin();
    list_foreach(_plugins, entry) {
        const char* type = mta_plugin_get_type(entry->plugin);
        if (type && strcmp(type, "ble_driver") == 0) continue;

        ESP_LOGD(
            TAG,
            "Dispatching event '%s' to plugin '%s' with: arg=%d",
            evt_name,
            mta_plugin_get_name(entry->plugin),
            arg
        );

        mta_event_invoke_with_args_scope(
            entry->plugin,
            evt_name,
            (mta_arg_t[]){ { .type = MTA_ARG_INT, .val.i = (arg) } },
            1,
            entry->scope,
            NULL
        );
    }
    action_manager_read_end();

    if (evt_name != evt_name_buf) free(evt_name);
}

void action_manager_event_handler(
    const char* event,
    EVENT_HANDLER_ARG_TYPE event_arg_ptr,
    int event_arg_int,
    EVENT_HANDLER_ARG_TYPE handler_arg
) {
    action_manager_dispatch_event(event, event_arg_int);
}

static portMUX_TYPE _toast_lock = portMUX_INITIALIZER_UNLOCKED; // plugins run on two tasks
static plugin_toast_t _error_toasts;

static void action_manager_error_reporter(
    mta_plugin_t* plugin, const char* msg, int kind_int, void* user_data
) {
    (void)user_data;
    const char* plugin_name = plugin ? mta_plugin_get_name(plugin) : NULL;
    const char* kind_str = mta_runtime_error_kind_str((mta_runtime_error_kind_t)kind_int);

    ESP_LOGE(TAG, "[%s] %s: %s", plugin_name ? plugin_name : "?", kind_str, msg);
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    portENTER_CRITICAL(&_toast_lock);
    bool show = plugin_toast_due(&_error_toasts, plugin_name, now_ms);
    portEXIT_CRITICAL(&_toast_lock);
    if (show) ui_toast("Plugin error (%s)\n%s", plugin_name ? plugin_name : "?", msg);
    // If it has the motor and only fails, the motor stops. A driver plugin's failures are counted per
    // toy, where its handlers are called (plugin_driver.c).
    orgasm_control_plugin_error(plugin);
}

void action_manager_init(void) {
    ESP_LOGI(TAG, "Initializing action manager...");

    mta_init_builtins();
    actions_register_all();

    mta_set_error_reporter(action_manager_error_reporter, NULL);
    mta_set_config_save_handler(action_manager_save_plugin_config, NULL);

    event_manager_register_handler(EVT_ALL, action_manager_event_handler, NULL);

    ESP_LOGI(TAG, "Action manager initialized");
}

size_t action_manager_get_plugin_count(void) {
    size_t count = 0;
    list_node_t* node = _plugins._first;
    while (node) {
        count++;
        node = node->next;
    }
    return count;
}

mta_plugin_t* action_manager_get_plugin(size_t index) {
    size_t i = 0;
    list_node_t* node = _plugins._first;

    while (node) {
        if (i == index) {
            plugin_entry_t* entry = (plugin_entry_t*)node->data;
            return entry ? entry->plugin : NULL;
        }

        i++;
        node = node->next;
    }

    return NULL;
}

const plugin_about_t* action_manager_get_plugin_about(const mta_plugin_t* plugin) {
    static const plugin_about_t nothing = { "", "" };
    plugin_entry_t* entry = NULL;

    list_foreach(_plugins, entry) {
        if (entry->plugin == plugin) return &entry->about;
    }

    return &nothing;
}

void action_manager_note_removed(const char* name, bool removed) {
    list_node_t* node = find_node(name);
    if (node != NULL) ((plugin_entry_t*)node->data)->removed = removed;
}

bool action_manager_plugin_removed(const mta_plugin_t* plugin) {
    plugin_entry_t* entry = NULL;

    list_foreach(_plugins, entry) {
        if (entry->plugin == plugin) return entry->removed;
    }

    return false;
}

mta_plugin_t* action_manager_find_plugin(const char* name) {
    if (!name) return NULL;
    plugin_entry_t* entry = NULL;

    list_foreach(_plugins, entry) {
        const char* plugin_name = mta_plugin_get_name(entry->plugin);
        if (plugin_name && strcmp(plugin_name, name) == 0) return entry->plugin;
    }

    return NULL;
}

const char* action_manager_get_plugin_path(const char* name) {
    if (!name) return NULL;
    plugin_entry_t* entry = NULL;

    list_foreach(_plugins, entry) {
        const char* plugin_name = mta_plugin_get_name(entry->plugin);
        // Ignoring case, as FAT does: "Foo" and "foo" have the same files.
        if (plugin_name && strcasecmp(plugin_name, name) == 0) return entry->path;
    }

    return NULL;
}

bool action_manager_release_lock_of(const char* name) {
    if (!name) return false;
    bool released = false;
    plugin_entry_t* entry = NULL;

    action_manager_read_begin();
    list_foreach(_plugins, entry) {
        const char* plugin_name = mta_plugin_get_name(entry->plugin);
        // The lock's owner is the plugin's own spelling of its name.
        if (plugin_name && strcasecmp(plugin_name, name) == 0) {
            released = control_lock_release_if_owner(plugin_name);
            break;
        }
    }
    action_manager_read_end();
    return released;
}

bool action_manager_stop_motor_of(const char* name) {
    if (!name) return false;
    char cut[NAME_CUT_PLUGIN_MAX + 1], owner[NAME_CUT_PLUGIN_MAX + 1];
    name_cut(cut, sizeof(cut), name);
    orgasm_control_get_plugin_owner(owner, sizeof(owner)); // "" if no plugin has the motor
    if (owner[0] == '\0' || strcasecmp(cut, owner) != 0) return false;
    orgasm_control_stop();
    return true;
}

int action_manager_invoke_plugin_event(mta_plugin_t* plugin, const char* event, int arg) {
    plugin_entry_t* entry = NULL;
    int result = -2;

    action_manager_read_begin();
    list_foreach(_plugins, entry) {
        if (entry->plugin != plugin) continue;
        if (entry->scope == NULL) break;

        result = mta_event_invoke_with_args_scope(
            plugin,
            event,
            (mta_arg_t[]){ { .type = MTA_ARG_INT, .val.i = arg } },
            1,
            entry->scope,
            NULL
        );
        break;
    }
    action_manager_read_end();

    return result;
}

bool action_manager_save_plugin_config(mta_plugin_t* plugin, void* user_data) {
    if (!plugin) return false;

    const char* plugin_name = mta_plugin_get_name(plugin);
    if (!plugin_name) return false;

    // Serialized here, on the caller's task (the plugin is not used after this returns); the
    // card is written by the SD writer's task (system/sd_writer.h), which also makes the
    // plugincfg folder on a first save.
    cJSON* config_json = mta_plugin_serialize_config(plugin);
    if (!config_json) return false;
    char* json_str = cJSON_PrintUnformatted(config_json);
    cJSON_Delete(config_json);

    bool queued = action_manager_save_plugin_config_text(plugin, json_str);
    free(json_str);
    return queued;
}

bool action_manager_save_plugin_config_text(mta_plugin_t* plugin, const char* json_str) {
    const char* plugin_name = plugin ? mta_plugin_get_name(plugin) : NULL;
    if (!plugin_name || !json_str) return false;

    char* config_path = NULL;
    asiprintf(
        &config_path, "%s/%s/%s.json", eom_hal_get_sd_mount_point(), PLUGINCFG_DIR, plugin_name
    );

    bool queued = config_path != NULL && sd_writer_put_text(config_path, json_str, "Save failed");
    free(config_path);
    return queued;
}

// ---- Live loading: the web server asks, the main task loads ----

static bool driver_uses(mta_plugin_t* plugin);

typedef struct {
    mta_plugin_t* plugin;
    bool found;
} driver_find_t;

static void driver_find_cb(mta_driver_instance_t* instance, void* arg) {
    driver_find_t* f = (driver_find_t*)arg;
    if (mta_driver_instance_get_plugin(instance) == f->plugin) f->found = true;
}

static bool driver_uses(mta_plugin_t* plugin) {
    driver_find_t f = { .plugin = plugin, .found = false };
    mta_driver_instance_foreach(driver_find_cb, &f);
    return f.found;
}

/**
 * A running plugin that cannot be replaced now. A driver plugin bound to a device: its driver
 * instance holds the plugin and runs on the plugin task. A plugin that holds the controls lock
 * (lock_controls, the last to lock them): the new one would start without knowing it holds the
 * lock, and only the escape hatch would undo it.
 */
static bool live_in_use(mta_plugin_t* plugin, const char* name) {
    if (driver_uses(plugin)) {
        ESP_LOGW(TAG, "Live load: plugin '%s' drives a connected device", name ? name : "?");
        return true;
    }
    if (name != NULL && control_lock_held_by(name)) {
        ESP_LOGW(TAG, "Live load: plugin '%s' has locked the controls", name);
        return true;
    }
    return false;
}

/**
 * Before the old plugin leaves the list: what holds it on the main task lets go. The plugin
 * settings menus keep it in their items, so they close; its pending HTTP request (feature
 * plugins) is answered to nobody. Events need nothing: they reach plugins through the list.
 */
static void live_release(mta_plugin_t* plugin) {
    if (plugin_settings_menu_close()) ESP_LOGI(TAG, "Live load: closed the plugin settings menu");
    action_http_forget_plugin(plugin);
}

static void live_forget(mta_plugin_t* plugin) {
    action_http_forget_plugin(plugin);
}

// How long the web server waits for the main task to take a request, and then for the load.
#define LIVE_TAKE_MS 3000
#define LIVE_RUN_MS 20000
#define LIVE_POLL_MS 10

static portMUX_TYPE _live_lock = portMUX_INITIALIZER_UNLOCKED;
static plugin_live_box_t _live_box = PLUGIN_LIVE_BOX_INIT;
// The request while there is one: a copy, as the web server may stop waiting for it. Whoever ends
// it frees it, the main task that took it or the web server that withdrew it.
static plugin_live_job_t* _live_job = NULL;
static plugin_live_report_t _live_report; // under _live_lock

bool action_manager_live_busy(void) {
    portENTER_CRITICAL(&_live_lock);
    bool busy = plugin_live_busy(&_live_box);
    portEXIT_CRITICAL(&_live_lock);
    return busy;
}

static void live_run(const plugin_live_job_t* job, plugin_live_report_t* report) {
    if (update_mode_active()) {
        report->result = PLUGIN_LIVE_UPDATING;
        return;
    }
    if (orgasm_control_get_output_mode() != OC_MANUAL_CONTROL || eom_hal_get_motor_speed() > 0) {
        report->result = PLUGIN_LIVE_SESSION_ACTIVE;
        return;
    }

    // The start-up guard, as for a load at start-up: if this crashes the device, the next start
    // turns the plugin off instead of crashing again.
    bool guarded = nvs_open(GUARD_NVS_NAMESPACE, NVS_READWRITE, &_guard_nvs) == ESP_OK;
    if (!guarded) _guard_nvs = 0;
    _guard_last.count = 0;
    guard_set(job->path);

    live_swap(job->path, job->name, report);

    guard_clear();
    if (guarded) nvs_close(_guard_nvs);
    _guard_nvs = 0;

    if (report->result == PLUGIN_LIVE_LOADED) ui_set_icon(UI_ICON_PLUG, PLUGIN_ICON_ACTIVE);
}

void action_manager_poll(void) {
    free_retired();
    // pluginConfig and pluginConfigSet (system/plugin_config_remote.h).
    plugin_config_poll();

    portENTER_CRITICAL(&_live_lock);
    bool taken = plugin_live_take(&_live_box);
    portEXIT_CRITICAL(&_live_lock);
    if (!taken) return;

    plugin_live_job_t* job = _live_job;
    _live_job = NULL;
    plugin_live_report_t report = { .result = PLUGIN_LIVE_LOADED };
    live_run(job, &report);
    ESP_LOGI(
        TAG, "Live load of '%s': %s", job->name,
        report.result == PLUGIN_LIVE_LOADED ? "loaded" : plugin_live_code(report.result)
    );

    // The message and the event go out before the web server is told, so they come first.
    if (job->announce != NULL) job->announce(job, &report);
    free(job);

    portENTER_CRITICAL(&_live_lock);
    _live_report = report;
    plugin_live_finish(&_live_box, report.result);
    portEXIT_CRITICAL(&_live_lock);
}

void action_manager_live_load(const plugin_live_job_t* job, plugin_live_report_t* report) {
    *report = (plugin_live_report_t){ .result = PLUGIN_LIVE_BUSY };

    plugin_live_job_t* copy = malloc(sizeof(*copy));
    if (copy != NULL) *copy = *job;

    portENTER_CRITICAL(&_live_lock);
    bool posted = copy != NULL && !plugin_live_busy(&_live_box);
    if (posted) {
        _live_job = copy;
        plugin_live_post(&_live_box);
    }
    portEXIT_CRITICAL(&_live_lock);

    if (!posted) {
        free(copy);
        if (job->announce != NULL) job->announce(job, report);
        return;
    }

    TickType_t start = xTaskGetTickCount();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(LIVE_POLL_MS));
        TickType_t waited = xTaskGetTickCount() - start;
        plugin_live_result_t result;
        bool withdrawn = false, abandoned = false;

        portENTER_CRITICAL(&_live_lock);
        bool done = plugin_live_collect(&_live_box, &result);
        if (done) {
            *report = _live_report;
        } else if (waited >= pdMS_TO_TICKS(LIVE_TAKE_MS) && plugin_live_withdraw(&_live_box)) {
            _live_job = NULL; // the copy is this task's again
            withdrawn = true;
        } else if (waited >= pdMS_TO_TICKS(LIVE_TAKE_MS + LIVE_RUN_MS)) {
            plugin_live_abandon(&_live_box);
            abandoned = true;
        }
        portEXIT_CRITICAL(&_live_lock);

        if (done) return;
        if (withdrawn) {
            // The main task never saw it: the message and the event are this task's to send.
            free(copy);
            ESP_LOGW(TAG, "Live load of '%s': the main task did not take it", job->name);
            report->result = PLUGIN_LIVE_BUSY;
            if (job->announce != NULL) job->announce(job, report);
            return;
        }
        if (abandoned) {
            ESP_LOGW(TAG, "Live load of '%s': still running, not waiting any longer", job->name);
            report->result = PLUGIN_LIVE_PENDING;
            return;
        }
    }
}
