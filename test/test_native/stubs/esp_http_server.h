#ifndef __native_stub_esp_http_server_h
#define __native_stub_esp_http_server_h

// Native-test stand-in: see README.md in this directory. What src/system/http_server.c names.
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void* httpd_handle_t;
typedef struct httpd_req httpd_req_t;
#define HTTP_GET 1

// ESP-IDF's tskNO_AFFINITY: HTTPD_DEFAULT_CONFIG() and HTTPD_SSL_CONFIG_DEFAULT() leave the task to either core.
#define HTTPD_STUB_EITHER_CORE 0x7FFFFFFF

typedef struct {
    size_t stack_size;
    int core_id;
    uint16_t server_port;
    uint16_t max_open_sockets;
    bool lru_purge_enable;
    uint16_t recv_wait_timeout, send_wait_timeout;
    esp_err_t (*open_fn)(httpd_handle_t, int);
    void (*close_fn)(httpd_handle_t, int);
} httpd_config_t;
#define HTTPD_DEFAULT_CONFIG() { .stack_size = 4096, .core_id = HTTPD_STUB_EITHER_CORE, .server_port = 80 }

typedef struct {
    const char* uri;
    int method;
    esp_err_t (*handler)(httpd_req_t*);
    void* user_ctx;
    bool is_websocket, handle_ws_control_frames;
} httpd_uri_t;

esp_err_t httpd_start(httpd_handle_t* handle, const httpd_config_t* config);
esp_err_t httpd_stop(httpd_handle_t handle);
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t* uri);

#endif
