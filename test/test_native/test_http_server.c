/**
 * Starting the web server (src/system/http_server.c, the file itself): with use_ssl on it is HTTPS or
 * nothing. Whatever keeps HTTPS from starting, no plain HTTP server starts in its place.
 */
// Headers of the firmware that need the device's libraries: what http_server.c uses of them.
#define __api_index_h
#define __websocket_handler_h
#define __ui__toast_h
#include "esp_http_server.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void api_register_all(void) {}
static esp_err_t websocket_handler(httpd_req_t* req) { return ESP_OK; }
static esp_err_t websocket_open_fd(httpd_handle_t h, int fd) { return ESP_OK; }
static void websocket_close_fd(httpd_handle_t h, int fd) {}
static void websocket_server_started(httpd_handle_t h) {}
static void websocket_server_stopping(void) {}
static char toast[128];
#define ui_toast(fmt, text) snprintf(toast, sizeof(toast), fmt, text)

// The card: file names and texts.
#define __util__fs_h
static struct { const char *name, *text; } card[3];
static const char* fs_sd_root(void) { return "/sd"; }
static size_t fs_read_file(const char* path, char** data) {
    *data = NULL;
    for (int i = 0; i < 3; i++) {
        if (card[i].name == NULL || strncmp(path, "/sd/", 4) || strcmp(path + 4, card[i].name)) continue;
        *data = malloc(strlen(card[i].text) + 1);
        strcpy(*data, card[i].text);
        return strlen(card[i].text) + 1;
    }
    return 0;
}
#define esp_err_to_name http_server_test_err_name
static const char* http_server_test_err_name(esp_err_t err) { return "error"; }

static long long card_bytes = 1000;
#define eom_hal_get_sd_size_bytes() card_bytes
#include "../../src/system/http_server.c"

#include <unity.h>

int esp_get_free_heap_size(void) { return 100000; }

static int plain_starts, ssl_starts, last_port, last_core;
static esp_err_t ssl_result;
esp_err_t httpd_start(httpd_handle_t* handle, const httpd_config_t* config) {
    plain_starts++;
    last_port = config->server_port;
    last_core = config->core_id;
    *handle = &plain_starts;
    return ESP_OK;
}
esp_err_t httpd_ssl_start(httpd_handle_t* handle, httpd_ssl_config_t* config) {
    ssl_starts++;
    last_port = config->port_secure;
    last_core = config->httpd.core_id;
    TEST_ASSERT_TRUE(https_setup_is_certificate((const char*)config->servercert));
    TEST_ASSERT_TRUE(https_setup_is_private_key((const char*)config->prvtkey_pem));
    if (ssl_result == ESP_OK) *handle = &ssl_starts;
    return ssl_result;
}
static int stops, stops_announced;
esp_err_t httpd_stop(httpd_handle_t handle) {
    stops++;
    // The real one waits here for the server's task, which may be sending a page.
    if (http_server_stopping()) stops_announced++;
    return ESP_OK;
}
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t* uri) { return ESP_OK; }

#define CERT "-----BEGIN CERTIFICATE-----\nMIIB\n-----END CERTIFICATE-----\n"
#define KEY "-----BEGIN PRIVATE KEY-----\nMIIB\n-----END PRIVATE KEY-----\n"

static void setup(bool ssl, int port, const char* cert, const char* key) {
    http_server_disconnect();
    plain_starts = ssl_starts = last_port = 0;
    last_core = -1;
    ssl_result = ESP_OK;
    toast[0] = '\0';
    memset(card, 0, sizeof(card));
    card[0].name = cert != NULL ? "cert.pem" : NULL;
    card[0].text = cert;
    card[1].name = key != NULL ? "key.pem" : NULL;
    card[1].text = key;
    Config.use_ssl = ssl;
    Config.websocket_port = port;
    Config.ssl_cacert_path = Config.ssl_prvtkey_path = NULL;
}

static void expect_no_server(const char* message, const char* what) {
    // Tried again at the next connect, with the same result.
    for (int i = 0; i < 2; i++) {
        TEST_ASSERT_EQUAL_MESSAGE(ESP_FAIL, http_server_connect(), what);
        TEST_ASSERT_EQUAL_MESSAGE(0, plain_starts, what);
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(toast, message), what);
        toast[0] = '\0';
    }
}

void test_http_server_ssl_without_usable_files_starts_nothing(void) {
    static const struct { const char *cert, *key, *what; } cases[] = {
        { NULL, NULL, "no files" },
        { NULL, KEY, "no certificate" },
        { CERT, NULL, "no key" },
        { "", KEY, "empty certificate" },
        { CERT, "", "empty key" },
        { "<html>404</html>", KEY, "another kind of file" },
        { KEY, CERT, "swapped" },
        { CERT, "-----BEGIN ENCRYPTED PRIVATE KEY-----\nMIIB", "key with a password" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        setup(true, 80, cases[i].cert, cases[i].key);
        expect_no_server("SSL: no certificate.", cases[i].what);
        TEST_ASSERT_EQUAL_MESSAGE(0, ssl_starts, cases[i].what);
        TEST_ASSERT_FALSE_MESSAGE(http_server_ssl_files_ok(NULL, NULL), cases[i].what);
    }
}

void test_http_server_ssl_start_failing_starts_nothing(void) {
    static const esp_err_t errors[] = { ESP_FAIL, 0x101 /* no memory */, ESP_ERR_INVALID_ARG, 0xb008 };
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++) {
        setup(true, 80, CERT, KEY);
        ssl_result = errors[i];
        expect_no_server("SSL did not start.", "HTTPS start fails");
        TEST_ASSERT_EQUAL(2, ssl_starts);
        // The next connect starts it once the cause is gone.
        ssl_result = ESP_OK;
        TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
        TEST_ASSERT_EQUAL(0, plain_starts);
    }
}

void test_http_server_ports(void) {
    setup(true, 80, CERT, KEY);
    TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
    TEST_ASSERT_EQUAL(443, last_port);
    TEST_ASSERT_EQUAL(0, plain_starts);
    TEST_ASSERT_EQUAL_STRING("", toast);
    setup(true, 8443, CERT, KEY);
    TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
    TEST_ASSERT_EQUAL(8443, last_port);
    bool https = false;
    uint16_t port = 0;
    http_server_get_address(&https, &port);
    TEST_ASSERT_TRUE(https && port == 8443);
    // As started, whatever the settings say since.
    Config.use_ssl = false;
    Config.websocket_port = 81;
    http_server_get_address(&https, &port);
    TEST_ASSERT_TRUE(https && port == 8443);
    setup(false, 8080, NULL, NULL);
    TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
    TEST_ASSERT_EQUAL(8080, last_port);
    http_server_get_address(&https, &port);
    TEST_ASSERT_TRUE(!https && port == 8080);
    TEST_ASSERT_EQUAL(0, ssl_starts);
}

// The server's task is made for core 0, HTTP and HTTPS: ESP-IDF's default is either core, which is the
// core of whoever starts the server, the main task's (doc/IDF61.md, "Tasks and cores").
void test_http_server_task_is_on_core_0(void) {
    setup(false, 80, NULL, NULL);
    TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
    TEST_ASSERT_EQUAL(1, plain_starts);
    TEST_ASSERT_EQUAL(0, last_core);
    setup(true, 80, CERT, KEY);
    TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
    TEST_ASSERT_EQUAL(1, ssl_starts);
    TEST_ASSERT_EQUAL(0, last_core);
    setup(false, 80, NULL, NULL);
}

// While the server is being stopped a page load must know it (web_ui.c: it then ends at its usual
// deadline, as with somebody waiting), and not before or after.
void test_http_server_says_while_it_is_being_stopped(void) {
    setup(false, 80, NULL, NULL);
    stops = stops_announced = 0;
    TEST_ASSERT_FALSE(http_server_stopping());
    TEST_ASSERT_EQUAL(ESP_OK, http_server_connect());
    TEST_ASSERT_FALSE(http_server_stopping());
    http_server_disconnect();
    TEST_ASSERT_EQUAL(1, stops);
    TEST_ASSERT_EQUAL(1, stops_announced);
    TEST_ASSERT_FALSE(http_server_stopping());
    // No server: nothing is stopped.
    http_server_disconnect();
    TEST_ASSERT_EQUAL(1, stops);
    TEST_ASSERT_FALSE(http_server_stopping());
}

void test_http_server_ssl_files_by_name(void) {
    setup(false, 80, CERT, KEY);
    TEST_ASSERT_TRUE(http_server_ssl_files_ok(NULL, NULL));
    TEST_ASSERT_TRUE(http_server_ssl_files_ok("", "")); // as configList gives an unset one
    TEST_ASSERT_FALSE(http_server_ssl_files_ok("mine.pem", NULL));
    card[2].name = "mine.pem";
    card[2].text = CERT;
    TEST_ASSERT_TRUE(http_server_ssl_files_ok("mine.pem", NULL));
    TEST_ASSERT_FALSE(http_server_ssl_files_ok(NULL, "mine.pem"));
    setup(false, 80, NULL, NULL);
}

// What configSet and a plugin's set_system_config leave out (api/config.c, actions/config.c).
void test_http_server_ssl_change(void) {
    static char mine[] = "mine.pem";
    setup(false, 80, NULL, NULL);
    // Without files: not turned on, while names for later can be set.
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_DROP_SSL, http_server_ssl_change(true, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_TAKE, http_server_ssl_change(false, "mine.pem", NULL));
    // With them, under the names after the change.
    setup(false, 80, CERT, KEY);
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_TAKE, http_server_ssl_change(true, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_DROP_SSL, http_server_ssl_change(true, "mine.pem", NULL));
    card[2].name = "mine.pem";
    card[2].text = CERT;
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_TAKE, http_server_ssl_change(true, "mine.pem", ""));
    // On already: a name whose file cannot be used is left out; "" is the default name, no change.
    Config.use_ssl = true;
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_DROP_PATHS, http_server_ssl_change(true, "gone.pem", NULL));
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_TAKE, http_server_ssl_change(true, "mine.pem", NULL));
    Config.ssl_cacert_path = mine;
    card[2].name = NULL;
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_TAKE, http_server_ssl_change(true, "mine.pem", "")); // sent back
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_TAKE, http_server_ssl_change(false, "gone.pem", NULL));
    // No card: no files, whatever the reading says.
    setup(false, 80, CERT, KEY);
    card_bytes = 0;
    TEST_ASSERT_EQUAL_INT(HTTPS_SETUP_DROP_SSL, http_server_ssl_change(true, NULL, NULL));
    card_bytes = 1000;
    setup(false, 80, NULL, NULL);
}
