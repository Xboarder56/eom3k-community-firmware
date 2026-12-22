/**
 * Update Plugins, whole (src/system/plugin_update.c with system/plugin_install.c), against a pretend
 * server and a folder as the card: which plugins are offered, what is put in place, and what a server
 * that fails, lies or never ends leads to.
 */
#include <stdint.h>
static int64_t pretend_time(void);
#define esp_timer_get_time pretend_time
#include "../../src/system/plugin_update.c"
#undef esp_timer_get_time

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unity.h>

// ---- the server ----

typedef struct {
    const char* file;
    int status;
    char text[9000];
    size_t len;
} served_t;

static served_t served[8];
static size_t served_count;
static struct {
    int inits, opens, connects, cleanups;
    int fail_open_at;  // this open fails, once (0: none)
    int fail_all_from; // every open from this one on
    int break_after;   // the connection breaks after so many bytes of a body (0: never)
    const char* endless; // this file never ends
    bool drop_idle;    // the server closes a connection that waits for the next request
    char asked[600];
} net;

struct esp_http_client {
    bool connected;
    bool waiting; // the connection has served one request already
    const served_t* now;
    size_t at;
    char url[200];
} client;

static served_t* serve(const char* file, int status, const char* text) {
    served_t* s = NULL;
    for (size_t i = 0; i < served_count; i++) {
        if (!strcmp(served[i].file, file)) s = &served[i];
    }
    if (s == NULL) s = &served[served_count++];
    s->file = file;
    s->status = status;
    s->len = strlen(text);
    strcpy(s->text, text);
    return s;
}

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config) {
    TEST_ASSERT_NOT_NULL(config->crt_bundle_attach);
    TEST_ASSERT_TRUE(config->timeout_ms > 0);
    net.inits++;
    memset(&client, 0, sizeof(client));
    return &client;
}
esp_err_t esp_http_client_set_url(esp_http_client_handle_t c, const char* url) {
    snprintf(c->url, sizeof(c->url), "%s", url);
    return ESP_OK;
}
esp_err_t esp_http_client_open(esp_http_client_handle_t c, int write_len) {
    TEST_ASSERT_EQUAL(0, write_len);
    net.opens++;
    if (net.opens == net.fail_open_at || (net.fail_all_from && net.opens >= net.fail_all_from)) return ESP_FAIL;
    if (c->connected && c->waiting && net.drop_idle) return ESP_FAIL;
    if (!c->connected) net.connects++;
    c->connected = true;
    TEST_ASSERT_EQUAL_STRING_LEN(PLUGIN_UPDATE_SITE, c->url, strlen(PLUGIN_UPDATE_SITE));
    const char* file = c->url + strlen(PLUGIN_UPDATE_SITE);
    strcat(strcat(net.asked, file), " ");
    static const served_t nothing = { "", 404, "", 0 };
    c->now = &nothing;
    for (size_t i = 0; i < served_count; i++) {
        if (!strcmp(served[i].file, file)) c->now = &served[i];
    }
    c->at = 0;
    c->waiting = true;
    return ESP_OK;
}
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c) {
    return (int64_t)c->now->len;
}
int esp_http_client_get_status_code(esp_http_client_handle_t c) {
    return c->now->status;
}
static int64_t now_us;
static int64_t pretend_time(void) {
    return now_us;
}
int esp_http_client_read(esp_http_client_handle_t c, char* buffer, int len) {
    if (net.endless != NULL && !strcmp(net.endless, c->now->file)) {
        now_us += 1000000;
        memset(buffer, ' ', 100);
        return 100;
    }
    size_t left = c->now->len - c->at;
    size_t n = left < (size_t)len ? left : (size_t)len;
    if (net.break_after && c->at + n > (size_t)net.break_after) {
        n = c->at < (size_t)net.break_after ? (size_t)net.break_after - c->at : 0;
        if (n == 0) return -1;
    }
    memcpy(buffer, c->now->text + c->at, n);
    c->at += n;
    return (int)n;
}
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t c) {
    return c->at == c->now->len;
}
esp_err_t esp_http_client_close(esp_http_client_handle_t c) {
    c->connected = c->waiting = false;
    return ESP_OK;
}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t c) {
    c->connected = false;
    net.cleanups++;
    return ESP_OK;
}

// ---- the card and the installed plugins ----

static char card[200];
static char paths[4][300];
static plugin_update_item_t items[4];
static size_t count;
static char had[4][200];
static int progress_calls;

static bool has_permission(const void* plugin, const char* permission) {
    char want[60], group[60];
    snprintf(want, sizeof(want), ",%s,", permission);
    snprintf(group, sizeof(group), ",%.*s:*,", (int)strcspn(permission, ":"), permission);
    return strstr((const char*)plugin, want) != NULL || strstr((const char*)plugin, group) != NULL;
}
static void on_progress(size_t at, uint32_t received, uint32_t size) {
    TEST_ASSERT_TRUE(at < count && received <= size && size == items[at].size);
    progress_calls++;
}
static const plugin_update_env_t env = {
    .mount = card, .firmware = "2.1.3", .has_permission = has_permission, .progress = on_progress
};

static void put(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, path);
    fputs(text, f);
    fclose(f);
}
static bool holds(size_t at, const char* text) {
    static char got[9000];
    FILE* f = fopen(paths[at], "rb");
    if (f == NULL) return false;
    size_t n = fread(got, 1, sizeof(got) - 1, f);
    got[n] = '\0';
    fclose(f);
    return !strcmp(got, text);
}

static void clean(void) {
    char path[300];
    for (int i = 0; i < 4; i++) {
        unlink(paths[i]);
        snprintf(path, sizeof(path), "%s/plugins/p%d.part", card, i);
        TEST_ASSERT_NOT_EQUAL_MESSAGE(0, unlink(path), "a part file was left");
        snprintf(path, sizeof(path), "%s/plugins/p%d.prev", card, i);
        TEST_ASSERT_NOT_EQUAL_MESSAGE(0, unlink(path), "a .prev file was left");
    }
    snprintf(path, sizeof(path), "%s/plugins", card);
    rmdir(path);
    rmdir(card);
}

static const char* const NAMES[] = { "p0", "p1", "p2", "p3" };
static const char OLD[] = "the old file";

// A new card with `n` plugins on it, version 1.0.0, permission ui:notify, no warning; no server.
static void begin(size_t n) {
    memset(&net, 0, sizeof(net));
    memset(items, 0, sizeof(items));
    served_count = 0;
    progress_calls = 0;
    now_us = 0;
    count = n;
    const char* base = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    snprintf(card, sizeof(card), "%s/eom-plugin-update-%d", base, (int)getpid());
    char path[300];
    mkdir(card, 0755);
    snprintf(path, sizeof(path), "%s/plugins", card);
    mkdir(path, 0755);
    for (size_t i = 0; i < n; i++) {
        snprintf(paths[i], sizeof(paths[i]), "%s/plugins/p%d.json", card, (int)i);
        put(paths[i], OLD);
        strcpy(had[i], ",ui:notify,");
        items[i] = (plugin_update_item_t){
            .name = NAMES[i], .title = NAMES[i], .path = paths[i], .version = "1.0.0",
            .warning_id = "", .plugin = had[i],
        };
    }
}

static char files[4][9000];
/** The new file of plugin `i` and its line of the list, which says `listed` of its permissions. */
static void offer(size_t i, const char* version, const char* permissions, const char* listed, const char* firmware, const char* id, size_t pad, char* list) {
    int n = snprintf(files[i], sizeof(files[i]), "{\"name\":\"p%d\",\"version\":\"%s\",\"permissions\":%s,\"x\":\"", (int)i, version, permissions);
    memset(files[i] + n, 'y', pad);
    strcpy(files[i] + n + pad, "\"}");
    static char names[4][16];
    snprintf(names[i], sizeof(names[i]), "p%d.json", (int)i);
    serve(names[i], 200, files[i]);
    sprintf(list + strlen(list), "p%d\t%s\t%s\t%u\t%08x\t%s\t%s\n", (int)i, version, firmware, (unsigned)strlen(files[i]), (unsigned)transfer_crc32(0, (const uint8_t*)files[i], strlen(files[i])), id, listed);
}
#define NOTIFY "[\"ui:notify\"]"

static plugin_update_error_t check_list(const char* list) {
    serve(PLUGIN_UPDATE_LIST, 200, list);
    plugin_update_error_t err = plugin_update_check(&env, items, count);
    TEST_ASSERT_EQUAL(net.inits, net.cleanups);
    return err;
}
static const char* ended(char* list, int n) {
    sprintf(list + strlen(list), "end %d\n", n);
    return list;
}

void test_plugin_update_offers(void) {
    begin(4);
    char list[2000] = "eom-plugins 1\nelse\t9.0.0\t2.0.0\t5\t00000000\t\t[]\n";
    offer(0, "1.0.1", NOTIFY, NOTIFY, "2.1.0", "", 10, list);
    offer(1, "1.0.0", NOTIFY, NOTIFY, "2.1.0", "", 10, list);
    offer(2, "2.0.0", "[\"net:http\"]", "[\"ui:notify\",\"net:http\"]", "2.1.0", "", 10, list);
    offer(3, "1.1.0", NOTIFY, NOTIFY, "2.1.0", "11111111", 10, list);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_OK, check_list(ended(list, 5)));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_READY, items[0].state);
    TEST_ASSERT_EQUAL_STRING("1.0.1", items[0].to);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NONE, items[1].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_ASKS_MORE, items[2].state);
    TEST_ASSERT_EQUAL_STRING("net:http", items[2].detail);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NEW_WARNING, items[3].state);
    TEST_ASSERT_EQUAL_STRING("device.txt ", net.asked);

    // Other installed plugins: a newer one, one of no version, one that had the warning and one that
    // had more ("ui:*").
    items[0].version = "1.1.0";
    items[1].version = "nightly";
    items[3].warning_id = "11111111";
    strcpy(had[3], ",ui:*,motor:write,");
    char again[2000] = "eom-plugins 1\n";
    offer(0, "1.0.1", NOTIFY, NOTIFY, "2.1.0", "", 10, again);
    offer(1, "9.0.0", NOTIFY, NOTIFY, "2.1.0", "", 10, again);
    offer(2, "2.0.0", NOTIFY, NOTIFY, "2.1.4", "", 10, again);
    offer(3, "1.1.0", NOTIFY, NOTIFY, "2.1.0", "11111111", 10, again);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_OK, check_list(ended(again, 4)));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NONE, items[0].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NONE, items[1].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_FIRMWARE, items[2].state);
    TEST_ASSERT_EQUAL_STRING("2.1.4", items[2].detail);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_READY, items[3].state);
    for (size_t i = 0; i < 4; i++) TEST_ASSERT_TRUE(holds(i, OLD));
    clean();
}

void test_plugin_update_list_failures(void) {
    begin(1);
    char list[2000] = "eom-plugins 1\n";
    offer(0, "1.1.0", NOTIFY, NOTIFY, "2.1.0", "", 10, list);
    char whole[2000];
    strcpy(whole, list);
    ended(whole, 1);

    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, check_list("<!DOCTYPE html>"));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NEWER, check_list("eom-plugins 2\n"));
    // Cut off after a good line: the update it had offered is taken back.
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, check_list(list));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NONE, items[0].state);
    TEST_ASSERT_EQUAL_STRING("", items[0].to);
    // The same plugin twice.
    char twice[2000] = "eom-plugins 1\n";
    offer(0, "1.1.0", NOTIFY, NOTIFY, "2.1.0", "", 10, twice);
    offer(0, "1.2.0", NOTIFY, NOTIFY, "2.1.0", "", 10, twice);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, check_list(ended(twice, 2)));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NONE, items[0].state);
    // Not published; the server in trouble; moved elsewhere (not followed).
    for (int status = 301; status <= 503; status += 101) {
        serve(PLUGIN_UPDATE_LIST, status, whole);
        TEST_ASSERT_EQUAL(PLUGIN_UPDATE_REFUSED, plugin_update_check(&env, items, count));
    }
    // No connection; one that breaks; a list that never ends.
    serve(PLUGIN_UPDATE_LIST, 200, whole);
    net.fail_all_from = net.opens + 1;
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NO_ANSWER, plugin_update_check(&env, items, count));
    net.fail_all_from = 0;
    net.break_after = 30;
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NO_ANSWER, plugin_update_check(&env, items, count));
    net.break_after = 0;
    net.endless = PLUGIN_UPDATE_LIST;
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, plugin_update_check(&env, items, count));
    net.endless = NULL;
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NONE, items[0].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_OK, plugin_update_check(&env, items, count));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_READY, items[0].state);
    TEST_ASSERT_EQUAL(net.inits, net.cleanups);
    clean();
}

// All of `n` plugins have an update of about `pad` bytes, checked and READY.
static void ready(size_t n, size_t pad) {
    begin(n);
    char list[2000] = "eom-plugins 1\n";
    for (size_t i = 0; i < n; i++) offer(i, "1.1.0", NOTIFY, NOTIFY, "2.1.0", "", pad, list);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_OK, check_list(ended(list, (int)n)));
    for (size_t i = 0; i < n; i++) TEST_ASSERT_EQUAL(PLUGIN_UPDATE_READY, items[i].state);
    memset(&net, 0, sizeof(net));
}

void test_plugin_update_runs_on_one_connection(void) {
    ready(4, 5000);
    items[1].state = PLUGIN_UPDATE_ASKS_MORE;
    TEST_ASSERT_EQUAL(3, plugin_update_run(&env, items, count));
    TEST_ASSERT_EQUAL_STRING("p0.json p2.json p3.json ", net.asked);
    TEST_ASSERT_EQUAL(1, net.connects);
    TEST_ASSERT_EQUAL(1, net.cleanups);
    for (size_t i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL(i == 1 ? PLUGIN_UPDATE_ASKS_MORE : PLUGIN_UPDATE_PLACED, items[i].state);
        TEST_ASSERT_TRUE(holds(i, i == 1 ? OLD : files[i]));
    }
    TEST_ASSERT_EQUAL(3 * 4, progress_calls); // the begin and three parts of each
    TEST_ASSERT_NULL(plugin_install_last());
    clean();

    // The server closes the connection between two files: a new one, nothing lost.
    ready(3, 100);
    net.drop_idle = true;
    TEST_ASSERT_EQUAL(3, plugin_update_run(&env, items, count));
    TEST_ASSERT_EQUAL(3, net.connects);
    clean();
}

void test_plugin_update_wrong_files_are_passed_over(void) {
    ready(4, 3000);
    // p0: one byte changed; p1: gone; p2: the right checksum on another version; p3: good.
    char text[9000];
    strcpy(text, files[0]);
    text[2500] ^= 1;
    serve("p0.json", 200, text);
    serve("p1.json", 404, "not found");
    snprintf(text, sizeof(text), "{\"name\":\"p2\",\"version\":\"6.6.6\"}");
    serve("p2.json", 200, text);
    items[2].size = strlen(text);
    items[2].crc32 = transfer_crc32(0, (const uint8_t*)text, strlen(text));
    TEST_ASSERT_EQUAL(1, plugin_update_run(&env, items, count));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, items[0].error);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_REFUSED, items[1].error);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, items[2].error);
    for (size_t i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL(PLUGIN_UPDATE_FAILED, items[i].state);
        TEST_ASSERT_TRUE(holds(i, OLD));
    }
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_PLACED, items[3].state);
    TEST_ASSERT_TRUE(holds(3, files[3]));
    clean();
}

void test_plugin_update_the_files_own_permissions_decide(void) {
    static const char* const asks[] = {
        "[\"ui:notify\",\"syscfg:read\"]", "[\"ui:notify\"],\"Permissions\":[\"syscfg:read\"]", "\"all\"", "[7]",
        "[\"ui:notify\"],\"permissions\\u0000z\":[\"syscfg:read\"]",
    };
    for (size_t i = 0; i < sizeof(asks) / sizeof(asks[0]); i++) {
        begin(1);
        char list[2000] = "eom-plugins 1\n";
        offer(0, "1.1.0", asks[i], NOTIFY, "2.1.0", "", 10, list);
        TEST_ASSERT_EQUAL(PLUGIN_UPDATE_OK, check_list(ended(list, 1)));
        TEST_ASSERT_EQUAL(PLUGIN_UPDATE_READY, items[0].state);
        TEST_ASSERT_EQUAL_MESSAGE(0, plugin_update_run(&env, items, count), asks[i]);
        // Twice in the file, or a name with a NUL: not taken at all. Else: named, as if the list had said it.
        TEST_ASSERT_EQUAL_MESSAGE(i == 1 || i == 4 ? PLUGIN_UPDATE_FAILED : PLUGIN_UPDATE_ASKS_MORE, items[0].state, asks[i]);
        TEST_ASSERT_EQUAL_STRING(i == 0 ? "syscfg:read" : i == 1 || i == 4 ? "" : "?", items[0].detail);
        TEST_ASSERT_TRUE(holds(0, OLD));
        clean();
    }
}

void test_plugin_update_the_files_own_warning_decides(void) {
    // The list tells of no warning; the installed version had 11111111.
    static const struct { const char* member; plugin_update_state_t want; } c[] = {
        { "\"22222222\"", PLUGIN_UPDATE_NEW_WARNING },
        { "\"11111111\"", PLUGIN_UPDATE_PLACED },
        { "\"\"", PLUGIN_UPDATE_PLACED },
        // There, but not to be told: new.
        { "\"222222222\"", PLUGIN_UPDATE_NEW_WARNING },
        { "7", PLUGIN_UPDATE_NEW_WARNING },
        { "\"\\u0031\"", PLUGIN_UPDATE_NEW_WARNING },
        // Twice, however it is written: no such file.
        { "\"11111111\",\"WARNING\\u005fID\":\"22222222\"", PLUGIN_UPDATE_FAILED },
    };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        begin(1);
        items[0].warning_id = "11111111";
        char list[2000] = "eom-plugins 1\n", permissions[200];
        snprintf(permissions, sizeof(permissions), NOTIFY ",\"warning_id\":%s", c[i].member);
        offer(0, "1.1.0", permissions, NOTIFY, "2.1.0", "", 10, list);
        TEST_ASSERT_EQUAL(PLUGIN_UPDATE_OK, check_list(ended(list, 1)));
        TEST_ASSERT_EQUAL(PLUGIN_UPDATE_READY, items[0].state);
        plugin_update_run(&env, items, count);
        TEST_ASSERT_EQUAL_MESSAGE(c[i].want, items[0].state, c[i].member);
        TEST_ASSERT_TRUE(holds(0, c[i].want == PLUGIN_UPDATE_PLACED ? files[0] : OLD));
        clean();
    }
}

void test_plugin_update_stops_when_the_connection_goes(void) {
    // It breaks in the middle of the second file.
    ready(4, 5000);
    net.break_after = 3000;
    serve("p0.json", 200, "{}"); // short enough to come whole, and wrong: passed over
    TEST_ASSERT_EQUAL(0, plugin_update_run(&env, items, count));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_FAILED, items[0].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_FAILED, items[1].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NO_ANSWER, items[1].error);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NOT_TRIED, items[2].state);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NOT_TRIED, items[3].state);
    TEST_ASSERT_EQUAL_STRING("p0.json p1.json ", net.asked);
    for (size_t i = 0; i < 4; i++) TEST_ASSERT_TRUE(holds(i, OLD));
    clean();

    // More than the list said, without an end: given up at the first byte too many.
    ready(2, 100);
    net.endless = "p0.json";
    TEST_ASSERT_EQUAL(1, plugin_update_run(&env, items, count));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_BROKEN, items[0].error);
    TEST_ASSERT_TRUE(now_us < 10 * 1000000);
    clean();
}

void test_plugin_update_without_the_card(void) {
    ready(2, 100);
    // The file's folder is gone: nothing can be written, and nothing more is tried.
    items[0].path = "/nowhere/at/all/p0.json";
    TEST_ASSERT_EQUAL(0, plugin_update_run(&env, items, count));
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_CARD, items[0].error);
    TEST_ASSERT_EQUAL(PLUGIN_UPDATE_NOT_TRIED, items[1].state);
    TEST_ASSERT_EQUAL_STRING("", net.asked);
    clean();
}
