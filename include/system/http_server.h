#ifndef __http_server_h
#define __http_server_h

#include "esp_err.h"
#include "util/https_setup.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t http_server_init(void);
/** The server runs, also while the Wi-Fi link is lost. Main task only, as connect and disconnect. */
bool http_server_running(void);
esp_err_t http_server_connect(void);
void http_server_disconnect(void);
/**
 * The server is being stopped, and the task that stops it waits for the server's own task. A page
 * load under way then ends as it would with somebody else waiting (web_ui.c). Any task.
 */
bool http_server_stopping(void);
/** The scheme and the port the running server was started with (the settings may have changed since). */
void http_server_get_address(bool* https, uint16_t* port);
/**
 * Whether the card has a certificate and a key for use_ssl, under the names in ssl_cacert_path and
 * ssl_prvtkey_path (NULL or "": the defaults, cert.pem and key.pem). Reads both files.
 */
bool http_server_ssl_files_ok(const char* cert_setting, const char* key_setting);
/**
 * What of a change of the settings must be left out so that HTTPS is not set up without its files:
 * use_ssl, or the file names while it is on already. That would leave no web server at the next start, and
 * then the setting could be undone only in config.json on a computer. `on` and the names are use_ssl,
 * ssl_cacert_path and ssl_prvtkey_path as they would be after the change (NULL and "" are the default
 * name). Reads the files only if it matters. For configSet and for plugins (set_system_config).
 */
https_setup_drop_t
http_server_ssl_change(bool on, const char* cert_setting, const char* key_setting);

#ifdef __cplusplus
}
#endif

#endif
