#include "update_manager.h"
#include "cJSON.h"
#include "config.h"
#include "eom-hal.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "version.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "util/idf_compat.h"
#include "util/update_feed.h"

#define MAX_HTTP_OUTPUT_BUFFER 4096
// An image download in which nothing arrives for this long is given up.
#define DOWNLOAD_SILENCE_MS 20000

static const char* TAG = "update_manager";
static um_update_status_t _update_status = UM_UPDATE_NOT_CHECKED;

static const esp_app_desc_t* _running_app_desc(void) {
#if ESP_IDF_VERSION_MAJOR >= 5
    return esp_app_get_description();
#else
    return esp_ota_get_app_description();
#endif
}

const char* update_manager_project_name(void) {
    return _running_app_desc()->project_name;
}

struct um_progress_cb_data {
    um_progress_callback_t* cb;
    void* arg;
    char** buffer;
    int* size;
    bool refused; // the body was too large (or of no stated length) to read into memory
};

/**
 * esp_http_client follows redirects but still delivers the redirect response's body through
 * HTTP_EVENT_ON_DATA / ON_FINISH. Those bodies must not be mistaken for the real response.
 */
static bool _is_redirect(esp_http_client_handle_t client) {
    int status = esp_http_client_get_status_code(client);
    return status >= 300 && status < 400;
}

/** An error page is not the file, even if its text reads like one ("404" is a version). */
static esp_err_t _check_status(esp_http_client_handle_t client) {
    int status = esp_http_client_get_status_code(client);
    if (update_feed_status_ok(status)) return ESP_OK;
    ESP_LOGE(TAG, "The server answered with HTTP status %d", status);
    return ESP_ERR_INVALID_RESPONSE;
}

esp_err_t _http_update_event_handler(esp_http_client_event_t* evt) {
    struct um_progress_cb_data* cb = (struct um_progress_cb_data*)evt->user_data;
    static int output_len = 0;

    switch (evt->event_id) {
    case HTTP_EVENT_ON_CONNECTED: {
        output_len = 0;
        break;
    }

    case HTTP_EVENT_ON_DATA: {
        if (_is_redirect(evt->client)) break;

        if (!esp_http_client_is_chunked_response(evt->client)) {
            int content_length = esp_http_client_get_content_length(evt->client);
            if (*(cb->size) != content_length) {
                ESP_LOGI(
                    TAG, "Setting response length from: %d to: %d", *(cb->size), content_length
                );
                *(cb->size) = content_length;
            }

            output_len += evt->data_len;

            if (cb != NULL && cb->cb != NULL) {
                cb->cb(UM_PROG_PAYLOAD_DATA, output_len, *(cb->size), cb->arg);
            }
        } else {
            ESP_LOGI(TAG, "Chunked Data");
        }
        break;
    }
    default: break;
    }

    return ESP_OK;
}

esp_err_t _http_event_handler(esp_http_client_event_t* evt) {
    static int output_len; // Stores number of bytes read
    struct um_progress_cb_data* cb = (struct um_progress_cb_data*)evt->user_data;
    assert(cb != NULL);

    switch (evt->event_id) {
    case HTTP_EVENT_ON_DATA:
        ESP_LOGI(TAG, "HTTP_EVENT_ON_DATA, len=%d", evt->data_len);
        if (_is_redirect(evt->client)) break;

        if (!esp_http_client_is_chunked_response(evt->client)) {
            int content_length = esp_http_client_get_content_length(evt->client);

            if (cb->refused) break;

            if (*(cb->buffer) == NULL) {
                // A feed is a few hundred bytes: never allocate what a server claims beyond that.
                if (!update_feed_length_ok(content_length)) {
                    ESP_LOGE(TAG, "Refused a response of %d bytes", content_length);
                    cb->refused = true;
                    break;
                }
                if (*(cb->size) == 0) *(cb->size) = content_length;
                *(cb->buffer) = (char*)malloc(content_length + 1);
                output_len = 0;

                if (*(cb->buffer) == NULL) {
                    ESP_LOGE(TAG, "Failed to allocate memory for output buffer");
                    return ESP_FAIL;
                } else {
                    ESP_LOGI(
                        TAG,
                        "Allocated request buffer: %d bytes (reported %d)",
                        content_length + 1,
                        *(cb->size)
                    );
                }
            }

            if (output_len + evt->data_len > *(cb->size)) {
                ESP_LOGE(TAG, "Possible buffer overflow!");
                return ESP_FAIL;
            }

            memcpy(*(cb->buffer) + output_len, evt->data, evt->data_len);
            output_len += evt->data_len;

            if (cb->cb != NULL) {
                cb->cb(UM_PROG_PREFLIGHT_DATA, output_len, content_length, cb->arg);
            }
        }

        break;

    case HTTP_EVENT_ON_FINISH:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_FINISH");
        if (_is_redirect(evt->client)) break;

        if (*(cb->buffer) != NULL) {
            // Response is accumulated in output_buffer. Uncomment the below line to print the
            // accumulated response
            // ESP_LOG_BUFFER_HEXDUMP(TAG, *(cb->buffer), output_len, ESP_LOG_INFO);
            (*(cb->buffer))[output_len] = '\0';
        }

        output_len = 0;

        if (cb->cb != NULL) {
            cb->cb(UM_PROG_PREFLIGHT_DONE, 0, 0, cb->arg);
        }

        break;

    case HTTP_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "HTTP_EVENT_DISCONNECTED");
        int mbedtls_err = 0;
        esp_err_t err = esp_tls_get_and_clear_last_error(evt->data, &mbedtls_err, NULL);
        if (err != 0) {
            if (*(cb->buffer) != NULL) {
                free(*(cb->buffer));
                *(cb->buffer) = NULL;
            }

            output_len = 0;
            ESP_LOGI(TAG, "Last esp error code: 0x%x", err);
            ESP_LOGI(TAG, "Last mbedtls failure: 0x%x", mbedtls_err);

            if (cb != NULL && cb->cb != NULL) {
                cb->cb(UM_PROG_PREFLIGHT_ERROR, err, mbedtls_err, cb->arg);
            }
        }
        break;

    default: ESP_LOGD(TAG, "HTTP Event: %d", evt->event_id); break;
    }

    return ESP_OK;
}

esp_err_t update_manager_update_from_storage(
    const char* path, um_progress_callback_t* progress_cb, void* cb_arg
) {
    if (!path) return ESP_ERR_INVALID_ARG;
    const esp_partition_t* partition = esp_ota_get_next_update_partition(NULL);
    if (!partition) return ESP_ERR_NOT_FOUND;

    FILE* file = fopen(path, "rb");
    if (!file) return ESP_ERR_NOT_FOUND;

    esp_err_t err = ESP_FAIL;
    uint8_t* buffer = NULL;
    esp_ota_handle_t handle;
    bool started = false;
    const size_t chunk_size = 4096;
    if (fseek(file, 0, SEEK_END) != 0) goto cleanup;
    long size = ftell(file);
    if (size <= 0 || (unsigned long)size > partition->size) {
        err = ESP_ERR_INVALID_SIZE;
        goto cleanup;
    }
    if (fseek(file, 0, SEEK_SET) != 0) goto cleanup;

    buffer = malloc(chunk_size);
    if (!buffer) {
        err = ESP_ERR_NO_MEM;
        goto cleanup;
    }
    err = esp_ota_begin(partition, size, &handle);
    if (err != ESP_OK) goto cleanup;
    started = true;
    if (progress_cb) progress_cb(UM_PROG_PREFLIGHT_DONE, 0, 0, cb_arg);

    long written = 0;
    size_t count;
    while ((count = fread(buffer, 1, chunk_size, file)) > 0) {
        if (count > (size_t)(size - written)) {
            err = ESP_ERR_INVALID_SIZE;
            break;
        }
        err = esp_ota_write(handle, buffer, count);
        if (err != ESP_OK) break;
        written += count;
        if (progress_cb) progress_cb(UM_PROG_PAYLOAD_DATA, written, size, cb_arg);
    }
    if (err == ESP_OK && (ferror(file) || written != size)) err = ESP_FAIL;

cleanup:
    free(buffer);
    if (fclose(file) != 0 && err == ESP_OK) err = ESP_FAIL;
    if (err != ESP_OK) {
        if (started) esp_ota_abort(handle);
        return err;
    }

    if (progress_cb) progress_cb(UM_PROG_PAYLOAD_DONE, 0, 0, cb_arg);
    // esp_ota_end consumes the handle, including when validation fails.
    err = esp_ota_end(handle);
    if (err != ESP_OK) return err;
    return esp_ota_set_boot_partition(partition);
}

/** Its description is that of this firmware. In a frame of its own: not on the stack below TLS. */
static __attribute__((noinline)) esp_err_t _check_project(esp_https_ota_handle_t handle) {
    esp_app_desc_t desc;
    esp_err_t err = esp_https_ota_get_img_desc(handle, &desc);
    if (err != ESP_OK) return err;
    if (strncmp(desc.project_name, update_manager_project_name(), sizeof(desc.project_name)) != 0) {
        ESP_LOGE(TAG, "Not firmware for this device: \"%.32s\"", desc.project_name);
        return ESP_ERR_OTA_VALIDATE_FAILED;
    }
    return ESP_OK;
}

/**
 * An image that is announced as larger than the partition is refused here, before anything is
 * erased. (ESP-IDF 6.1 would find out when it erases for it, and then keeps the partition as "being
 * written": no update could begin until a restart.) Without a length from the server the download
 * finds out itself, at the partition's end.
 */
static esp_err_t _check_size(esp_https_ota_handle_t handle) {
    const esp_partition_t* partition = esp_ota_get_next_update_partition(NULL);
    int size = esp_https_ota_get_image_size(handle);
    if (partition == NULL || size <= 0 || (uint32_t)size <= partition->size) return ESP_OK;
    ESP_LOGE(
        TAG, "The image is too large: %d bytes, the partition has %u", size,
        (unsigned)partition->size
    );
    return ESP_ERR_INVALID_SIZE;
}

/**
 * The download, as esp_https_ota() does it, with what that leaves out: the image must be this
 * firmware's and fit the partition (known from its first bytes and the server's answer, before
 * anything is erased), a server that goes silent ends it, and so does stop_cb. The boot partition
 * changes in esp_https_ota_finish(), once the whole image has been verified.
 *
 * bulk_flash_erase: the flash is erased in one go before the first byte is written, in blocks of
 * 64 KB, each of which the chip erases several times as fast as its 16 sectors one by one (what
 * esp_https_ota does otherwise, a sector at every write; the update from the SD card always erased
 * in one go). ESP-IDF 6.1 erases as much as the image is long, 4.4 the whole partition. It happens
 * in the first esp_https_ota_perform(), after the two checks: for some seconds nothing is read from
 * the server, and every task stands still for the time of a block (doc/WebSocket.md, "What stands
 * still"). The image's first bytes count as received after it, so the silence limit does not see
 * that time.
 * Should that erase fail (a fault of the flash chip), ESP-IDF 6.1 keeps the partition as "being
 * written" and refuses every update until a restart: esp_https_ota_abort() does not end what its
 * begin left behind.
 */
static esp_err_t _download_image(
    const esp_http_client_config_t* http_config, um_progress_callback_t* progress_cb,
    um_stop_callback_t* stop_cb, void* cb_arg
) {
    esp_https_ota_config_t ota_config = { .http_config = http_config, .bulk_flash_erase = true };
    esp_https_ota_handle_t handle = NULL;
    esp_err_t err = esp_https_ota_begin(&ota_config, &handle);
    if (err != ESP_OK) return err;

    err = _check_project(handle);
    if (err == ESP_OK) err = _check_size(handle);
    int received = 0;
    TickType_t received_at = xTaskGetTickCount();
    while (err == ESP_OK) {
        err = esp_https_ota_perform(handle);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) break;
        err = ESP_OK;
        int now = esp_https_ota_get_image_len_read(handle);
        if (now != received) {
            received = now;
            received_at = xTaskGetTickCount();
        } else if (xTaskGetTickCount() - received_at >= pdMS_TO_TICKS(DOWNLOAD_SILENCE_MS)) {
            ESP_LOGE(TAG, "The server sends nothing any more");
            err = ESP_ERR_TIMEOUT;
        }
        if (stop_cb != NULL && stop_cb(cb_arg)) err = ESP_ERR_INVALID_STATE;
    }
    if (err == ESP_OK && !esp_https_ota_is_complete_data_received(handle)) err = ESP_FAIL;
    if (err != ESP_OK) {
        esp_https_ota_abort(handle);
        return err;
    }
    if (progress_cb) progress_cb(UM_PROG_PAYLOAD_DONE, 0, 0, cb_arg);
    // The last moment to stop it: from here on it is installed.
    if (stop_cb != NULL && stop_cb(cb_arg)) {
        esp_https_ota_abort(handle);
        return ESP_ERR_INVALID_STATE;
    }
    return esp_https_ota_finish(handle);
}

esp_err_t update_manager_update_from_web(
    um_progress_callback_t* progress_cb, um_stop_callback_t* stop_cb, void* cb_arg
) {
    char* buffer = NULL;
    int size = 0;
    esp_err_t err = ESP_OK;

    char* manifest_url = NULL;
    if (asiprintf(&manifest_url, "%s?current_version=%s", Config.remote_update_url, EOM_VERSION) < 0)
        return ESP_ERR_NO_MEM;

    struct um_progress_cb_data callback_data = {
        .cb = progress_cb,
        .arg = cb_arg,
        .buffer = &buffer,
        .size = &size,
    };

    esp_http_client_config_t data_config = {
        .url = manifest_url,
        .event_handler = _http_event_handler,
        .user_data = &callback_data,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&data_config);

    if (!client) {
        free(manifest_url);
        return ESP_ERR_NO_MEM;
    }
    err = esp_http_client_perform(client);
    if (err == ESP_OK) err = _check_status(client);
    esp_http_client_cleanup(client); // releases the connection (socket) and client memory
    free(manifest_url);

    if (err != ESP_OK || buffer == NULL) {
        ESP_LOGE(TAG, "HTTP GET failed: %s", esp_err_to_name(err));
        free(buffer);
        return err != ESP_OK ? err : ESP_FAIL;
    }

    size_t text_len = strlen(buffer);
    ESP_LOGI(TAG, "Got %d bytes: %s", (int)text_len, buffer);

    // The parser recurses once per level on this (main) task's stack: check the nesting first.
    cJSON* data = update_feed_text_ok(buffer, text_len) ? cJSON_Parse(buffer) : NULL;
    free(buffer);
    buffer = NULL;

    if (!cJSON_IsObject(data)) {
        ESP_LOGE(TAG, "Server response was not a valid JSON object.");
        cJSON_Delete(data);
        return ESP_FAIL;
    }

    ESP_LOGI(
        TAG,
        "Downloading asset for version %s, released: %s",
        update_feed_string(data, "version"),
        update_feed_string(data, "date")
    );

    // Every member is checked for its type before it is read: a number where a string belongs
    // used to reach strcmp() as NULL and halt the device.
    const char* url = update_feed_image_url(data);

    if (url == NULL) {
        ESP_LOGE(TAG, "Could not find an asset with an image role.");
        err = ESP_FAIL;
    } else {
        assert(*(callback_data.buffer) == NULL);

        esp_http_client_config_t config = {
            .url = url,
            .user_data = &callback_data,
            .event_handler = _http_update_event_handler,
            .keep_alive_enable = true,
            .buffer_size_tx = 4096,
            .crt_bundle_attach = esp_crt_bundle_attach,
        };

        ESP_LOGI(TAG, "Downloading update from: %s", config.url);
        err = _download_image(&config, progress_cb, stop_cb, cb_arg);
    }

    cJSON_Delete(data);
    return err;
}

esp_err_t update_manager_check_latest_version(semver_t* version) {
    char* buffer = NULL;
    int size = 0;

    struct um_progress_cb_data callback_data = {
        .cb = NULL,
        .arg = NULL,
        .buffer = &buffer,
        .size = &size,
    };

    char* url = NULL;
    asiprintf(
        &url,
        "%s/%s?current_version=%s",
        Config.remote_update_url,
        "version.txt",
        EOM_VERSION
    );

    esp_http_client_config_t config = {
        .url = url,
        .user_data = &callback_data,
        .event_handler = _http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    ESP_LOGI(TAG, "Checking for OTA updates: %s", config.url);

    esp_http_client_handle_t client = esp_http_client_init(&config);

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) err = _check_status(client);
    esp_http_client_cleanup(client); // releases the connection (socket) and client memory
    free(url);

    if (err != ESP_OK || buffer == NULL) {
        ESP_LOGE(TAG, "HTTP GET failed: %s", esp_err_to_name(err));
        free(buffer);
        return err != ESP_OK ? err : ESP_FAIL;
    }

    ESP_LOGI(TAG, "Got %d bytes", size);
    // ESP_LOG_BUFFER_HEXDUMP(TAG, buffer, size, ESP_LOG_INFO);

    const char* text = update_feed_version(buffer);
    if (text == NULL || semver_parse(text, version) == -1) {
        ESP_LOGE(TAG, "Failed to parse version string \"%.100s\"!", text ? text : buffer);
        free(buffer);
        return ESP_FAIL;
    }

    // The text itself: semver_render() writes into buffers of fixed size without a check, which a
    // long version (40 characters and more, a build from a branch) overran.
    ESP_LOGI(TAG, "Found version: %s", text);
    free(buffer);
    return ESP_OK;
}

um_update_status_t update_manager_get_status(void) {
    return _update_status;
}

um_update_status_t update_manager_check_online_updates() {
    semver_t v_remote = {};

    // Each check starts from "not checked": a check that fails must not leave the answer of an
    // earlier one standing (Update via Internet offered after the server stopped answering).
    _update_status = UM_UPDATE_NOT_CHECKED;

    if (Config.remote_update_url == NULL || Config.remote_update_url[0] == '\0') {
        ESP_LOGI(TAG, "Online update checks disabled (remote_update_url is empty).");
        _update_status = UM_UPDATE_NOT_AVAILABLE;
        return _update_status;
    }

    if (update_manager_check_latest_version(&v_remote) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to check for remote updates.");
        goto umcheck_end;
    }

    if (!EOM_VERSION_VALID) {
        // A remote version exists but can't be compared against the local build.
        // Assume an update is available so a corrective firmware can always be pushed.
        ESP_LOGW(TAG, "Cannot compare versions — marking update available.");
        _update_status = UM_UPDATE_AVAILABLE;
        goto umcheck_end;
    }

    int compare = semver_compare(EOM_PARSED_VERSION, v_remote);

    ESP_LOGI(TAG, "Compared with this version, %s: %d", EOM_VERSION, compare);

    if (compare < 0) {
        _update_status = UM_UPDATE_AVAILABLE;
        ESP_LOGI(TAG, "An update for your software is available!");
    } else {
        // The same version, or this build is newer than the feed's (a test build).
        _update_status = UM_UPDATE_NOT_AVAILABLE;
    }

umcheck_end:
    semver_free(&v_remote);
    return _update_status;
}

um_update_status_t update_manager_check_for_updates(void) {
    um_update_status_t status = UM_UPDATE_NOT_CHECKED;

    status = update_manager_check_online_updates();
    if (status == UM_UPDATE_AVAILABLE) return status;

    status = update_manager_check_local_updates();
    return status;
}

um_update_status_t
update_manager_list_local_updates(um_update_callback_t* on_result, void* cb_arg) {
    DIR* d;
    struct dirent* dir;
    um_update_status_t status = UM_UPDATE_NOT_AVAILABLE;

    d = opendir(eom_hal_get_sd_mount_point());

    if (d) {
        while ((dir = readdir(d)) != NULL) {
            size_t name_len = strlen(dir->d_name);
            if (dir->d_type != DT_REG || name_len < 4 ||
                strcasecmp(dir->d_name + name_len - 4, ".bin") || dir->d_name[0] == '.')
                continue;

            char* path;
            asiprintf(&path, "%s/%s", eom_hal_get_sd_mount_point(), dir->d_name);

            if (path == NULL) {
                ESP_LOGE(TAG, "Allocate failed.");
                closedir(d);
                return UM_UPDATE_ERROR;
            }

            ESP_LOGI(TAG, "Checking for local updates: %s", path);

            FILE* update_bin = fopen(path, "rb");

            if (update_bin == NULL) {
                free(path);
                continue;
            }

            ESP_LOGI(TAG, "Checking binary header...");
            const size_t offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
            esp_app_desc_t app_desc = { 0 };

            fseek(update_bin, offset, SEEK_SET);
            fread(&app_desc, sizeof(esp_app_desc_t), 1, update_bin);
            fclose(update_bin);

            // The strings come from the file: make sure each ends inside its field.
            app_desc.version[sizeof(app_desc.version) - 1] = '\0';
            app_desc.project_name[sizeof(app_desc.project_name) - 1] = '\0';
            app_desc.time[sizeof(app_desc.time) - 1] = '\0';
            app_desc.date[sizeof(app_desc.date) - 1] = '\0';

            if (app_desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
                ESP_LOGI(TAG, "File was not a valid application.");
            } else if (strncmp(
                           app_desc.project_name,
                           _running_app_desc()->project_name,
                           sizeof(app_desc.project_name)
                       ) != 0) {
                // Any ESP32 application has the magic word; only this firmware's own images are
                // offered (the name comes from CMakeLists.txt's project()).
                ESP_LOGI(TAG, "Not firmware for this device: \"%s\"", app_desc.project_name);
            } else {
                ESP_LOG_BUFFER_HEXDUMP(TAG, &app_desc, sizeof(esp_app_desc_t), ESP_LOG_INFO);
                ESP_LOGI(TAG, "Project Name: %s", app_desc.project_name);
                ESP_LOGI(TAG, "Project Version: %s", app_desc.version);
                ESP_LOGI(TAG, "Compile Date: %s", app_desc.date);
                ESP_LOGI(TAG, "Compile Time: %s", app_desc.time);

                um_update_info_t update_info = {
                    .date = app_desc.date,
                    .path = path,
                    .time = app_desc.time,
                    .version = app_desc.version,
                };

                if (on_result != NULL) {
                    on_result(&update_info, cb_arg);
                }

                status = UM_UPDATE_AVAILABLE;
            }

            free(path);
        }

        closedir(d);
    }

    return status;
}

um_update_status_t update_manager_check_local_updates(void) {
    return update_manager_list_local_updates(NULL, NULL);
}