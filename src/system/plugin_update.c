#include "system/plugin_update.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "system/plugin_install.h"
#include "util/plugin_list.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* TAG = "plugin_update";

#define TIMEOUT_MS 10000
// One file or the list, whatever the server does: at most 48 KB.
#define FILE_DEADLINE_US (60 * 1000000LL)

typedef struct {
    esp_http_client_handle_t client;
    char url[sizeof(PLUGIN_UPDATE_SITE) + TRANSFER_PLUGIN_NAME_MAX + sizeof(".json")];
    char data[TRANSFER_CHUNK_MAX];
} fetch_t;

/** Takes what arrives; anything but OK ends the download with it. */
typedef plugin_update_error_t (*sink_t)(void* arg, const char* data, size_t len);

static fetch_t* _fetch_begin(void) {
    fetch_t* fetch = malloc(sizeof(*fetch));
    if (fetch == NULL) return NULL;
    esp_http_client_config_t config = {
        .url = PLUGIN_UPDATE_SITE,
        .timeout_ms = TIMEOUT_MS,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
        // The certificate and the name in it are checked, as for a firmware update's list.
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
        // Not followed: the files are at that address or nowhere.
        .disable_auto_redirect = true,
    };
    fetch->client = esp_http_client_init(&config);
    if (fetch->client == NULL) {
        free(fetch);
        return NULL;
    }
    return fetch;
}

static void _fetch_end(fetch_t* fetch) {
    if (fetch == NULL) return;
    esp_http_client_cleanup(fetch->client); // closes the connection too
    free(fetch);
}

/** Sends the request for fetch->url and reads the head of the answer. */
static bool _request(fetch_t* fetch) {
    // A connection kept from the file before may have been closed by the server meanwhile: once
    // more, with a new one.
    for (int attempt = 0; attempt < 2; attempt++) {
        if (esp_http_client_set_url(fetch->client, fetch->url) == ESP_OK &&
            esp_http_client_open(fetch->client, 0) == ESP_OK &&
            esp_http_client_fetch_headers(fetch->client) >= 0) {
            return true;
        }
        esp_http_client_close(fetch->client);
    }
    return false;
}

/** Downloads `file` from the site into `sink`. After an error the connection is closed. */
static plugin_update_error_t
_fetch(fetch_t* fetch, const char* file, const char* ext, sink_t sink, void* arg) {
    snprintf(fetch->url, sizeof(fetch->url), "%s%s%s", PLUGIN_UPDATE_SITE, file, ext);
    int64_t deadline = esp_timer_get_time() + FILE_DEADLINE_US;
    plugin_update_error_t err = PLUGIN_UPDATE_NO_ANSWER;

    if (_request(fetch)) {
        int status = esp_http_client_get_status_code(fetch->client);
        err = status == 200 ? PLUGIN_UPDATE_OK : PLUGIN_UPDATE_REFUSED;
        if (err != PLUGIN_UPDATE_OK) ESP_LOGE(TAG, "%s: HTTP status %d", fetch->url, status);

        while (err == PLUGIN_UPDATE_OK) {
            int n = esp_http_client_read(fetch->client, fetch->data, sizeof(fetch->data));
            if (n == 0 && esp_http_client_is_complete_data_received(fetch->client)) break;
            if (n <= 0 || esp_timer_get_time() > deadline) {
                err = PLUGIN_UPDATE_NO_ANSWER;
            } else {
                err = sink(arg, fetch->data, (size_t)n);
            }
        }
    }
    if (err != PLUGIN_UPDATE_OK) {
        ESP_LOGE(TAG, "%s: not taken (%d)", fetch->url, err);
        // Whatever is still under way belongs to this file.
        esp_http_client_close(fetch->client);
    }
    return err;
}

// ---- the list ----

typedef struct {
    const plugin_update_env_t* env;
    plugin_update_item_t* items;
    size_t count;
    bool twice; // a plugin was in it more than once
    plugin_list_t list;
} check_t;

typedef struct {
    const plugin_update_env_t* env;
    const void* plugin;
} holder_t;

static bool _has(const void* arg, const char* permission) {
    const holder_t* holder = arg;
    return holder->env->has_permission(holder->plugin, permission);
}

static bool _asks_more(
    const plugin_update_env_t* env, plugin_update_item_t* item, const char* permissions
) {
    holder_t holder = { env, item->plugin };
    if (!plugin_permissions_new(permissions, _has, &holder, item->detail, sizeof(item->detail))) {
        return false;
    }
    item->state = PLUGIN_UPDATE_ASKS_MORE;
    return true;
}

/** Is `id` a warning the installed version did not have? One it no longer has is nothing to look at. */
static bool _new_warning(plugin_update_item_t* item, const char* id) {
    if (id[0] == '\0' || !strcmp(id, item->warning_id)) return false;
    item->state = PLUGIN_UPDATE_NEW_WARNING;
    return true;
}

static void _on_entry(const plugin_list_entry_t* entry, void* arg) {
    check_t* check = arg;

    for (size_t i = 0; i < check->count; i++) {
        plugin_update_item_t* item = &check->items[i];
        if (strcmp(item->name, entry->name)) continue;
        if (item->to[0] != '\0') check->twice = true;
        snprintf(item->to, sizeof(item->to), "%s", entry->version);
        // An installed version that is none cannot be compared: left alone.
        if (!plugin_version_valid(item->version) ||
            plugin_version_compare(entry->version, item->version) <= 0) {
            return;
        }
        item->size = entry->size;
        item->crc32 = entry->crc32;

        if (plugin_firmware_fits(entry->firmware, check->env->firmware) != PLUGIN_FIRMWARE_OK) {
            item->state = PLUGIN_UPDATE_FIRMWARE;
            snprintf(item->detail, sizeof(item->detail), "%s", entry->firmware);
        } else if (!_asks_more(check->env, item, entry->permissions) &&
                   !_new_warning(item, entry->warning_id)) {
            // What the list says so far; the file has the last word (_judge).
            item->state = PLUGIN_UPDATE_READY;
        }
        return;
    }
}

static plugin_update_error_t _list_sink(void* arg, const char* data, size_t len) {
    check_t* check = arg;
    if (plugin_list_feed(&check->list, data, len)) return PLUGIN_UPDATE_OK;
    return check->list.state == PLUGIN_LIST_NEWER ? PLUGIN_UPDATE_NEWER : PLUGIN_UPDATE_BROKEN;
}

static void _forget(plugin_update_item_t* items, size_t count) {
    for (size_t i = 0; i < count; i++) {
        items[i].to[0] = items[i].detail[0] = '\0';
        items[i].size = items[i].crc32 = 0;
        items[i].state = PLUGIN_UPDATE_NONE;
        items[i].error = PLUGIN_UPDATE_OK;
    }
}

plugin_update_error_t plugin_update_check(
    const plugin_update_env_t* env, plugin_update_item_t* items, size_t count
) {
    _forget(items, count);
    check_t* check = malloc(sizeof(*check));
    fetch_t* fetch = check != NULL ? _fetch_begin() : NULL;
    if (fetch == NULL) {
        free(check);
        return PLUGIN_UPDATE_NO_MEMORY;
    }
    check->env = env;
    check->items = items;
    check->count = count;
    check->twice = false;
    plugin_list_begin(&check->list, _on_entry, check);

    plugin_update_error_t err = _fetch(fetch, PLUGIN_UPDATE_LIST, "", _list_sink, check);
    _fetch_end(fetch);
    if (err == PLUGIN_UPDATE_OK && (check->list.state != PLUGIN_LIST_ENDED || check->twice)) {
        err = PLUGIN_UPDATE_BROKEN;
    }
    free(check);
    if (err != PLUGIN_UPDATE_OK) _forget(items, count);
    return err;
}

// ---- the files ----

typedef struct {
    const plugin_update_env_t* env;
    size_t at;
    uint32_t received;
    uint32_t size;
} file_t;

static plugin_update_error_t _install_error(plugin_install_err_t err) {
    switch (err) {
    case PLUGIN_INSTALL_OK: return PLUGIN_UPDATE_OK;
    case PLUGIN_INSTALL_NO_MEMORY: return PLUGIN_UPDATE_NO_MEMORY;
    case PLUGIN_INSTALL_NO_TARGET:
    case PLUGIN_INSTALL_NO_FOLDER:
    case PLUGIN_INSTALL_CARD: return PLUGIN_UPDATE_CARD;
    default: return PLUGIN_UPDATE_BROKEN;
    }
}

static plugin_update_error_t _file_sink(void* arg, const char* data, size_t len) {
    file_t* file = arg;
    plugin_install_err_t err = plugin_install_add(file->received, (const uint8_t*)data, len);
    if (err != PLUGIN_INSTALL_OK) return _install_error(err);
    file->received += (uint32_t)len;
    if (file->env->progress != NULL) file->env->progress(file->at, file->received, file->size);
    return PLUGIN_UPDATE_OK;
}

/** The whole file is on the card, beside its place: is it what the list told of? */
static plugin_update_error_t _judge(const plugin_update_env_t* env, plugin_update_item_t* item) {
    plugin_install_err_t err = plugin_install_check();
    if (err != PLUGIN_INSTALL_OK) return _install_error(err);
    const transfer_upload_t* upload = &plugin_install_last()->upload;
    if (strcmp(upload->version, item->to)) return PLUGIN_UPDATE_BROKEN;

    // From the file, as the loader will read it, whatever the list said.
    const char *permissions, *warning_id;
    if (!transfer_upload_permissions(upload, &permissions)) permissions = "?";
    if (!transfer_upload_warning_id(upload, &warning_id)) warning_id = "?";
    if (_asks_more(env, item, permissions) || _new_warning(item, warning_id)) {
        return PLUGIN_UPDATE_OK;
    }
    if (!plugin_install_place()) return PLUGIN_UPDATE_CARD;
    item->state = PLUGIN_UPDATE_PLACED;
    return PLUGIN_UPDATE_OK;
}

size_t plugin_update_run(const plugin_update_env_t* env, plugin_update_item_t* items, size_t count) {
    fetch_t* fetch = _fetch_begin();
    bool stop = false;
    size_t placed = 0;

    for (size_t i = 0; i < count; i++) {
        plugin_update_item_t* item = &items[i];
        if (item->state != PLUGIN_UPDATE_READY) continue;
        if (stop) {
            item->state = PLUGIN_UPDATE_NOT_TRIED;
            continue;
        }
        file_t file = { .env = env, .at = i, .received = 0, .size = item->size };
        if (env->progress != NULL) env->progress(i, 0, item->size);

        plugin_update_error_t err = PLUGIN_UPDATE_NO_MEMORY;
        if (fetch != NULL) {
            err = _install_error(plugin_install_begin(
                env->mount, item->name, item->path, item->size, true, item->crc32
            ));
        }
        if (err == PLUGIN_UPDATE_OK) err = _fetch(fetch, item->name, ".json", _file_sink, &file);
        if (err == PLUGIN_UPDATE_OK) err = _judge(env, item);
        // What was not placed goes: the old file has not been touched.
        plugin_install_abandon();
        plugin_install_release();

        if (item->state == PLUGIN_UPDATE_PLACED) {
            placed++;
        } else if (err != PLUGIN_UPDATE_OK) {
            item->state = PLUGIN_UPDATE_FAILED;
            item->error = err;
            // A file that is missing or not right is this plugin's affair; the rest is everybody's.
            stop = err != PLUGIN_UPDATE_BROKEN && err != PLUGIN_UPDATE_REFUSED;
        }
        ESP_LOGI(TAG, "%s %s -> %s: state %d, error %d", item->name, item->version, item->to, item->state, err);
    }
    _fetch_end(fetch);
    return placed;
}
