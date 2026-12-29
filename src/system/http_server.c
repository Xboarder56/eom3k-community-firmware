#include "system/http_server.h"
#include "api/index.h"
#include "config.h"
#include "eom-hal.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "system/websocket_handler.h"
#include "ui/toast.h"
#include "util/fs.h"
#include "util/https_setup.h"
#include "util/i18n.h"
#include "util/idf_compat.h"
#include <string.h>

#define DEFAULT_CACERT_PATH "cert.pem"
#define DEFAULT_PRVTKEY_PATH "key.pem"

static const char* TAG = "http_server";
static httpd_handle_t _server = NULL;
// What it was started with. Set before it takes a connection.
static bool _https = false;
static uint16_t _port = 80;

static const httpd_uri_t routes[] = { {
    .uri = "/",
    .method = HTTP_GET,
    .handler = &websocket_handler,
    .user_ctx = NULL,
    .is_websocket = true,
    // Let esp_http_server answer PING with PONG and CLOSE with CLOSE (RFC 6455). The handler
    // used to receive these frames and only log them, so clients that send keepalive pings
    // timed out and every close stalled until the client gave up.
    .handle_ws_control_frames = false,
#if CONFIG_HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT
    // ESP-IDF 6 does not call the handler for an upgrade (4.4 does): the Origin is read here.
    .ws_pre_handshake_cb = &websocket_note_origin,
#endif
} };

static void init_routes(httpd_handle_t server) {
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_uri_t route = routes[i];
        ESP_LOGI(TAG, "* Route: %s", route.uri);
        httpd_register_uri_handler(server, &route);
    }
}

// A file named by a setting, or by its default, from the card. NULL if there is none; free() it.
// An empty setting is the default too: configList gives one that is not set as "".
static char* read_pem(const char* setting, const char* default_name, size_t* len) {
    char path[CONFIG_PATH_MAX];
    char* text = NULL;
    const char* name = setting != NULL && setting[0] != '\0' ? setting : default_name;
    sniprintf(path, sizeof(path), "%s/%s", fs_sd_root(), name);
    *len = fs_read_file(path, &text);
    return text;
}

typedef struct {
    char *cert, *key;
    size_t cert_len, key_len;
} ssl_files_t;

static void free_ssl_files(ssl_files_t* files) {
    free(files->cert);
    free(files->key);
}

// Both files, or false (and nothing to free) if one is missing or is not what it should be.
static bool read_ssl_files(const char* cert_setting, const char* key_setting, ssl_files_t* files) {
    files->cert = read_pem(cert_setting, DEFAULT_CACERT_PATH, &files->cert_len);
    files->key = read_pem(key_setting, DEFAULT_PRVTKEY_PATH, &files->key_len);
    bool cert_ok = https_setup_is_certificate(files->cert);
    bool key_ok = https_setup_is_private_key(files->key);
    if (cert_ok && key_ok) return true;

    if (!cert_ok) ESP_LOGE(TAG, "The SSL certificate is missing or is not a PEM certificate");
    if (!key_ok) ESP_LOGE(TAG, "The SSL key is missing or is not a PEM key without a password");
    free_ssl_files(files);
    return false;
}

bool http_server_ssl_files_ok(const char* cert_setting, const char* key_setting) {
    ssl_files_t files;
    if (!read_ssl_files(cert_setting, key_setting, &files)) return false;
    free_ssl_files(&files);
    return true;
}

// NULL and "" are the same, the default name.
static bool same_name(const char* a, const char* b) {
    return strcmp(a != NULL ? a : "", b != NULL ? b : "") == 0;
}

https_setup_drop_t
http_server_ssl_change(bool on, const char* cert_setting, const char* key_setting) {
    bool paths_change = !same_name(cert_setting, Config.ssl_cacert_path) ||
                        !same_name(key_setting, Config.ssl_prvtkey_path);
    if (!https_setup_must_check(Config.use_ssl, on, paths_change)) return HTTPS_SETUP_TAKE;
    // No card: no files.
    bool files_ok =
        eom_hal_get_sd_size_bytes() > 0 && http_server_ssl_files_ok(cert_setting, key_setting);
    return https_setup_check(Config.use_ssl, on, paths_change, files_ok);
}

// HTTPS with the settings of the plain server. ESP_ERR_NOT_FOUND: no usable certificate or key.
static esp_err_t start_ssl(httpd_handle_t* server, const httpd_config_t* config) {
    httpd_ssl_config_t ssl_config = HTTPD_SSL_CONFIG_DEFAULT();

    // Take our server settings, but keep the task stack the TLS default asks for: a TLS
    // handshake does not fit the plain server's stack, which this assignment used to set.
    size_t ssl_stack_size = ssl_config.httpd.stack_size;
    ssl_config.httpd = *config;

    if (ssl_config.httpd.stack_size < ssl_stack_size) {
        ssl_config.httpd.stack_size = ssl_stack_size;
    }

    // httpd_ssl_start() listens on this one, whatever httpd.server_port says.
    ssl_config.port_secure = https_setup_port(Config.websocket_port);
    ESP_LOGI(
        TAG,
        "Starting SSL server on port: %d (%d bytes free)",
        ssl_config.port_secure,
        esp_get_free_heap_size()
    );

    ssl_files_t files;
    if (!read_ssl_files(Config.ssl_cacert_path, Config.ssl_prvtkey_path, &files)) {
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "%s", files.cert);
    ssl_config.EOM_SSL_CERT = (const uint8_t*)files.cert;
    ssl_config.EOM_SSL_CERT_LEN = files.cert_len;
    ssl_config.prvtkey_pem = (const uint8_t*)files.key;
    ssl_config.prvtkey_len = files.key_len;
    ESP_LOGI(TAG, "SSL Certificates provisioned. (%d bytes free)", esp_get_free_heap_size());

    esp_err_t err = httpd_ssl_start(server, &ssl_config); // keeps copies of both
    free_ssl_files(&files);
    return err;
}

static httpd_handle_t start_webserver(void) {
    esp_err_t err = ESP_OK;
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    if (Config.websocket_port > 0) {
        config.server_port = Config.websocket_port;
    }

    // Needs CONFIG_LWIP_MAX_SOCKETS >= max_open_sockets + 3 (listen + control sockets); the rest
    // of the socket pool is left for outbound connections (OTA, HTTP client).
    config.max_open_sockets = 4;

    // The command handlers run on this task, some down the SD card's path (pluginRemove,
    // pluginInstall, logList, logGet) with log lines on top (a full vfprintf each:
    // NEWLIB_NANO_FORMAT is off). 4096 left 720 bytes after ws_contract --clients (measured,
    // 2026-12-04), most likely in pluginRemove (848-byte frame, now 96: its buffers are on the
    // heap) over a card stat. By the frame sizes (-fstack-usage), 6144 leaves about 3.5 KB on
    // that path and about 3.3 KB on logList's; an error logged from inside the card driver (a
    // further vfprintf, about 1 KB) still leaves about 2.2 KB. Costs 2 KB of heap, only while
    // Wi-Fi is on.
    config.stack_size = 6144;

    // On core 0, with the network tasks it serves. The default is either core, and the task then starts
    // on the core of whoever starts the server: the main task's (wifi_manager_tick), where it would
    // interrupt the control loop for every page and command (main.c, CONTROL_CORE).
    config.core_id = 0;

    // When every slot is taken, drop the least recently used session instead of refusing new
    // clients. Stale sessions (peer vanished) otherwise lock everyone out.
    config.lru_purge_enable = true;

    // Bound how long a request handler may block on a slow peer (broadcasts never block).
    config.send_wait_timeout = 3;
    config.recv_wait_timeout = 5;

    // Open/Close callbacks
    config.open_fn = websocket_open_fd;
    config.close_fn = websocket_close_fd;

    _https = Config.use_ssl;
    _port = _https ? https_setup_port(Config.websocket_port) : config.server_port;

    if (Config.use_ssl) {
        err = start_ssl(&server, &config);
        if (err != ESP_OK) {
            // Never plain HTTP instead, whatever went wrong. Whoever turned this on chose
            // encryption: what clients send and read includes the Wi-Fi password (configSet,
            // configList), and anyone who can make the start fail could have it in the clear.
            // Without a server the device's own STOP, menus and toys go on working. The start is
            // tried again at the next connect. configSet refuses use_ssl without the files
            // (api/config.c), so this is a config.json edited by hand, a changed card, or memory.
            ESP_LOGE(TAG, "HTTPS did not start (%s): no web server", esp_err_to_name(err));
            if (err == ESP_ERR_NOT_FOUND) {
                ui_toast("%s", _("SSL: no certificate.\nNo web page. Add it\nor set use_ssl false\nin config.json."));
            } else {
                ui_toast("%s", _("SSL did not start.\nNo web page. Restart\nor set use_ssl false\nin config.json."));
            }
            return NULL;
        }
    } else {
        ESP_LOGI(TAG, "Starting server on port: %d", config.server_port);
        err = httpd_start(&server, &config);
    }

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Error starting server: %s", esp_err_to_name(err));
        return NULL;
    }

    ESP_LOGI(TAG, "Server started, registering routes.");
    init_routes(server);
    websocket_server_started(server);

    return server;
}

// Set by the task that stops the server, for as long as it waits for the server's task.
static volatile bool _stopping = false;

bool http_server_stopping(void) {
    return _stopping;
}

static void stop_webserver(httpd_handle_t server) {
    if (server == NULL) return;
    // httpd_stop() waits until the server's task has finished what it is doing.
    _stopping = true;
    websocket_server_stopping();
    httpd_stop(server);
    _stopping = false;
}

/**
 * Register the API. The server itself is started and stopped by wifi_manager
 * (http_server_connect / http_server_disconnect), so no IP/Wi-Fi event handlers are registered
 * here: doing both started the server twice, and the second start failed to bind and aborted.
 */
esp_err_t http_server_init(void) {
    api_register_all();
    return ESP_OK;
}

void http_server_get_address(bool* https, uint16_t* port) {
    *https = _https;
    *port = _port;
}

bool http_server_running(void) {
    return _server != NULL;
}

esp_err_t http_server_connect(void) {
    if (_server != NULL) return ESP_OK;
    _server = start_webserver();
    if (_server == NULL) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

void http_server_disconnect(void) {
    if (_server == NULL) return;
    stop_webserver(_server);
    _server = NULL;
}