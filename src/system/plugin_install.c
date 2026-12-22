#include "system/plugin_install.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "util/plugin_files.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char* TAG = "plugin_install";

#define PLUGIN_DIR "plugins"
#define PLUGIN_FILE "plugin.json"
#define EXT_LEN 5
// Next to the plugin file. Neither name ends in ".json", so the loader passes them over.
#define TEMP_EXT ".part"

#define VERIFY_BUFFER_BYTES 1024
// A file no part of which has come for this long counts as abandoned for plugin_install_active().
#define STALE_MS 30000u

static struct {
    volatile bool active;
    // Time of the begin or the latest part in ms. 32 bits: other tasks read it while this one writes
    // it, and a 64-bit value is not stored in one step here.
    volatile uint32_t last_ms;
    // 1 KB, from the begin until plugin_install_release(). Other tasks never look at it.
    plugin_install_file_t* file;
} install;

static uint32_t _now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

bool plugin_install_active(void) {
    // The stored time is read first, so it is never later than the time it is compared with.
    // Unsigned difference: right across the 49.7-day wrap of the 32-bit time.
    uint32_t last = install.last_ms;
    return install.active && _now_ms() - last < STALE_MS;
}

const plugin_install_file_t* plugin_install_current(void) {
    return install.active ? install.file : NULL;
}

const plugin_install_file_t* plugin_install_last(void) {
    return install.file;
}

void plugin_install_abandon(void) {
    if (install.active) unlink(install.file->temp);
    install.active = false;
}

void plugin_install_release(void) {
    if (install.active) return;
    free(install.file);
    install.file = NULL;
}

/** `path` with its ".json" replaced by `ext` (which is as long). */
static void _sibling(char* out, const char* path, const char* ext) {
    size_t len = strlen(path);
    memcpy(out, path, len - EXT_LEN);
    strcpy(out + len - EXT_LEN, ext);
}

static bool _exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static bool _find_target(
    const char* mount, const char* name, const char* loaded, char* target, bool* make_folder
) {
    size_t len = loaded != NULL ? strlen(loaded) : 0;
    *make_folder = false;

    if (loaded != NULL) {
        if (len <= EXT_LEN || len >= PLUGIN_INSTALL_PATH_MAX ||
            strcmp(loaded + len - EXT_LEN, PLUGIN_FILE_JSON)) {
            return false;
        }
        strcpy(target, loaded);
        return true;
    }

    *make_folder = true;
    int n = snprintf(
        target, PLUGIN_INSTALL_PATH_MAX, "%s/%s/%s/%s", mount, PLUGIN_DIR, name, PLUGIN_FILE
    );
    return n > 0 && n < PLUGIN_INSTALL_PATH_MAX;
}

static bool _make_dir(const char* path) {
    return mkdir(path, 0775) == 0 || errno == EEXIST || _exists(path);
}

plugin_install_err_t plugin_install_begin(
    const char* mount, const char* name, const char* loaded, uint32_t size, bool has_crc,
    uint32_t crc
) {
    if (size > TRANSFER_PLUGIN_MAX_BYTES) return PLUGIN_INSTALL_TOO_LARGE;

    // One left unfinished, by this client or another, ends here.
    plugin_install_abandon();
    if (install.file == NULL) install.file = malloc(sizeof(*install.file));
    if (install.file == NULL) return PLUGIN_INSTALL_NO_MEMORY;
    plugin_install_file_t* file = install.file;

    bool make_folder = false;
    if (!_find_target(mount, name, loaded, file->target, &make_folder)) {
        return PLUGIN_INSTALL_NO_TARGET;
    }
    _sibling(file->temp, file->target, TEMP_EXT);

    if (make_folder) {
        char folder[PLUGIN_INSTALL_PATH_MAX];
        snprintf(folder, sizeof(folder), "%s/%s", mount, PLUGIN_DIR);
        bool made = _make_dir(folder);
        // The target is <folder>/<name>/plugin.json: cut it back to <folder>/<name>.
        strcpy(folder, file->target);
        *strrchr(folder, '/') = '\0';
        if (!made || !_make_dir(folder)) return PLUGIN_INSTALL_NO_FOLDER;
    }

    unlink(file->temp);
    FILE* f = fopen(file->temp, "wb");
    if (f == NULL || fclose(f) != 0) return PLUGIN_INSTALL_CARD;

    transfer_upload_begin(&file->upload, size, TRANSFER_PLUGIN_MAX_BYTES, has_crc, crc);
    strcpy(file->name, name);
    file->replaces = _exists(file->target);
    install.last_ms = _now_ms();
    install.active = true;
    return PLUGIN_INSTALL_OK;
}

static long _file_size(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long)st.st_size : -1;
}

plugin_install_err_t plugin_install_add(uint32_t offset, const uint8_t* data, size_t len) {
    plugin_install_file_t* file = install.file;
    install.last_ms = _now_ms();

    transfer_err_t err = transfer_upload_chunk(&file->upload, offset, data, len);
    if (err == TRANSFER_ERR_OFFSET) return PLUGIN_INSTALL_OFFSET;
    if (err == TRANSFER_ERR_OVERFLOW) return PLUGIN_INSTALL_OVERFLOW;
    if (err != TRANSFER_OK) {
        plugin_install_abandon();
        return PLUGIN_INSTALL_CONTENT;
    }

    // The part file must hold exactly what was accepted before this.
    FILE* f = _file_size(file->temp) == (long)offset ? fopen(file->temp, "ab") : NULL;
    bool written = f != NULL && fwrite(data, 1, len, f) == len;
    if (f != NULL && fclose(f) != 0) written = false;
    if (!written) {
        plugin_install_abandon();
        return PLUGIN_INSTALL_CARD;
    }
    return PLUGIN_INSTALL_OK;
}

plugin_install_err_t plugin_install_check(void) {
    transfer_err_t err = transfer_upload_finish(&install.file->upload, install.file->name);
    if (err == TRANSFER_OK) return PLUGIN_INSTALL_OK;
    plugin_install_abandon();
    switch (err) {
    case TRANSFER_ERR_CRC: return PLUGIN_INSTALL_CRC;
    case TRANSFER_ERR_NAME: return PLUGIN_INSTALL_NAME;
    case TRANSFER_ERR_INCOMPLETE: return PLUGIN_INSTALL_INCOMPLETE;
    default: return PLUGIN_INSTALL_CONTENT;
    }
}

/** The file on the card is what was sent: same length, same checksum. */
static bool _verify_file(const plugin_install_file_t* file) {
    uint8_t* buffer = malloc(VERIFY_BUFFER_BYTES);
    FILE* f = fopen(file->temp, "rb");
    uint32_t crc = 0, total = 0;
    size_t n;

    if (buffer != NULL && f != NULL) {
        while ((n = fread(buffer, 1, VERIFY_BUFFER_BYTES, f)) > 0) {
            crc = transfer_crc32(crc, buffer, n);
            total += (uint32_t)n;
            if (total > file->upload.size) break;
        }
    }
    bool ok = buffer != NULL && f != NULL && !ferror(f) && total == file->upload.size &&
              crc == file->upload.crc;
    if (f != NULL) fclose(f);
    free(buffer);
    return ok;
}

/**
 * FAT cannot rename onto an existing file, so the old one steps aside first and comes back if the
 * new one cannot take its place. A plugin.off from an earlier pluginRemove goes first: next to it,
 * the next start would take plugin.prev for a removed plugin's and leave it.
 */
static bool _put_in_place(const plugin_install_file_t* file) {
    char backup[PLUGIN_INSTALL_PATH_MAX], off[PLUGIN_INSTALL_PATH_MAX];
    _sibling(backup, file->target, PLUGIN_FILE_PREV);
    bool existed = _exists(file->target);

    if (existed && plugin_file_swap_ext(off, sizeof(off), file->target, PLUGIN_FILE_JSON, PLUGIN_FILE_OFF)) {
        unlink(off);
        if (_exists(off)) return false;
    }
    unlink(backup);
    if (existed && rename(file->target, backup) != 0) return false;
    if (rename(file->temp, file->target) != 0) {
        if (existed) rename(backup, file->target);
        return false;
    }
    if (existed) unlink(backup);
    return true;
}

bool plugin_install_place(void) {
    if (!_verify_file(install.file) || !_put_in_place(install.file)) {
        plugin_install_abandon();
        return false;
    }
    install.active = false;
    ESP_LOGI(
        TAG, "Plugin %s %s installed (%u bytes) as %s", install.file->name,
        install.file->upload.version, (unsigned)install.file->upload.size, install.file->target
    );
    return true;
}

plugin_live_job_t* plugin_install_job(void) {
    plugin_install_file_t* file = install.file;
    plugin_live_job_t* job = &file->job;
    memset(job, 0, sizeof(*job));
    int n = snprintf(job->path, sizeof(job->path), "%s", file->target);
    snprintf(job->name, sizeof(job->name), "%s", file->name);
    snprintf(job->version, sizeof(job->version), "%s", file->upload.version);
    job->size = file->upload.size;
    return n < (int)sizeof(job->path) ? job : NULL;
}

/** Puts <file without .json>.prev back as `file`, if that is what is left of an install; did it? */
static bool _restore_file(const char* file) {
    // On the heap, as long as the path needs: a long folder name (up to 255 characters on FAT)
    // must not skip the restore.
    size_t size = strlen(file) + 1;
    char* prev = malloc(size);
    char* off = malloc(size);

    if (prev == NULL || off == NULL ||
        !plugin_file_swap_ext(prev, size, file, PLUGIN_FILE_JSON, PLUGIN_FILE_PREV) ||
        !plugin_file_swap_ext(off, size, file, PLUGIN_FILE_JSON, PLUGIN_FILE_OFF)) {
        if (prev == NULL || off == NULL) ESP_LOGE(TAG, "Out of memory checking %s", file);
        free(prev);
        free(off);
        return false;
    }
    bool restored = false;
    bool json_exists = _exists(file);
    bool prev_exists = !json_exists && _exists(prev);
    bool off_exists = prev_exists && _exists(off);

    if (off_exists) {
        ESP_LOGW(TAG, "Not restoring %s: the plugin was removed (%s)", prev, off);
    } else if (plugin_file_restore_prev(json_exists, prev_exists, off_exists)) {
        restored = rename(prev, file) == 0;
        if (restored) {
            ESP_LOGW(TAG, "Restored %s from an install that did not finish", file);
        } else {
            ESP_LOGE(TAG, "Could not restore %s from %s", file, prev);
        }
    }
    free(prev);
    free(off);
    return restored;
}

// Files in the plugins folder itself that are put back at one start.
#define RESTORE_FLAT_MAX 8

void plugin_install_restore(const char* folder) {
    // A file put back in the folder that is being read may be seen twice or not at all: the folder
    // is read anew after each. (One in a subfolder does not disturb the reading.)
    for (int round = 0; round <= RESTORE_FLAT_MAX; round++) {
        DIR* d = opendir(folder);
        if (d == NULL) return;
        bool again = false;
        struct dirent* dir;

        while (!again && (dir = readdir(d)) != NULL) {
            bool subfolder = dir->d_type == DT_DIR;
            size_t len = strlen(dir->d_name);
            bool flat = !subfolder && len > EXT_LEN &&
                        !strcasecmp(dir->d_name + len - EXT_LEN, PLUGIN_FILE_PREV);
            if (dir->d_name[0] == '.' || !(flat || (subfolder && round == 0))) continue;

            size_t room = strlen(folder) + 1 + len + 1 + sizeof(PLUGIN_FILE);
            char* file = malloc(room);
            if (file == NULL) continue;
            if (subfolder) {
                snprintf(file, room, "%s/%s/%s", folder, dir->d_name, PLUGIN_FILE);
                _restore_file(file);
            } else {
                snprintf(file, room, "%s/%s", folder, dir->d_name);
                strcpy(file + strlen(file) - EXT_LEN, PLUGIN_FILE_JSON);
                again = _restore_file(file);
            }
            free(file);
        }
        closedir(d);
        if (!again) return;
    }
}
