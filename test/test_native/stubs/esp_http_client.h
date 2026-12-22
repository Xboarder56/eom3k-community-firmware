#ifndef __native_stub_esp_http_client_h
#define __native_stub_esp_http_client_h

// Native-test stand-in: see README.md in this directory. The part of ESP-IDF's HTTP client that
// src/system/plugin_update.c uses; test_plugin_update.c has the pretend server behind it.
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct esp_http_client* esp_http_client_handle_t;

typedef struct {
    const char* url;
    int timeout_ms;
    int buffer_size;
    int buffer_size_tx;
    int (*crt_bundle_attach)(void* conf);
    bool keep_alive_enable;
    bool disable_auto_redirect;
} esp_http_client_config_t;

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config);
esp_err_t esp_http_client_set_url(esp_http_client_handle_t client, const char* url);
esp_err_t esp_http_client_open(esp_http_client_handle_t client, int write_len);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client);
int esp_http_client_get_status_code(esp_http_client_handle_t client);
int esp_http_client_read(esp_http_client_handle_t client, char* buffer, int len);
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client);
esp_err_t esp_http_client_close(esp_http_client_handle_t client);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client);

#endif
