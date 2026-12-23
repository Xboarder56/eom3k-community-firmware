#ifndef __native_stub_esp_https_server_h
#define __native_stub_esp_https_server_h

// Native-test stand-in: see README.md in this directory. The names of ESP-IDF 6.1.
#include "esp_http_server.h"

typedef struct {
    httpd_config_t httpd;
    const uint8_t *servercert, *prvtkey_pem;
    size_t servercert_len, prvtkey_len;
    uint16_t port_secure;
} httpd_ssl_config_t;
#define HTTPD_SSL_CONFIG_DEFAULT() \
    { .httpd = { .stack_size = 10240, .core_id = HTTPD_STUB_EITHER_CORE }, .port_secure = 443 }

esp_err_t httpd_ssl_start(httpd_handle_t* handle, httpd_ssl_config_t* config);

#endif
