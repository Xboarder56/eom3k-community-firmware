/**
 * remote_update_url, the address firmware comes from: src/api/config.c (configSet) and src/actions/config.c
 * (a plugin's set_system_config) as they are, with what they call replaced. The console's command over the
 * WebSocket (serialCmd) is in test_console_policy.c: `config set` is on nobody's list there.
 *
 * And time_zone and use_ssl, which neither of the two takes as they come.
 */
#define __native_stub_cJSON_h
#define cJSON_GetObjectItem real_cJSON_GetObjectItem
#define cJSON_AddStringToObject real_cJSON_AddStringToObject
#define cJSON_AddNumberToObject real_cJSON_AddNumberToObject
#define cJSON_AddBoolToObject real_cJSON_AddBoolToObject
#include "../vendor/cjson/cJSON.h"

#define __SDHelper_h
#define __config_defs_h
#define __websocket_handler_h
#define __system__config_saver_h
#define __util__config_saver_h
#define __ui__ui_h
#define __ui_h
#include "config.h"
#include "esp_err.h"
#include "system/http_server.h"
#include "util/config_schema.h"
#include "util/json_print.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

typedef struct websocket_client { bool own_page; } websocket_client_t;
typedef enum { CMD_FAIL = -1, CMD_OK = 0, CMD_ARG_ERR = 1, CMD_NOT_FOUND = 255 } command_err_t;
typedef struct {
    const char* command;
    command_err_t (*func)(cJSON*, cJSON*, websocket_client_t*);
} websocket_command_t;
static void websocket_register_command(const websocket_command_t* c) {}
static void websocket_add_error(cJSON* r, const char* message, const char* code) { cJSON_AddStringToObject(r, "code", code); }
#define esp_err_to_name(e) "error"
#define config_saver_save_and_wait(ms) ESP_OK
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_TIMEOUT 0x107
#define ui_redraw_all() ((void)0)
#define eom_hal_get_sd_size_bytes() 1000LL
#define eom_hal_get_sd_mount_point() "/sd"
#define config_enqueue_save(ms) ((void)0)
#define config_not_saved() NULL
#define config_to_json(root, config) ((void)0)
#define config_ignored_keys(root, ignored) ((void)0)
#define json_add_owned(o, k, t, raw) false
#define config_schema_count() 0
#define config_text_write(...) true
#define config_schema_get(i, config, item) false
// The check itself is in test_http_server.c. Here: what it is asked, and what follows from its answer.
static struct { int asked; bool on; char cert[32], key[32]; https_setup_drop_t answer; } ssl;
#define http_server_ssl_change test_ssl_change
static https_setup_drop_t test_ssl_change(bool on, const char* cert, const char* key) {
    ssl.asked++;
    ssl.on = on;
    snprintf(ssl.cert, sizeof(ssl.cert), "%s", cert != NULL ? cert : "(default)");
    snprintf(ssl.key, sizeof(ssl.key), "%s", key != NULL ? key : "(default)");
    return ssl.answer;
}
#define atob(text) (!strcmp(text, "true"))

// What gets through to the settings.
static cJSON* merged;
#define json_to_config_merge test_merge
static size_t test_merge(cJSON* root, config_t* config, cJSON* keys) {
    cJSON_Delete(merged);
    merged = cJSON_Duplicate(root, true);
    return 0;
}
#define get_config_value test_get_value
static bool test_get_value(const char* key, char* out, size_t size) { return false; }
static char set_key[64];
#define set_config_value test_set_value
static bool test_set_value(const char* key, const char* value, bool* reboot) {
    snprintf(set_key, sizeof(set_key), "%s", key);
    return true;
}
#include "api/index.h"
#define api_firmware_own_address(out, size) snprintf(out, size, "http://192.168.1.20/")

#define cmd_config_set update_address_cmd_config_set
#include "../../src/api/config.c"

// ---- a plugin's side ----
#define __mt_actions_h
#define __actions__index_h
typedef struct { int raised; const char* arg[2]; } mta_plugin_t;
typedef struct mta_scope mta_scope_t;
typedef struct mta_arg mta_arg_t;
#define MTA_KIND_STRING 1
#define MTA_RT_ERR_HOST_DISPATCH_FAILED 1
typedef struct { const char* name; int kind; } mta_arg_spec_t;
typedef struct { struct { const char* s; } val; } mta_argv_t;
static int mta_read_args(mta_plugin_t* p, mta_scope_t* s, mta_arg_t* a, int n, const mta_arg_spec_t* specs, int want, mta_argv_t* v, const char* name) {
    for (int i = 0; i < want; i++) v[i].val.s = p->arg[i];
    return 0;
}
static int mta_raise(mta_plugin_t* p, int code, const char* fmt, ...) { p->raised++; return -1; }
static int mta_return_int(mta_plugin_t* p, mta_scope_t* s, int value) { return value; }
static int mta_return_string(mta_plugin_t* p, mta_scope_t* s, const char* text) { return 0; }
#define mta_register_system_function(name, fn, perm) ((void)(fn))
#include "../../src/actions/config.c"

// ---- tests ----
static char stock[] = "https://example.org/feed";
static const char* const SPELLINGS[] = { "remote_update_url", "REMOTE_UPDATE_URL", "Remote_Update_Url" };
static cJSON* reply;

static void _set(bool own_page, const char* json) {
    websocket_client_t client = { own_page };
    cJSON* command = cJSON_Parse(json);
    TEST_ASSERT_NOT_NULL_MESSAGE(command, json);
    cJSON_Delete(reply);
    cJSON_Delete(merged);
    merged = NULL;
    reply = cJSON_CreateObject();
    Config.remote_update_url = stock;
    TEST_ASSERT_EQUAL_INT(CMD_OK, update_address_cmd_config_set(command, reply, &client));
    Config.remote_update_url = NULL;
    cJSON_Delete(command);
    TEST_ASSERT_NOT_NULL(merged);
}
static void _is_refused(const char* json, const char* name) {
    _set(false, json);
    for (cJSON* m = merged->child; m != NULL; m = m->next) {
        TEST_ASSERT_FALSE_MESSAGE(config_schema_is_update_address(m->string), json);
    }
    cJSON* ignored = cJSON_GetObjectItem(reply, "ignored");
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, cJSON_GetArraySize(ignored), json);
    TEST_ASSERT_EQUAL_STRING(name, cJSON_GetArrayItem(ignored, 0)->valuestring);
    cJSON* why = cJSON_GetObjectItem(cJSON_GetObjectItem(reply, "ignoredReasons"), "remote_update_url");
    TEST_ASSERT_EQUAL_STRING("not_own_page", why->valuestring);
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.20/", cJSON_GetObjectItem(reply, "address")->valuestring);
}

void test_update_address_config_set_from_another_page(void) {
    char json[256];
    static const char* const values[] = { "\"https://evil.example\"", "\"\"", "null", "7", "true", "[]", "{}" };
    for (size_t i = 0; i < 3; i++) {
        for (size_t k = 0; k < 7; k++) {
            snprintf(json, sizeof(json), "{\"motor_max_speed\":90,\"%s\":%s,\"nonce\":4}", SPELLINGS[i], values[k]);
            _is_refused(json, SPELLINGS[i]);
            // The rest is taken as usual.
            TEST_ASSERT_EQUAL_INT(90, cJSON_GetObjectItem(merged, "motor_max_speed")->valueint);
        }
    }
    // Written with an escape, and more than one of them, with the present value first.
    _is_refused("{\"remote\\u005fupdate_url\":\"https://evil.example\"}", "remote_update_url");
    _is_refused(
        "{\"remote_update_url\":\"https://example.org/feed\",\"a\":1,\"Remote_update_url\":\"x\",\"REMOTE_UPDATE_URL\":\"y\"}",
        "Remote_update_url"
    );
    // The same value is no change, as from a client that sends all of configList back.
    _set(false, "{\"remote_update_url\":\"https://example.org/feed\",\"motor_max_speed\":90}");
    TEST_ASSERT_NULL(cJSON_GetObjectItem(reply, "ignored"));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(reply, "ignoredReasons"));
    TEST_ASSERT_EQUAL_INT(1, cJSON_GetArraySize(merged));
}

void test_update_address_config_set_from_the_own_page(void) {
    _set(true, "{\"remote_update_url\":\"https://example.org/feed/test\"}");
    TEST_ASSERT_EQUAL_STRING("https://example.org/feed/test", cJSON_GetObjectItem(merged, "remote_update_url")->valuestring);
    TEST_ASSERT_EQUAL_INT(0, cJSON_GetArraySize(reply));
}

/** config_rename.c gives settings of older versions their new names: none becomes this one, and only in files. */
void test_update_address_has_no_old_name(void) {
    static const char* const old[] = { "arousal_peak_gate", "arousal_trough_relax_s", "arousal_count_rising",
                                       "od_rebaseline_ms", "od_rebaseline_all_states", "update_url", "remote_update_url " };
    int config_rename_old_keys(cJSON*);
    for (size_t i = 0; i < 7; i++) {
        cJSON* root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, old[i], "https://evil.example");
        config_rename_old_keys(root);
        TEST_ASSERT_FALSE_MESSAGE(config_schema_is_update_address(root->child->string), old[i]);
        cJSON_Delete(root);
    }
}

void test_update_address_plugins_never(void) {
    for (size_t i = 0; i < 3; i++) {
        mta_plugin_t plugin = { 0, { SPELLINGS[i], "https://evil.example" } };
        set_key[0] = '\0';
        TEST_ASSERT_EQUAL_INT(-1, host_set_system_config(&plugin, NULL, NULL, 2));
        TEST_ASSERT_EQUAL_INT(1, plugin.raised);
        TEST_ASSERT_EQUAL_STRING("", set_key);
    }
    mta_plugin_t plugin = { 0, { "motor_max_speed", "90" } };
    TEST_ASSERT_EQUAL_INT(0, host_set_system_config(&plugin, NULL, NULL, 2));
    TEST_ASSERT_EQUAL_STRING("motor_max_speed", set_key);
}

static int _plugin_sets(const char* key, const char* value) {
    mta_plugin_t plugin = { 0, { key, value } };
    set_key[0] = '\0';
    int result = host_set_system_config(&plugin, NULL, NULL, 2);
    TEST_ASSERT_EQUAL_INT_MESSAGE(result < 0, plugin.raised, value);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(result < 0 ? "" : key, set_key, value);
    return result;
}

void test_plugin_sets_time_zone_as_config_set_does(void) {
    static const char* const bad[] = { "Europe/Berlin", "", "CET", "5" };
    static const char* const good[] = { "UTC0", "CET-1CEST,M3.5.0,M10.5.0/3", "PST8PDT,M3.2.0,M11.1.0" };
    for (size_t i = 0; i < 4; i++) {
        // configSet refuses the same texts (cmd_config_set asks the same function).
        TEST_ASSERT_FALSE_MESSAGE(wall_clock_tz_valid(bad[i]), bad[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(-1, _plugin_sets("time_zone", bad[i]), bad[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(-1, _plugin_sets("Time_Zone", bad[i]), bad[i]);
    }
    for (size_t i = 0; i < 3; i++) TEST_ASSERT_EQUAL_INT_MESSAGE(0, _plugin_sets("time_zone", good[i]), good[i]);
}

void test_plugin_sets_ssl_as_config_set_does(void) {
    static const char* const keys[] = { "use_ssl", "USE_SSL", "ssl_cacert_path", "ssl_prvtkey_path" };
    static char cert[] = "mine.pem";
    Config.use_ssl = false;
    Config.ssl_cacert_path = cert;
    Config.ssl_prvtkey_path = NULL;
    for (size_t i = 0; i < 4; i++) {
        const char* value = i < 2 ? "true" : "other.pem";
        memset(&ssl, 0, sizeof(ssl));
        ssl.answer = i < 2 ? HTTPS_SETUP_DROP_SSL : HTTPS_SETUP_DROP_PATHS;
        TEST_ASSERT_EQUAL_INT_MESSAGE(-1, _plugin_sets(keys[i], value), keys[i]);
        TEST_ASSERT_EQUAL_INT(1, ssl.asked);
        // As the settings would be: this one's new value, the others as they are.
        TEST_ASSERT_EQUAL_INT_MESSAGE(i < 2, ssl.on, keys[i]);
        TEST_ASSERT_EQUAL_STRING(i == 2 ? "other.pem" : "mine.pem", ssl.cert);
        TEST_ASSERT_EQUAL_STRING(i == 3 ? "other.pem" : "(default)", ssl.key);
        ssl.answer = HTTPS_SETUP_TAKE;
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, _plugin_sets(keys[i], value), keys[i]);
    }
    // No other setting asks for the card.
    ssl.asked = 0;
    TEST_ASSERT_EQUAL_INT(0, _plugin_sets("motor_max_speed", "90"));
    TEST_ASSERT_EQUAL_INT(0, ssl.asked);
    Config.ssl_cacert_path = NULL;
}

void test_config_set_leaves_out_unusable_ssl(void) {
    Config.use_ssl = false;
    Config.ssl_cacert_path = Config.ssl_prvtkey_path = NULL;
    memset(&ssl, 0, sizeof(ssl));
    ssl.answer = HTTPS_SETUP_DROP_SSL;
    _set(true, "{\"use_ssl\":true,\"ssl_cacert_path\":\"a.pem\",\"ssl_prvtkey_path\":null,\"motor_max_speed\":90}");
    TEST_ASSERT_TRUE(ssl.on);
    TEST_ASSERT_EQUAL_STRING("a.pem", ssl.cert);
    TEST_ASSERT_EQUAL_STRING("(default)", ssl.key);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(merged, "use_ssl"));
    TEST_ASSERT_EQUAL_INT(3, cJSON_GetArraySize(merged));
    cJSON* ignored = cJSON_GetObjectItem(reply, "ignored");
    TEST_ASSERT_EQUAL_INT(1, cJSON_GetArraySize(ignored));
    TEST_ASSERT_EQUAL_STRING("use_ssl", cJSON_GetArrayItem(ignored, 0)->valuestring);

    ssl.answer = HTTPS_SETUP_DROP_PATHS;
    _set(true, "{\"ssl_cacert_path\":\"a.pem\",\"ssl_prvtkey_path\":\"b.pem\",\"motor_max_speed\":90}");
    TEST_ASSERT_EQUAL_INT(1, cJSON_GetArraySize(merged));
    TEST_ASSERT_EQUAL_INT(2, cJSON_GetArraySize(cJSON_GetObjectItem(reply, "ignored")));

    ssl.answer = HTTPS_SETUP_TAKE;
    _set(true, "{\"use_ssl\":true,\"motor_max_speed\":90}");
    TEST_ASSERT_EQUAL_INT(2, cJSON_GetArraySize(merged));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(reply, "ignored"));
}
