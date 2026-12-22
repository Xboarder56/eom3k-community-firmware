#ifndef __http_server_h
#define __http_server_h

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t http_server_init(void);
esp_err_t http_server_connect(void);
void http_server_disconnect(void);
/**
 * Whether the card has a certificate and a key for use_ssl, under the names in ssl_cacert_path and
 * ssl_prvtkey_path (NULL or "": the defaults, cert.pem and key.pem). Reads both files.
 */
bool http_server_ssl_files_ok(const char* cert_setting, const char* key_setting);

#ifdef __cplusplus
}
#endif

#endif
