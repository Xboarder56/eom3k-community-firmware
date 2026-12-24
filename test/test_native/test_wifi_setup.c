/**
 * WiFi Setup: the rules (src/util/wifi_setup_core.c) and the meeting point of its two
 * tasks (src/system/wifi_setup.c), both as they are built for the device, against a pretended
 * device. The pretended device can do what a real one does at a bad moment: a scan that reports
 * late, twice or never, an access point that cannot open or goes away, a phone that drops and
 * comes back, a station that joins after the attempt was given up.
 */
#include "../../src/util/wifi_setup_core.c"
// The file's own "wipe" and "end" would meet the core's.
#define wipe glue_wipe
#define ready glue_ready
#define publish glue_publish
#include "../../src/system/wifi_setup.c"
#undef wipe
#undef ready
#undef publish

#include "util/wifi_join.h"
#include <stdio.h>
#include <unity.h>

_Static_assert(
    (int)WS_FAIL_NONE == (int)WIFI_JOIN_NO_FAILURE, "the failures are the driver's, by number"
);
_Static_assert((int)WS_FAIL_OTHER == (int)WIFI_JOIN_FAILED, "");
_Static_assert((int)WS_FAIL_NOT_FOUND == (int)WIFI_JOIN_NOT_FOUND, "");
_Static_assert((int)WS_FAIL_SECURITY == (int)WIFI_JOIN_SECURITY, "");
_Static_assert((int)WS_FAIL_NEEDS_PASSWORD == (int)WIFI_JOIN_NEEDS_PASSWORD, "");
_Static_assert((int)WS_FAIL_WRONG_PASSWORD == (int)WIFI_JOIN_WRONG_PASSWORD, "");
_Static_assert(WS_SSID_MAX == 32 && WS_KEY_MAX == 64, "as the settings keep them");

/* ---- the pretended device ---- */

static struct {
    uint32_t now;
    ws_device_t dev;
    bool bt_stop_ok;
    int bt_stops, bt_stopped, bt_restores;
    bool bt_restored_joined;
    ws_bt_t bt_after;
    uint8_t random_next;
    char network[40]; // the network in the settings
    bool offer_spent;
    int offer_spends;

    bool scan_ok;
    int scans;
    bool scan_reported;
    bool scan_lost;       // its result cannot be had
    bool scan_untold;     // it ended without a word on how
    uint32_t scan_status; // the word it ended with: 0 for success, as the driver's event
    ws_seen_t air[80]; // the access points a scan hears, strongest first as the driver gives them
    unsigned air_count;
    int scan_takes, scan_dones;

    bool ap_ok, ap_up;
    int ap_opens, ap_closes;
    char ap_ssid[40], ap_pass[40];
    uint8_t ap_channel;
    unsigned phones;
    bool serve_ok, serving;
    int serve_starts, serve_stops;

    int idles, tries, drops, saves, keeps, restores;
    bool try_ok;
    bool sta_up;
    uint8_t sta_failure;
    char tried_ssid[40], tried_key[80];
    char saved_ssid[40], saved_key[80];
    char calls[400]; // in the order they were made
} hw;

static void called(const char* name) {
    size_t n = strlen(hw.calls);
    snprintf(hw.calls + n, sizeof(hw.calls) - n, "%s ", name);
}

static uint32_t f_now(void) {
    return hw.now;
}
static void f_device(ws_device_t* d) {
    *d = hw.dev;
}
static bool f_bt_stop(void) {
    called("bt_stop");
    hw.bt_stops++;
    if (hw.bt_stop_ok) {
        hw.dev.bt_running = false;
        hw.bt_stopped++;
    }
    return hw.bt_stop_ok;
}
static ws_bt_t f_bt_restore(bool joined) {
    called("bt_restore");
    hw.bt_restores++;
    hw.bt_restored_joined = joined;
    if (hw.bt_after == WS_BT_SAME) hw.dev.bt_running = true;
    return hw.bt_after;
}
static void f_saved(char ssid[WS_SSID_MAX + 1]) {
    snprintf(ssid, WS_SSID_MAX + 1, "%s", hw.network);
}
static bool f_offer_spent(void) {
    return hw.offer_spent;
}
static void f_offer_spend(void) {
    hw.offer_spent = true;
    hw.offer_spends++;
}
static void f_random(uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; i++)
        out[i] = hw.random_next += 37;
}
static bool f_scan_start(void) {
    called("scan");
    hw.scans++;
    return hw.scan_ok;
}
static ws_take_t f_scan_take(uint16_t* count, bool* all) {
    if (!hw.scan_reported) return WS_TAKE_NOT_YET;
    hw.scan_reported = false;
    if (hw.scan_lost) return WS_TAKE_LOST;
    // As the device: a scan that did not end well is no result, whatever the driver holds.
    if (!ws_scan_ended_well(!hw.scan_untold, hw.scan_status)) return WS_TAKE_LOST;
    hw.scan_takes++;
    // As the device: the strongest WS_SCAN_MAX of what was heard, and whether that was all.
    *count = (uint16_t)(hw.air_count < WS_SCAN_MAX ? hw.air_count : WS_SCAN_MAX);
    *all = hw.air_count <= WS_SCAN_MAX;
    return WS_TAKE_READY;
}
static void f_scan_read(uint16_t i, ws_seen_t* out) {
    TEST_ASSERT_EQUAL(hw.scan_dones + 1, hw.scan_takes); // only between a take and its done
    if (i < hw.air_count) *out = hw.air[i];
}
static void f_scan_done(void) {
    hw.scan_dones++;
}
// One more access point in the air.
static void air(const char* name, int rssi, ws_sec_t sec, uint8_t channel) {
    TEST_ASSERT_TRUE(hw.air_count < sizeof(hw.air) / sizeof(hw.air[0]));
    ws_seen_t* a = &hw.air[hw.air_count++];
    memset(a, 0, sizeof(*a));
    size_t n = strlen(name);
    memcpy(a->ssid, name, n < sizeof(a->ssid) ? n : sizeof(a->ssid));
    a->rssi = (int8_t)rssi;
    a->sec = (uint8_t)sec;
    a->channel = channel;
}
static bool f_ap_open(const char* ssid, const char* pass, uint8_t channel) {
    called("ap_open");
    hw.ap_opens++;
    snprintf(hw.ap_ssid, sizeof(hw.ap_ssid), "%s", ssid);
    snprintf(hw.ap_pass, sizeof(hw.ap_pass), "%s", pass);
    hw.ap_channel = channel;
    hw.ap_up = hw.ap_ok;
    return hw.ap_ok;
}
static void f_ap_close(void) {
    called("ap_close");
    hw.ap_closes++;
    hw.ap_up = false;
    hw.phones = 0;
}
static bool f_ap_up(void) {
    return hw.ap_up;
}
static unsigned f_phones(void) {
    return hw.phones;
}
static bool f_serve_start(void) {
    called("serve_start");
    hw.serve_starts++;
    hw.serving = hw.serve_ok;
    return hw.serve_ok;
}
static void f_serve_stop(void) {
    called("serve_stop");
    hw.serve_stops++;
    hw.serving = false;
}
static void f_sta_idle(void) {
    called("sta_idle");
    hw.idles++;
}
static bool f_sta_try(const char* ssid, const char* key) {
    called("sta_try");
    hw.tries++;
    snprintf(hw.tried_ssid, sizeof(hw.tried_ssid), "%s", ssid);
    snprintf(hw.tried_key, sizeof(hw.tried_key), "%s", key);
    return hw.try_ok;
}
static bool f_sta_up(char ip[WS_ADDRESS_SIZE], uint8_t* failure) {
    *failure = hw.sta_failure;
    if (!hw.sta_up) return false;
    snprintf(ip, 20, "192.168.1.20");
    return true;
}
static void f_sta_drop(void) {
    called("sta_drop");
    hw.drops++;
}
static void f_save(const char* ssid, const char* key) {
    called("save");
    hw.saves++;
    snprintf(hw.saved_ssid, sizeof(hw.saved_ssid), "%s", ssid);
    snprintf(hw.saved_key, sizeof(hw.saved_key), "%s", key);
}
static void f_sta_keep(void) {
    called("sta_keep");
    hw.keeps++;
}
static void f_sta_restore(void) {
    called("sta_restore");
    hw.restores++;
}

const ws_port_t WIFI_SETUP_PORT = {
    .now_ms = f_now,
    .device = f_device,
    .bt_stop = f_bt_stop,
    .bt_restore = f_bt_restore,
    .random = f_random,
    .saved = f_saved,
    .scan_start = f_scan_start,
    .scan_take = f_scan_take,
    .scan_read = f_scan_read,
    .scan_done = f_scan_done,
    .ap_open = f_ap_open,
    .ap_close = f_ap_close,
    .ap_up = f_ap_up,
    .phones = f_phones,
    .serve_start = f_serve_start,
    .serve_stop = f_serve_stop,
    .sta_idle = f_sta_idle,
    .sta_try = f_sta_try,
    .sta_up = f_sta_up,
    .sta_drop = f_sta_drop,
    .save = f_save,
    .sta_keep = f_sta_keep,
    .sta_restore = f_sta_restore,
    .offer_spent = f_offer_spent,
    .offer_spend = f_offer_spend,
};

static ws_t s;

// A device that is ready, two networks in the air, and the rules from their beginning.
static void fresh(void) {
    memset(&hw, 0, sizeof(hw));
    hw.now = 1000;
    hw.dev = (ws_device_t){
        .manual = true, .motor = 0, .card = true, .bt_running = false, .free_heap = 80 * 1024
    };
    hw.bt_stop_ok = hw.scan_ok = hw.ap_ok = hw.serve_ok = hw.try_ok = true;
    air("Home", -48, WS_SEC_PSK, 6);
    air("Cafe", -70, WS_SEC_OPEN, 11);
    ws_init(&s, &WIFI_SETUP_PORT);
}

static void after(uint32_t ms) {
    hw.now += ms;
    ws_tick(&s, hw.now);
}

// Up to the open network, with the scan's list.
static void opened(void) {
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
}

// Up to the page open on a phone.
static void choosing(void) {
    opened();
    hw.phones = 1;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PAGE, s.view.state);
    ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
}

static void joining(void) {
    choosing();
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
}

static void joined(void) {
    joining();
    hw.sta_up = true;
    after(2000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
}

// Nothing of the setup is left on the device: no network, no page, no attempt.
static void assert_all_closed(void) {
    TEST_ASSERT_FALSE(hw.ap_up);
    TEST_ASSERT_FALSE(hw.serving);
    TEST_ASSERT_EQUAL(hw.ap_opens, hw.ap_closes);
    TEST_ASSERT_EQUAL(hw.serve_starts, hw.serve_stops);
    TEST_ASSERT_EQUAL(1, hw.keeps + hw.restores); // the station is given back, one way or the other
    TEST_ASSERT_EQUAL(hw.bt_stopped, hw.bt_restores); // and Bluetooth, if it was taken
    TEST_ASSERT_EQUAL(hw.scan_takes, hw.scan_dones);
    TEST_ASSERT_EQUAL_STRING("", s.key);
    TEST_ASSERT_EQUAL_STRING("", s.view.ap_pass);
    TEST_ASSERT_EQUAL_STRING("", s.view.token);
}

/* ---- the good way ---- */

void test_wifi_setup_the_good_way(void) {
    fresh();
    hw.dev.bt_running = true;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    TEST_ASSERT_TRUE(s.view.bt_paused);
    // Bluetooth off first, the station idle, then the look for networks: no network of its own yet.
    TEST_ASSERT_EQUAL_STRING("bt_stop sta_idle scan ", hw.calls);

    hw.scan_reported = true;
    after(1500);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL_STRING(s.view.ap_ssid, hw.ap_ssid);
    TEST_ASSERT_EQUAL_STRING(s.view.ap_pass, hw.ap_pass);
    TEST_ASSERT_EQUAL(6, hw.ap_channel); // where the strongest network is
    TEST_ASSERT_TRUE(hw.serving);
    TEST_ASSERT_EQUAL(2, s.view.list.count);
    TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);

    hw.phones = 1;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PAGE, s.view.state);
    ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);

    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL_STRING("Home", hw.tried_ssid);
    TEST_ASSERT_EQUAL_STRING("correct horse", hw.tried_key);
    TEST_ASSERT_EQUAL(0, hw.saves);

    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    hw.sta_up = true;
    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    // Saved once it works, and the password is kept nowhere else.
    TEST_ASSERT_EQUAL(1, hw.saves);
    TEST_ASSERT_EQUAL_STRING("Home", hw.saved_ssid);
    TEST_ASSERT_EQUAL_STRING("correct horse", hw.saved_key);
    TEST_ASSERT_EQUAL_STRING("", s.key);
    TEST_ASSERT_EQUAL_STRING("192.168.1.20", s.view.ip);
    // The device's network is still there for the page to read the result.
    TEST_ASSERT_TRUE(hw.ap_up);
    TEST_ASSERT_EQUAL(0, hw.keeps);

    ws_request(&s, WS_REQ_READ, NULL, NULL, hw.now);
    after(WS_RESULT_READ_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    hw.calls[0] = '\0';
    after(1);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    // The page and the network go before the usual web server may start.
    TEST_ASSERT_EQUAL_STRING("serve_stop ap_close sta_keep ", hw.calls);
    TEST_ASSERT_EQUAL_STRING("192.168.1.20", s.view.ip); // for the last screen
    // Bluetooth comes back a moment later: the web server has its memory by then, and
    // Bluetooth's own check counts it.
    after(WS_BT_BACK_MS - 1);
    TEST_ASSERT_EQUAL(0, hw.bt_restores);
    TEST_ASSERT_TRUE(s.view.bt_paused);
    after(1);
    TEST_ASSERT_EQUAL_STRING("serve_stop ap_close sta_keep bt_restore ", hw.calls);
    TEST_ASSERT_TRUE(hw.bt_restored_joined);
    TEST_ASSERT_FALSE(s.view.bt_paused);
    TEST_ASSERT_EQUAL(WS_BT_SAME, s.view.bt_after);
    after(60000);
    TEST_ASSERT_EQUAL(1, hw.bt_restores); // once

    // The control page is opened over the home network: the last screen goes.
    ws_control_page(&s, hw.now);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_DONE, s.view.result);
    assert_all_closed();
    TEST_ASSERT_EQUAL(1, hw.keeps);
    TEST_ASSERT_EQUAL(0, hw.restores);
}

void test_wifi_setup_the_last_screen_goes_by_itself(void) {
    fresh();
    joined();
    after(WS_RESULT_WAIT_MS);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    after(WS_DONE_MS - 1);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_DONE, s.view.result);
    assert_all_closed();
}

/* ---- when it may begin ---- */

void test_wifi_setup_does_not_begin_during_a_session(void) {
    fresh();
    hw.dev.manual = false;
    TEST_ASSERT_EQUAL(WS_NO_SESSION, ws_begin(&s, hw.now));
    hw.dev.manual = true;
    hw.dev.motor = 1;
    TEST_ASSERT_EQUAL(WS_NO_SESSION, ws_begin(&s, hw.now));
    hw.dev.motor = 0;
    hw.dev.locked = true;
    TEST_ASSERT_EQUAL(WS_NO_LOCKED, ws_begin(&s, hw.now));
    hw.dev.locked = false;
    hw.dev.updating = true;
    TEST_ASSERT_EQUAL(WS_NO_UPDATE, ws_begin(&s, hw.now));
    hw.dev.updating = false;
    hw.dev.card = false;
    TEST_ASSERT_EQUAL(WS_NO_CARD, ws_begin(&s, hw.now));
    // Refused: nothing on the device was touched.
    TEST_ASSERT_EQUAL_STRING("", hw.calls);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
}

void test_wifi_setup_memory_counts_what_bluetooth_gives_back(void) {
    fresh();
    hw.dev.free_heap = WS_MIN_HEAP - 1;
    TEST_ASSERT_EQUAL(WS_NO_MEMORY, ws_begin(&s, hw.now));
    hw.dev.free_heap = WS_MIN_HEAP - WS_BT_HEAP;
    hw.dev.bt_running = true;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
}

void test_wifi_setup_remembers_the_least_free_memory(void) {
    fresh();
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    after(10);
    TEST_ASSERT_EQUAL(80, s.view.heap_low_kb);
    hw.dev.free_heap = 41 * 1024 + 700;
    after(10);
    TEST_ASSERT_EQUAL(41, s.view.heap_low_kb);
    hw.dev.free_heap = 60 * 1024;
    after(10);
    TEST_ASSERT_EQUAL(41, s.view.heap_low_kb); // it only falls
    hw.dev.free_heap = (size_t)200 * 1024 * 1024;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    ws_user_end(&s, hw.now);
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now)); // a new setup starts anew
    after(10);
    TEST_ASSERT_EQUAL(UINT16_MAX, s.view.heap_low_kb); // more than it can say: its most
}

void test_wifi_setup_bluetooth_that_stays_on_stops_it(void) {
    fresh();
    hw.dev.bt_running = true;
    hw.bt_stop_ok = false;
    TEST_ASSERT_EQUAL(WS_NO_BT_OFF, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL_STRING("bt_stop ", hw.calls); // and nothing after it
}

void test_wifi_setup_bluetooth_comes_back_by_the_settings(void) {
    // Was on, setup cancelled: asked back on, "not joined".
    fresh();
    hw.dev.bt_running = true;
    opened();
    ws_user_end(&s, hw.now);
    TEST_ASSERT_EQUAL(1, hw.bt_stops);
    TEST_ASSERT_EQUAL(1, hw.bt_restores);
    TEST_ASSERT_FALSE(hw.bt_restored_joined);
    TEST_ASSERT_EQUAL(WS_BT_SAME, s.view.bt_after);
    // Was off: never stopped, and nothing is started that did not run before.
    fresh();
    opened();
    ws_user_end(&s, hw.now);
    TEST_ASSERT_EQUAL(0, hw.bt_stops);
    TEST_ASSERT_EQUAL(0, hw.bt_restores);
    TEST_ASSERT_EQUAL(WS_BT_SAME, s.view.bt_after);
    // The same after a join: it was off (or did not fit at the start), and stays as it was.
    fresh();
    joined();
    after(WS_RESULT_WAIT_MS + WS_BT_BACK_MS + 100);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.bt_restores);
}

// What became of Bluetooth is for the screen to say: the device's side tells, the view carries it.
void test_wifi_setup_says_what_became_of_bluetooth(void) {
    // Joined, and the settings keep Bluetooth off beside Wi-Fi.
    fresh();
    hw.dev.bt_running = true;
    hw.bt_after = WS_BT_OFF_RULE;
    joined();
    ws_request(&s, WS_REQ_READ, NULL, NULL, hw.now);
    after(WS_RESULT_READ_MS);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    after(WS_BT_BACK_MS);
    TEST_ASSERT_EQUAL(WS_BT_OFF_RULE, s.view.bt_after);
    ws_user_end(&s, hw.now);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_BT_OFF_RULE, s.view.bt_after); // still there for the last message
    TEST_ASSERT_EQUAL(1, hw.bt_restores);

    // Joined, it should run again, and does not fit beside Wi-Fi and the web server.
    fresh();
    hw.dev.bt_running = true;
    hw.bt_after = WS_BT_NO_MEMORY;
    joined();
    // The last screen is left before Bluetooth's moment has come: it is given back at once,
    // so that leaving can say what became of it.
    ws_request(&s, WS_REQ_READ, NULL, NULL, hw.now);
    after(WS_RESULT_READ_MS);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.bt_restores);
    ws_user_end(&s, hw.now);
    TEST_ASSERT_EQUAL(1, hw.bt_restores);
    TEST_ASSERT_TRUE(hw.bt_restored_joined);
    TEST_ASSERT_EQUAL(WS_BT_NO_MEMORY, s.view.bt_after);
    TEST_ASSERT_FALSE(s.view.bt_paused);
    assert_all_closed();

    // BACK while "joined" is still on the screen: the same.
    fresh();
    hw.dev.bt_running = true;
    hw.bt_after = WS_BT_FAILED;
    joined();
    ws_user_end(&s, hw.now);
    TEST_ASSERT_EQUAL_STRING("sta_keep bt_restore ", hw.calls + strlen(hw.calls) - 20);
    TEST_ASSERT_TRUE(hw.bt_restored_joined);
    TEST_ASSERT_EQUAL(WS_BT_FAILED, s.view.bt_after);

    // Not joined and it does not start again: said too. The next setup starts clean.
    fresh();
    hw.dev.bt_running = true;
    hw.bt_after = WS_BT_NO_MEMORY;
    choosing();
    ws_user_end(&s, hw.now);
    TEST_ASSERT_FALSE(hw.bt_restored_joined);
    TEST_ASSERT_EQUAL(WS_BT_NO_MEMORY, s.view.bt_after);
    hw.bt_after = WS_BT_SAME;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL(WS_BT_SAME, s.view.bt_after);
    TEST_ASSERT_FALSE(s.view.bt_paused); // it did not run when this one began
}

void test_wifi_setup_begin_twice_is_once(void) {
    fresh();
    opened();
    char name[sizeof(s.view.ap_ssid)];
    memcpy(name, s.view.ap_ssid, sizeof(name));
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL_STRING(name, s.view.ap_ssid);
    TEST_ASSERT_EQUAL(1, hw.ap_opens);
    TEST_ASSERT_EQUAL(1, hw.scans);
}

void test_wifi_setup_begins_again_from_the_last_screen(void) {
    fresh();
    joined();
    after(WS_RESULT_WAIT_MS);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    TEST_ASSERT_EQUAL(2, hw.scans);
    TEST_ASSERT_EQUAL_STRING("", s.view.ip);
}

/* ---- the scan: late, twice, never ---- */

void test_wifi_setup_a_scan_that_never_reports_does_not_hold_it_up(void) {
    fresh();
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    after(WS_SCAN_WAIT_MS - 1);
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.ap_opens);
    after(1);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL(WS_AP_CHANNEL, hw.ap_channel);
    TEST_ASSERT_EQUAL(0, s.view.list.count);
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan); // the page says so, and offers to look again
    // It reports after all, much later: nothing is opened twice, and nobody asked for the list.
    hw.scan_reported = true;
    after(5000);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.ap_opens);
    TEST_ASSERT_EQUAL(0, s.view.list.count);
    TEST_ASSERT_EQUAL(0, hw.scan_takes);
}

void test_wifi_setup_a_scan_that_reports_twice_opens_one_network(void) {
    fresh();
    opened();
    hw.scan_reported = true;
    after(100);
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(1, hw.ap_opens);
    TEST_ASSERT_EQUAL(1, hw.serve_starts);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
}

// The saved network is out of reach and the station was in the middle of an attempt at it: the
// driver does not scan until it has let go.
void test_wifi_setup_asks_again_for_a_scan_that_cannot_start_yet(void) {
    fresh();
    hw.scan_ok = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    TEST_ASSERT_EQUAL_STRING("sta_idle scan ", hw.calls); // the station is told to stop first
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    TEST_ASSERT_EQUAL(WS_SCAN_RUNNING, s.view.scan); // "Looking for networks..."
    TEST_ASSERT_EQUAL(1, hw.scans);
    after(WS_SCAN_RETRY_MS - 1);
    TEST_ASSERT_EQUAL(1, hw.scans); // not on every pass of the main loop
    after(1);
    TEST_ASSERT_EQUAL(2, hw.scans);
    after(WS_SCAN_RETRY_MS);
    TEST_ASSERT_EQUAL(3, hw.scans);
    TEST_ASSERT_EQUAL(0, hw.ap_opens);
    hw.scan_ok = true; // the station has let go
    after(WS_SCAN_RETRY_MS);
    TEST_ASSERT_EQUAL(4, hw.scans);
    after(WS_SCAN_RETRY_MS);
    TEST_ASSERT_EQUAL(4, hw.scans); // it runs: not asked for again
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    // And the time a scan has to report counts from its start.
    after(WS_SCAN_WAIT_MS - WS_SCAN_RETRY_MS - 1);
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    hw.scan_reported = true;
    after(1);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);
    TEST_ASSERT_EQUAL(2, s.view.list.count);
    TEST_ASSERT_EQUAL(6, hw.ap_channel);
}

void test_wifi_setup_opens_without_a_scan_if_none_can_start(void) {
    fresh();
    hw.scan_ok = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    after(WS_SCAN_START_MS - 1);
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL(WS_AP_CHANNEL, hw.ap_channel);
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
    int asked = hw.scans;
    after(5000);
    TEST_ASSERT_EQUAL(asked, hw.scans); // no more by itself: the page may ask
    // BACK while it still asks: nothing is left asking.
    fresh();
    hw.scan_ok = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    after(WS_SCAN_RETRY_MS);
    ws_user_end(&s, hw.now);
    asked = hw.scans;
    after(5000);
    TEST_ASSERT_EQUAL(asked, hw.scans);
    TEST_ASSERT_EQUAL(0, hw.ap_opens);
    TEST_ASSERT_EQUAL(1, hw.restores);
}

void test_wifi_setup_look_again_keeps_the_old_list_until_the_new_one(void) {
    fresh();
    choosing();
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_SCAN_RUNNING, s.view.scan);
    TEST_ASSERT_EQUAL(2, s.view.list.count);
    TEST_ASSERT_EQUAL(2, hw.scans);
    // Asked again while it runs: one scan.
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(2, hw.scans);
    air("New", -30, WS_SEC_PSK, 1);
    hw.scan_reported = true;
    after(2000);
    TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);
    TEST_ASSERT_EQUAL(3, s.view.list.count);
    TEST_ASSERT_EQUAL_STRING("New", s.view.list.entry[0].ssid);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.ap_opens);
    // It never reports: the list stays, and the page stops waiting.
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    for (int i = 0; i < 8; i++) {
        ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
        after(1000);
    }
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
    TEST_ASSERT_EQUAL(3, s.view.list.count);
    // It cannot start: the same.
    hw.scan_ok = false;
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
    TEST_ASSERT_EQUAL(3, s.view.list.count);
    hw.scan_ok = true;
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_SCAN_RUNNING, s.view.scan);
}

void test_wifi_setup_a_join_waits_for_a_running_scan(void) {
    fresh();
    choosing();
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    after(1000);
    TEST_ASSERT_EQUAL(0, hw.tries); // the driver scans or joins
    hw.scan_reported = true;
    after(1000);
    TEST_ASSERT_EQUAL(1, hw.tries);
    // The attempt's time starts when the driver has it.
    hw.sta_failure = WS_FAIL_WRONG_PASSWORD;
    after(WS_FAILURE_SETTLE_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    // And a scan that never reports does not hold the join for ever.
    fresh();
    choosing();
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    after(WS_SCAN_WAIT_MS);
    TEST_ASSERT_EQUAL(1, hw.tries);
}

// An open network that uses the home network's name is not joined in its place.
void test_wifi_setup_no_join_without_a_password_where_the_scan_heard_one(void) {
    fresh();
    // In the air besides "Home" (password, -48, channel 6) and "Cafe" (open): an open network
    // called "Home" with the stronger signal, and one with old security.
    air("Home", -30, WS_SEC_OPEN, 1);
    air("Old", -75, WS_SEC_UNSUPPORTED, 3);
    choosing();
    TEST_ASSERT_EQUAL_STRING("Home", s.view.list.entry[0].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, s.view.list.entry[0].sec);
    TEST_ASSERT_EQUAL(-48, s.view.list.entry[0].rssi);
    TEST_ASSERT_EQUAL(6, hw.ap_channel); // the device's network opened on the real one's channel

    ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL_STRING("Home", s.view.ssid);
    TEST_ASSERT_EQUAL(0, hw.tries); // the driver never had it
    TEST_ASSERT_EQUAL(0, hw.saves);
    TEST_ASSERT_TRUE(hw.ap_up); // and the phone can go on
    // Old security and no password: not tried either.
    ws_request(&s, WS_REQ_JOIN, "Old", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_SECURITY, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);

    // A network that was heard without a password only is tried as before.
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.tries);
    TEST_ASSERT_EQUAL_STRING("Cafe", hw.tried_ssid);
    hw.sta_failure = WS_FAIL_NOT_FOUND;
    after(WS_FAILURE_SLOW_MS);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    // So is one that was not heard at all (a hidden network).
    ws_request(&s, WS_REQ_JOIN, "Basement", "", hw.now);
    TEST_ASSERT_EQUAL(2, hw.tries);
    after(WS_FAILURE_SLOW_MS);
    // And "Home" with its password: the driver then takes nothing below WPA2.
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(3, hw.tries);
    TEST_ASSERT_EQUAL_STRING("Home", hw.tried_ssid);
    TEST_ASSERT_EQUAL_STRING("correct horse", hw.tried_key);
}

void test_wifi_setup_no_join_without_a_password_for_a_protected_name_without_room_in_the_list(
    void
) {
    fresh();
    hw.air_count = 0;
    char name[8];
    for (int i = 0; i < WS_LIST_MAX; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        air(name, -40 - i, WS_SEC_PSK, 1);
    }
    // The home network is too far for the list; an open one of its name is close.
    air("Home", -90, WS_SEC_PSK, 6);
    air("Home", -20, WS_SEC_OPEN, 1);
    choosing();
    for (int i = 0; i < s.view.list.count; i++)
        TEST_ASSERT_TRUE(strcmp(s.view.list.entry[i].ssid, "Home") != 0);
    // Typed by hand, without a password.
    ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
}

void test_wifi_setup_a_join_that_waited_for_a_scan_is_checked_against_it(void) {
    fresh();
    choosing();
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now); // open, as far as the first look heard
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.tries);
    // The new look hears "Cafe" with a password too.
    air("Cafe", -80, WS_SEC_PSK, 3);
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
}

/* ---- the device's own network ---- */

void test_wifi_setup_a_network_that_cannot_open_ends_it(void) {
    fresh();
    hw.dev.bt_running = true;
    hw.ap_ok = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_ERROR, s.view.result);
    TEST_ASSERT_EQUAL(0, hw.serve_starts);
    TEST_ASSERT_EQUAL(1, hw.restores);
    TEST_ASSERT_EQUAL(1, hw.bt_restores);
    TEST_ASSERT_FALSE(hw.bt_restored_joined);
}

void test_wifi_setup_a_page_that_cannot_be_served_closes_the_network(void) {
    fresh();
    hw.serve_ok = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_ERROR, s.view.result);
    TEST_ASSERT_EQUAL(1, hw.ap_closes);
    TEST_ASSERT_FALSE(hw.ap_up);
    TEST_ASSERT_EQUAL(1, hw.restores);
}

void test_wifi_setup_a_network_that_goes_away_ends_it(void) {
    fresh();
    choosing();
    hw.ap_up = false;
    after(500);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_ERROR, s.view.result);
    TEST_ASSERT_EQUAL(0, hw.ap_closes); // it is closed already
    TEST_ASSERT_EQUAL(1, hw.serve_stops);
    TEST_ASSERT_EQUAL(1, hw.restores);
    // During an attempt: the attempt is given up too.
    fresh();
    joining();
    hw.ap_up = false;
    after(500);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.drops);
    TEST_ASSERT_EQUAL(0, hw.saves);
    // After the network was joined and saved: that stands.
    fresh();
    joined();
    hw.ap_up = false;
    after(500);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.keeps);
    TEST_ASSERT_EQUAL(0, hw.restores);
}

/* ---- phones ---- */

void test_wifi_setup_ends_when_nobody_comes(void) {
    fresh();
    opened();
    after(WS_IDLE_MS - 1);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_TIMEOUT, s.view.result);
    assert_all_closed();
    TEST_ASSERT_EQUAL(1, hw.restores);
}

void test_wifi_setup_ends_when_a_phone_joins_and_opens_nothing(void) {
    fresh();
    opened();
    after(60000);
    hw.phones = 1;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PAGE, s.view.state);
    after(WS_IDLE_MS - 1);
    TEST_ASSERT_EQUAL(WS_WAIT_PAGE, s.view.state); // the time counts from the phone's coming
    after(1);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_TIMEOUT, s.view.result);
}

void test_wifi_setup_an_open_page_keeps_it_open_but_not_for_ever(void) {
    fresh();
    choosing();
    uint32_t began = s.begun;
    while (s.view.state == WS_CHOOSE) {
        ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now); // the page asks every second
        after(1000);
    }
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_TIMEOUT, s.view.result);
    TEST_ASSERT_UINT32_WITHIN(1000, WS_TOTAL_MS, hw.now - began);
    assert_all_closed();
}

void test_wifi_setup_a_phone_that_leaves_before_choosing_gets_the_code_again(void) {
    fresh();
    choosing();
    hw.phones = 0;
    after(WS_PAGE_ALIVE_MS - 1);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state); // its page asked a moment ago
    after(1);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL(0, s.view.phones);
    hw.phones = 1;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PAGE, s.view.state);
}

void test_wifi_setup_a_page_that_asks_is_a_phone_whatever_the_driver_counts(void) {
    // The driver's count is behind, or its event never came.
    fresh();
    opened();
    TEST_ASSERT_EQUAL(0, hw.phones);
    for (int i = 0; i < 20; i++) {
        ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
        after(1000);
        TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
        TEST_ASSERT_EQUAL(1, s.view.phones);
    }
    // And the same after it worked: the network stays until the page has read it.
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    hw.sta_up = true;
    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
    after(WS_NOBODY_MS);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    ws_request(&s, WS_REQ_READ, NULL, NULL, hw.now);
    after(WS_RESULT_READ_MS);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
}

void test_wifi_setup_a_second_phone_sees_the_same(void) {
    fresh();
    choosing();
    hw.phones = 2;
    after(100);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
    TEST_ASSERT_EQUAL(2, s.view.phones);
    // One of them leaves: nothing changes for the other.
    hw.phones = 1;
    after(100);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
}

/* ---- the attempt ---- */

void test_wifi_setup_a_wrong_password_is_tried_again_without_a_new_start(void) {
    fresh();
    joining();
    // The driver's first reason is not believed at once: it tries a few times.
    hw.sta_failure = WS_FAIL_WRONG_PASSWORD;
    after(WS_FAILURE_SETTLE_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_WRONG_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL_STRING("Home", s.view.ssid); // the page goes straight back to its password
    TEST_ASSERT_EQUAL(1, hw.drops);
    TEST_ASSERT_EQUAL(0, hw.saves);
    TEST_ASSERT_EQUAL_STRING("", s.key);
    TEST_ASSERT_TRUE(hw.ap_up);     // the phone is still on the device's network
    TEST_ASSERT_EQUAL(1, hw.scans); // no new scan

    hw.sta_failure = WS_FAIL_NONE;
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse!", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NONE, s.view.failure);
    TEST_ASSERT_EQUAL_STRING("correct horse!", hw.tried_key);
    hw.sta_up = true;
    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    TEST_ASSERT_EQUAL_STRING("correct horse!", hw.saved_key);
}

void test_wifi_setup_an_attempt_without_an_answer_is_given_up(void) {
    fresh();
    joining();
    after(WS_JOIN_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_OTHER, s.view.failure);
    TEST_ASSERT_EQUAL(1, hw.drops);
    // The station comes up after all, too late: nothing is saved, nothing changes.
    hw.sta_up = true;
    after(5000);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.saves);
    TEST_ASSERT_EQUAL(0, hw.keeps);
}

void test_wifi_setup_an_attempt_the_driver_refuses_fails_at_once(void) {
    fresh();
    choosing();
    hw.try_ok = false;
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_OTHER, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.drops); // nothing to give up
    TEST_ASSERT_EQUAL_STRING("", s.key);
}

void test_wifi_setup_a_failure_gives_as_long_to_try_again_as_to_come(void) {
    fresh();
    joining();
    after(WS_JOIN_MS);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    hw.phones = 0; // the phone dropped when the device changed channel
    after(WS_IDLE_MS - 1);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state); // the reason stays on the screen
    after(1);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_TIMEOUT, s.view.result);
    TEST_ASSERT_EQUAL(1, hw.restores); // back to the network it had
}

void test_wifi_setup_join_asked_twice_is_tried_once(void) {
    fresh();
    joining();
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    TEST_ASSERT_EQUAL(1, hw.tries);
    TEST_ASSERT_EQUAL_STRING("Home", s.view.ssid);
    hw.sta_up = true;
    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.tries);
    TEST_ASSERT_EQUAL(1, hw.scans);
    TEST_ASSERT_EQUAL_STRING("Home", s.view.ssid);
}

void test_wifi_setup_what_is_not_a_name_or_password_never_reaches_the_driver(void) {
    fresh();
    choosing();
    ws_request(&s, WS_REQ_JOIN, "", "correct horse", hw.now);
    ws_request(&s, WS_REQ_JOIN, "Home", "short", hw.now);
    ws_request(&s, WS_REQ_JOIN, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_JOIN, "0123456789012345678901234567890123", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.tries);
    TEST_ASSERT_EQUAL_STRING("", s.key);
    // An open network has no password.
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL_STRING("", hw.tried_key);
}

void test_wifi_setup_requests_are_nothing_while_it_is_off(void) {
    fresh();
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_END, NULL, NULL, hw.now);
    ws_tick(&s, hw.now);
    ws_user_end(&s, hw.now);
    ws_control_page(&s, hw.now);
    TEST_ASSERT_EQUAL_STRING("", hw.calls);
    // Nor while it looks for networks, before its own network is open.
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_STARTING, s.view.state);
    TEST_ASSERT_EQUAL(0, hw.tries);
}

/* ---- after it worked: the page's last state ---- */

void test_wifi_setup_the_phone_dropped_and_the_network_closes_soon(void) {
    fresh();
    joining();
    hw.phones = 0; // the device moved to the home network's channel
    after(WS_PAGE_ALIVE_MS);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state); // the attempt goes on without it
    TEST_ASSERT_EQUAL(0, s.view.phones);
    hw.sta_up = true;
    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    after(WS_NOBODY_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state); // nobody to wait for: the screen has the result
    TEST_ASSERT_EQUAL(1, hw.saves);
}

void test_wifi_setup_the_phone_stayed_and_never_read_it(void) {
    fresh();
    joined();
    after(WS_RESULT_WAIT_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
}

void test_wifi_setup_the_phone_came_back_and_read_it(void) {
    fresh();
    joined();
    after(WS_PAGE_ALIVE_MS); // nothing from its page for a while
    hw.phones = 0;
    after(WS_NOBODY_MS - 500);
    hw.phones = 1; // back, on the new channel
    after(1000);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state); // the time without a phone starts anew
    after(1000);
    ws_request(&s, WS_REQ_READ, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_READ, NULL, NULL, hw.now + 500); // read again: the first time counts
    after(WS_RESULT_READ_MS - 1);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
}

/* ---- every ending closes the network ---- */

void test_wifi_setup_a_session_that_starts_ends_it_from_every_state(void) {
    for (int at = 0; at < 6; at++) {
        fresh();
        hw.dev.bt_running = at % 2 == 0;
        switch (at) {
        case 0: TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now)); break;
        case 1: opened(); break;
        case 2: choosing(); break;
        case 3: joining(); break;
        case 4:
            joining();
            after(WS_JOIN_MS);
            TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
            hw.drops = 0;
            break;
        default: joined(); break;
        }
        if (at == 5) {
            hw.dev.manual = false; // automatic mode
        } else {
            hw.dev.motor = 40;
        }
        after(30);
        TEST_ASSERT_EQUAL_MESSAGE(WS_OFF, s.view.state, "off");
        TEST_ASSERT_EQUAL(at == 5 ? WS_RESULT_DONE : WS_RESULT_SESSION, s.view.result);
        TEST_ASSERT_EQUAL(at == 3 ? 1 : 0, hw.drops);
        assert_all_closed();
        TEST_ASSERT_EQUAL(at == 5 ? 1 : 0, hw.keeps);
        // And it stays off: a late report opens nothing.
        hw.scan_reported = true;
        hw.sta_up = true;
        int opens = hw.ap_opens;
        after(1000);
        TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
        TEST_ASSERT_EQUAL(opens, hw.ap_opens);
        TEST_ASSERT_EQUAL(at == 5 ? 1 : 0, hw.saves);
    }
}

void test_wifi_setup_back_on_the_device_ends_it_from_every_state(void) {
    for (int at = 0; at < 7; at++) {
        fresh();
        switch (at) {
        case 0: TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now)); break;
        case 1: opened(); break;
        case 2: choosing(); break;
        case 3: joining(); break;
        case 4:
            joining();
            after(WS_JOIN_MS);
            hw.drops = 0;
            break;
        case 5: joined(); break;
        default:
            joined();
            after(WS_RESULT_WAIT_MS);
            TEST_ASSERT_EQUAL(WS_DONE, s.view.state);
            break;
        }
        ws_user_end(&s, hw.now);
        TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
        TEST_ASSERT_EQUAL(at >= 5 ? WS_RESULT_DONE : WS_RESULT_ENDED, s.view.result);
        TEST_ASSERT_EQUAL(at == 3 ? 1 : 0, hw.drops);
        assert_all_closed();
    }
}

void test_wifi_setup_cancel_on_the_page_ends_it(void) {
    fresh();
    choosing();
    ws_request(&s, WS_REQ_END, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_ENDED, s.view.result);
    assert_all_closed();
    // During an attempt as well.
    fresh();
    joining();
    ws_request(&s, WS_REQ_END, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.drops);
    TEST_ASSERT_EQUAL(0, hw.saves);
}

void test_wifi_setup_the_clock_may_wrap(void) {
    fresh();
    hw.now = UINT32_MAX - 2000;
    opened();
    after(WS_IDLE_MS - 1);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    after(1);
    TEST_ASSERT_EQUAL(WS_OFF, s.view.state);
    TEST_ASSERT_EQUAL(WS_RESULT_TIMEOUT, s.view.result);
}

/* ---- name, password, QR text ---- */

void test_wifi_setup_each_setup_has_its_own_name_and_password(void) {
    fresh();
    opened();
    ws_view_t first = s.view;
    TEST_ASSERT_EQUAL(8, strlen(first.ap_ssid));
    TEST_ASSERT_EQUAL_STRING_LEN("EOM-", first.ap_ssid, 4);
    TEST_ASSERT_EQUAL(14, strlen(first.ap_pass));
    for (int i = 0; i < 14; i++) {
        char c = first.ap_pass[i];
        if (i == 4 || i == 9) {
            TEST_ASSERT_EQUAL('-', c);
        } else {
            // Letters that are told apart on the screen: no i, l or o, no digits.
            TEST_ASSERT_TRUE(c >= 'a' && c <= 'z' && c != 'i' && c != 'l' && c != 'o');
        }
    }
    for (int i = 4; i < 8; i++) {
        char c = first.ap_ssid[i];
        TEST_ASSERT_TRUE(
            ((c >= 'A' && c <= 'Z') || (c >= '2' && c <= '9')) && c != 'I' && c != 'O'
        );
    }
    TEST_ASSERT_EQUAL(WS_TOKEN_LEN, strlen(first.token));

    char text[64];
    size_t n = ws_wifi_qr_text(&first, text, sizeof(text));
    char expected[64];
    snprintf(expected, sizeof(expected), "WIFI:T:WPA;S:%s;P:%s;;", first.ap_ssid, first.ap_pass);
    TEST_ASSERT_EQUAL_STRING(expected, text);
    TEST_ASSERT_EQUAL(40, n); // 42 is what the screen's QR code holds
    TEST_ASSERT_EQUAL(0, ws_wifi_qr_text(&first, text, 40));

    ws_user_end(&s, hw.now);
    opened();
    TEST_ASSERT_TRUE(strcmp(first.ap_ssid, s.view.ap_ssid) != 0);
    TEST_ASSERT_TRUE(strcmp(first.ap_pass, s.view.ap_pass) != 0);
    TEST_ASSERT_TRUE(strcmp(first.token, s.view.token) != 0);
}

static uint8_t stuck_value;
static void stuck_random(uint8_t* out, size_t n) {
    memset(out, stuck_value, n);
}

void test_wifi_setup_random_bytes_that_are_stuck_still_end(void) {
    ws_view_t v;
    memset(&v, 0, sizeof(v));
    stuck_value = 255; // refused for every letter: after some tries it is taken all the same
    ws_make_credentials(stuck_random, &v);
    TEST_ASSERT_EQUAL(14, strlen(v.ap_pass));
    TEST_ASSERT_EQUAL(8, strlen(v.ap_ssid));
}

void test_wifi_setup_address_as_qr_text(void) {
    char text[32];
    TEST_ASSERT_EQUAL(19, ws_url_qr_text("192.168.1.20", text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.20", text);
    TEST_ASSERT_EQUAL(22, ws_url_qr_text("192.168.100.200", text, sizeof(text))); // the longest
    TEST_ASSERT_EQUAL(0, ws_url_qr_text("", text, sizeof(text)));
    TEST_ASSERT_EQUAL(0, ws_url_qr_text(NULL, text, sizeof(text)));
    TEST_ASSERT_EQUAL(0, ws_url_qr_text("192.168.1.20", text, 10));
    TEST_ASSERT_EQUAL(25, ws_url_qr_text("https://192.168.1.20:8443", text, sizeof(text)));
    TEST_ASSERT_EQUAL_STRING("https://192.168.1.20:8443", text);
}

// The web server's port and Use SSL are settings: the last screen must open what is really there.
void test_wifi_setup_the_control_pages_address(void) {
    char a[WS_ADDRESS_SIZE];
    ws_page_address(a, sizeof(a), "192.168.1.20", false, 80);
    TEST_ASSERT_EQUAL_STRING("192.168.1.20", a);
    ws_page_address(a, sizeof(a), "192.168.1.20", false, 8080);
    TEST_ASSERT_EQUAL_STRING("192.168.1.20:8080", a);
    ws_page_address(a, sizeof(a), "192.168.1.20", true, 443);
    TEST_ASSERT_EQUAL_STRING("https://192.168.1.20", a);
    ws_page_address(a, sizeof(a), "192.168.1.20", false, 443);
    TEST_ASSERT_EQUAL_STRING("192.168.1.20:443", a);
    ws_page_address(a, sizeof(a), "255.255.255.255", true, 65535);
    TEST_ASSERT_EQUAL_STRING("https://255.255.255.255:65535", a); // the longest fits
}

// Not found, or no reason: the driver's next look for the network may still do it.
void test_wifi_setup_not_found_is_believed_later_than_a_wrong_password(void) {
    static const uint8_t slow[] = { WS_FAIL_NOT_FOUND, WS_FAIL_OTHER };
    for (size_t i = 0; i < sizeof(slow); i++) {
        fresh();
        joining();
        hw.sta_failure = slow[i];
        after(WS_FAILURE_SLOW_MS - 1);
        TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
        after(1);
        TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
        TEST_ASSERT_EQUAL(slow[i], s.view.failure);
    }
    fresh();
    joining();
    hw.sta_failure = WS_FAIL_NOT_FOUND;
    after(WS_FAILURE_SETTLE_MS + 1000);
    hw.sta_up = true; // the second try
    after(500);
    TEST_ASSERT_EQUAL(WS_JOINED, s.view.state);
}

/* ---- what a name and a password may be; the list ---- */

void test_wifi_setup_input_is_checked(void) {
    TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input("Home", "12345678"));
    TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input("Home", ""));
    TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input("Caf\xc3\xa9 \xf0\x9f\x8f\xa0", "12345678"));
    TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input("01234567890123456789012345678901", "12345678"));
    TEST_ASSERT_EQUAL(WS_BAD_NAME, ws_check_input("012345678901234567890123456789012", "12345678"));
    TEST_ASSERT_EQUAL(WS_BAD_NAME, ws_check_input("", "12345678"));
    TEST_ASSERT_EQUAL(WS_BAD_NAME, ws_check_input(NULL, "12345678"));
    TEST_ASSERT_EQUAL(WS_BAD_NAME, ws_check_input("Caf\xc3", "12345678"));
    TEST_ASSERT_EQUAL(WS_BAD_NAME, ws_check_input("\xc0\xaf", "12345678")); // overlong
    TEST_ASSERT_EQUAL(WS_BAD_KEY, ws_check_input("Home", "1234567"));
    TEST_ASSERT_EQUAL(WS_BAD_KEY, ws_check_input("Home", "1234567\xc3\xa9"));
    char key[70];
    memset(key, 'a', sizeof(key));
    key[63] = '\0';
    TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input("Home", key));
    key[63] = 'a';
    key[64] = '\0';
    TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input("Home", key)); // 64 hex digits
    key[10] = 'g';
    TEST_ASSERT_EQUAL(WS_BAD_KEY, ws_check_input("Home", key));
    key[64] = 'a';
    key[65] = '\0';
    TEST_ASSERT_EQUAL(WS_BAD_KEY, ws_check_input("Home", key));
}

void test_wifi_setup_list_is_strongest_first_and_one_per_name(void) {
    ws_list_t list;
    ws_list_clear(&list);
    TEST_ASSERT_TRUE(ws_list_add(&list, (const uint8_t*)"Far", 3, -80, WS_SEC_PSK, 1));
    TEST_ASSERT_TRUE(ws_list_add(&list, (const uint8_t*)"Near", 4, -40, WS_SEC_PSK, 13));
    TEST_ASSERT_TRUE(ws_list_add(&list, (const uint8_t*)"Mid", 3, -60, WS_SEC_OPEN, 6));
    // A second access point of the same network: the stronger one counts, with its channel.
    TEST_ASSERT_FALSE(ws_list_add(&list, (const uint8_t*)"Mid", 3, -75, WS_SEC_OPEN, 1));
    TEST_ASSERT_TRUE(ws_list_add(&list, (const uint8_t*)"Far", 3, -50, WS_SEC_PSK, 11));
    // Hidden, and not UTF-8: left out, but heard.
    TEST_ASSERT_FALSE(ws_list_add(&list, (const uint8_t*)"", 0, -30, WS_SEC_PSK, 1));
    TEST_ASSERT_FALSE(ws_list_add(&list, (const uint8_t*)"\0\0\0\0", 4, -30, WS_SEC_PSK, 1));
    TEST_ASSERT_FALSE(ws_list_add(&list, (const uint8_t*)"\xff\xfe", 2, -30, WS_SEC_PSK, 1));
    TEST_ASSERT_EQUAL(3, list.count);
    TEST_ASSERT_EQUAL(8, list.seen);
    TEST_ASSERT_EQUAL_STRING("Near", list.entry[0].ssid);
    TEST_ASSERT_EQUAL_STRING("Far", list.entry[1].ssid);
    TEST_ASSERT_EQUAL(11, list.entry[1].channel);
    TEST_ASSERT_EQUAL_STRING("Mid", list.entry[2].ssid);
    // The strongest is on 13, where an access point may not send everywhere: channel 1 instead.
    TEST_ASSERT_EQUAL(WS_AP_CHANNEL, ws_pick_channel(&list));
    list.entry[0].channel = 11;
    TEST_ASSERT_EQUAL(11, ws_pick_channel(&list));
    list.entry[0].channel = 0;
    TEST_ASSERT_EQUAL(WS_AP_CHANNEL, ws_pick_channel(&list));

    // A name of 32 bytes has no terminator in the driver's field.
    ws_list_clear(&list);
    const uint8_t full[32] = "0123456789012345678901234567890";
    uint8_t field[32];
    memcpy(field, full, 32);
    field[31] = 'X';
    TEST_ASSERT_TRUE(ws_list_add(&list, field, 32, -40, WS_SEC_PSK, 1));
    TEST_ASSERT_EQUAL(32, strlen(list.entry[0].ssid));
}

static bool add(ws_list_t* list, const char* name, int rssi, ws_sec_t sec, uint8_t channel) {
    return ws_list_add(list, (const uint8_t*)name, strlen(name), (int8_t)rssi, sec, channel);
}

static const ws_net_t* listed(const ws_list_t* list, const char* name) {
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->entry[i].ssid, name) == 0) return &list->entry[i];
    }
    return NULL;
}

static void assert_strongest_first(const ws_list_t* list) {
    for (size_t i = 1; i < list->count; i++)
        TEST_ASSERT_TRUE(list->entry[i - 1].rssi >= list->entry[i].rssi);
}

void test_wifi_setup_list_an_open_twin_never_stands_for_a_protected_network(void) {
    ws_list_t list;
    // The home network first, then an open network of its name with the stronger signal.
    ws_list_clear(&list);
    TEST_ASSERT_TRUE(add(&list, "Home", -60, WS_SEC_PSK, 6));
    TEST_ASSERT_TRUE(add(&list, "Other", -50, WS_SEC_PSK, 3));
    TEST_ASSERT_FALSE(add(&list, "Home", -30, WS_SEC_OPEN, 1));
    TEST_ASSERT_EQUAL(2, list.count);
    TEST_ASSERT_EQUAL(3, list.seen);
    TEST_ASSERT_EQUAL_STRING("Home", list.entry[1].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, list.entry[1].sec);
    TEST_ASSERT_EQUAL(-60, list.entry[1].rssi);
    TEST_ASSERT_EQUAL(6, list.entry[1].channel);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&list, "Home"));
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, ws_list_heard(&list, "Nobody"));

    // The other order: the open one is heard first, and listed until the protected one is.
    ws_list_clear(&list);
    TEST_ASSERT_TRUE(add(&list, "Home", -30, WS_SEC_OPEN, 1));
    TEST_ASSERT_TRUE(add(&list, "Other", -50, WS_SEC_PSK, 3));
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, ws_list_heard(&list, "Home"));
    TEST_ASSERT_TRUE(add(&list, "Home", -60, WS_SEC_PSK, 6));
    TEST_ASSERT_EQUAL(2, list.count);
    // With the protected one's signal it is the weaker of the two now, and the channel the
    // device's network opens on is no longer the open one's.
    TEST_ASSERT_EQUAL_STRING("Other", list.entry[0].ssid);
    TEST_ASSERT_EQUAL_STRING("Home", list.entry[1].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, list.entry[1].sec);
    TEST_ASSERT_EQUAL(-60, list.entry[1].rssi);
    TEST_ASSERT_EQUAL(6, list.entry[1].channel);
    TEST_ASSERT_EQUAL(3, ws_pick_channel(&list));
    // Another open one, stronger still: no.
    TEST_ASSERT_FALSE(add(&list, "Home", -20, WS_SEC_OPEN, 11));
    TEST_ASSERT_EQUAL(WS_SEC_PSK, listed(&list, "Home")->sec);
    TEST_ASSERT_EQUAL(-60, listed(&list, "Home")->rssi);
    // Of the kind that stands, the stronger signal is still the one shown.
    TEST_ASSERT_TRUE(add(&list, "Home", -40, WS_SEC_PSK, 11));
    TEST_ASSERT_FALSE(add(&list, "Home", -45, WS_SEC_PSK, 6));
    TEST_ASSERT_EQUAL_STRING("Home", list.entry[0].ssid);
    TEST_ASSERT_EQUAL(-40, list.entry[0].rssi);
    TEST_ASSERT_EQUAL(11, list.entry[0].channel);

    // Between every two kinds, in both orders, with the stronger signal on the weaker kind: a
    // password the device can use, before security it does not join, before none.
    static const ws_sec_t kinds[3] = { WS_SEC_OPEN, WS_SEC_UNSUPPORTED, WS_SEC_PSK };
    for (int weak = 0; weak < 3; weak++) {
        for (int strong = weak + 1; strong < 3; strong++) {
            for (int weak_first = 0; weak_first < 2; weak_first++) {
                ws_list_clear(&list);
                if (weak_first) add(&list, "Twin", -30, kinds[weak], 1);
                add(&list, "Twin", -70, kinds[strong], 9);
                if (!weak_first) TEST_ASSERT_FALSE(add(&list, "Twin", -30, kinds[weak], 1));
                TEST_ASSERT_EQUAL(1, list.count);
                TEST_ASSERT_EQUAL(kinds[strong], list.entry[0].sec);
                TEST_ASSERT_EQUAL(-70, list.entry[0].rssi);
                TEST_ASSERT_EQUAL(9, list.entry[0].channel);
                TEST_ASSERT_EQUAL(kinds[strong], ws_list_heard(&list, "Twin"));
            }
        }
    }
}

void test_wifi_setup_list_remembers_protected_names_it_has_no_room_for(void) {
    ws_list_t list;
    char name[8];
    ws_list_clear(&list);
    // Twelve strong networks fill the list, N0 (-40) to N11 (-51); the last two are open.
    for (int i = 0; i < WS_LIST_MAX; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        add(&list, name, -40 - i, i >= 10 ? WS_SEC_OPEN : WS_SEC_PSK, 1);
    }
    // The home network is too weak for it, and an open network of its name is strong: not
    // listed in its place.
    TEST_ASSERT_FALSE(add(&list, "Home", -90, WS_SEC_PSK, 6));
    TEST_ASSERT_FALSE(add(&list, "Home", -20, WS_SEC_OPEN, 1));
    TEST_ASSERT_NULL(listed(&list, "Home"));
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&list, "Home"));
    TEST_ASSERT_EQUAL(WS_LIST_MAX, list.count);
    // An open network that nobody heard with a password gets in as ever (N11, open, makes room).
    TEST_ASSERT_TRUE(add(&list, "Free", -20, WS_SEC_OPEN, 1));
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, ws_list_heard(&list, "Free"));
    TEST_ASSERT_NULL(listed(&list, "N11"));
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, ws_list_heard(&list, "N11"));
    // A protected one that is pushed out of the list is remembered like one that never got in.
    TEST_ASSERT_TRUE(add(&list, "Free2", -21, WS_SEC_OPEN, 1)); // N10, open, out
    TEST_ASSERT_TRUE(add(&list, "Free3", -22, WS_SEC_OPEN, 1)); // N9, with a password, out
    TEST_ASSERT_NULL(listed(&list, "N9"));
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&list, "N9"));
    TEST_ASSERT_FALSE(add(&list, "N9", -10, WS_SEC_OPEN, 1));
    TEST_ASSERT_NULL(listed(&list, "N9"));
    // Old security without room, then an open one of that name.
    TEST_ASSERT_FALSE(add(&list, "Old", -95, WS_SEC_UNSUPPORTED, 1));
    TEST_ASSERT_EQUAL(WS_SEC_UNSUPPORTED, ws_list_heard(&list, "Old"));
    TEST_ASSERT_FALSE(add(&list, "Old", -10, WS_SEC_OPEN, 1));
    TEST_ASSERT_NULL(listed(&list, "Old"));
    // A stronger access point of the home network itself is listed, as what it is.
    TEST_ASSERT_TRUE(add(&list, "Home", -25, WS_SEC_PSK, 6));
    TEST_ASSERT_EQUAL(WS_SEC_PSK, listed(&list, "Home")->sec);
    TEST_ASSERT_EQUAL(-25, listed(&list, "Home")->rssi);
    TEST_ASSERT_EQUAL(WS_LIST_MAX, list.count);
    assert_strongest_first(&list);
}

void test_wifi_setup_list_with_more_protected_names_than_it_can_remember(void) {
    ws_list_t list;
    char name[8];
    ws_list_clear(&list);
    add(&list, "Cafe", -30, WS_SEC_OPEN, 1);
    for (int i = 0; i < WS_LIST_MAX - 1; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        add(&list, name, -40 - i, WS_SEC_PSK, 1);
    }
    // More protected names without room than can be kept (a device's scan cannot bring this).
    for (int i = 0; i <= WS_GUARD_MAX; i++) {
        snprintf(name, sizeof(name), "W%d", i);
        TEST_ASSERT_FALSE(add(&list, name, -90, WS_SEC_PSK, 1));
    }
    // From here on it cannot tell them apart, and takes the careful side: no open network that
    // is not listed gets in, and every such name counts as heard with a password.
    TEST_ASSERT_FALSE(add(&list, "Free", -20, WS_SEC_OPEN, 1));
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&list, "Free"));
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&list, "Never heard"));
    // What is listed is still known for what it is, and a network with a password gets in.
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, ws_list_heard(&list, "Cafe"));
    TEST_ASSERT_TRUE(add(&list, "Strong", -20, WS_SEC_PSK, 1));
    TEST_ASSERT_EQUAL(WS_LIST_MAX, list.count);
    assert_strongest_first(&list);
}

void test_wifi_setup_list_keeps_the_strongest_when_it_is_full(void) {
    ws_list_t list;
    ws_list_clear(&list);
    char name[8];
    for (int i = 0; i < WS_LIST_MAX + 5; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        ws_list_add(&list, (const uint8_t*)name, strlen(name), (int8_t)(-90 + i), WS_SEC_PSK, 1);
    }
    TEST_ASSERT_EQUAL(WS_LIST_MAX, list.count);
    TEST_ASSERT_EQUAL(WS_LIST_MAX + 5, list.seen);
    TEST_ASSERT_EQUAL_STRING("N16", list.entry[0].ssid);
    TEST_ASSERT_EQUAL_STRING("N5", list.entry[WS_LIST_MAX - 1].ssid);
    for (int i = 1; i < WS_LIST_MAX; i++)
        TEST_ASSERT_TRUE(list.entry[i - 1].rssi >= list.entry[i].rssi);
}

/* ---- the meeting point of the two tasks (src/system/wifi_setup.c) ---- */

static void glue_fresh(void) {
    fresh();
    memset(&_ws, 0, sizeof(_ws));
    memset(&_shown, 0, sizeof(_shown));
    memset(&_box, 0, sizeof(_box));
    _page_opened = false;
    _mux = 0;
}

static void glue_after(uint32_t ms) {
    hw.now += ms;
    wifi_setup_main_tick();
    TEST_ASSERT_EQUAL(0, _mux); // the lock is given back
}

static void post(ws_req_t request, const char* ssid, const char* key) {
    ws_ask_t ask;
    memset(&ask, 0, sizeof(ask));
    ask.request = request;
    if (ssid != NULL) snprintf(ask.ssid, sizeof(ask.ssid), "%s", ssid);
    if (key != NULL) snprintf(ask.key, sizeof(ask.key), "%s", key);
    wifi_setup_post(&ask);
}

void test_wifi_setup_glue_carries_the_page_requests_to_the_main_task(void) {
    glue_fresh();
    ws_view_t v;
    wifi_setup_main_tick(); // before any setup: nothing
    TEST_ASSERT_FALSE(wifi_setup_active());
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_begin());
    TEST_ASSERT_TRUE(wifi_setup_active());
    hw.scan_reported = true;
    glue_after(100);
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, v.state);
    TEST_ASSERT_EQUAL(14, strlen(v.ap_pass)); // the screen draws the QR code from this copy

    // Posted from the web server's task: nothing happens until the main task's next tick.
    hw.phones = 1;
    post(WS_REQ_PAGE, NULL, NULL);
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, v.state);
    glue_after(20);
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_CHOOSE, v.state);

    // Two joins before a tick: the last one counts. Its password stays nowhere but in the attempt.
    post(WS_REQ_JOIN, "Cafe", "");
    post(WS_REQ_JOIN, "Home", "correct horse");
    TEST_ASSERT_EQUAL(0, hw.tries);
    glue_after(20);
    TEST_ASSERT_EQUAL(1, hw.tries);
    TEST_ASSERT_EQUAL_STRING("Home", hw.tried_ssid);
    TEST_ASSERT_EQUAL_STRING("correct horse", hw.tried_key);
    for (size_t i = 0; i < sizeof(_box); i++)
        TEST_ASSERT_EQUAL(0, ((const char*)&_box)[i]);

    hw.sta_up = true;
    glue_after(1000);
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_JOINED, v.state);
    TEST_ASSERT_EQUAL_STRING("192.168.1.20", v.ip);
    post(WS_REQ_READ, NULL, NULL);
    glue_after(20);
    glue_after(WS_RESULT_READ_MS);
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_DONE, v.state);
    // The control page is fetched on the usual web server's task.
    wifi_setup_page_opened();
    glue_after(20);
    TEST_ASSERT_FALSE(wifi_setup_active());
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_OFF, v.state);
    TEST_ASSERT_EQUAL(WS_RESULT_DONE, v.result);
    TEST_ASSERT_EQUAL_STRING("", v.ap_pass);
}

void test_wifi_setup_glue_end_and_join_together_end_it(void) {
    glue_fresh();
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_begin());
    hw.scan_reported = true;
    glue_after(100);
    post(WS_REQ_PAGE, NULL, NULL);
    post(WS_REQ_END, NULL, NULL);
    post(WS_REQ_JOIN, "Home", "correct horse");
    glue_after(20);
    TEST_ASSERT_FALSE(wifi_setup_active());
    TEST_ASSERT_EQUAL(1, hw.tries);
    TEST_ASSERT_EQUAL(1, hw.drops);
    TEST_ASSERT_EQUAL(0, hw.saves);
    TEST_ASSERT_FALSE(hw.ap_up);
}

void test_wifi_setup_glue_forgets_what_an_earlier_setup_left(void) {
    glue_fresh();
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_begin());
    hw.scan_reported = true;
    glue_after(100);
    wifi_setup_end();
    TEST_ASSERT_FALSE(wifi_setup_active());
    // A request that was on its way when it ended, and a control page fetched long before.
    post(WS_REQ_JOIN, "Home", "correct horse");
    wifi_setup_page_opened();
    glue_after(20);
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_begin());
    hw.scan_reported = true;
    glue_after(100);
    glue_after(100);
    ws_view_t v;
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, v.state);
    TEST_ASSERT_EQUAL(0, hw.tries);
}

void test_wifi_setup_glue_back_on_the_device(void) {
    glue_fresh();
    hw.dev.locked = true;
    TEST_ASSERT_EQUAL(WS_NO_LOCKED, wifi_setup_begin());
    TEST_ASSERT_FALSE(wifi_setup_active());
    wifi_setup_end(); // nothing to end
    hw.dev.locked = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_begin());
    wifi_setup_end();
    ws_view_t v;
    wifi_setup_view(&v);
    TEST_ASSERT_EQUAL(WS_OFF, v.state);
    TEST_ASSERT_EQUAL(WS_RESULT_ENDED, v.result);
    TEST_ASSERT_EQUAL(1, hw.restores);
}

void test_wifi_setup_glue_asks_before_it_begins(void) {
    // What the menu asks before it disconnects Bluetooth's accessories: the answer, and no change.
    glue_fresh();
    hw.dev.card = false;
    TEST_ASSERT_EQUAL(WS_NO_CARD, wifi_setup_may_begin());
    hw.dev.card = true;
    hw.dev.motor = 30;
    TEST_ASSERT_EQUAL(WS_NO_SESSION, wifi_setup_may_begin());
    hw.dev.motor = 0;
    hw.dev.bt_running = true;
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_may_begin());
    TEST_ASSERT_FALSE(wifi_setup_active());
    TEST_ASSERT_TRUE(hw.dev.bt_running); // Bluetooth was not touched
    TEST_ASSERT_EQUAL(0, hw.scans);
    // While one runs, and on its last screen, another may be asked for: begin takes care of it.
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_begin());
    hw.dev.card = false;
    TEST_ASSERT_EQUAL(WS_BEGUN, wifi_setup_may_begin());
    wifi_setup_end();
    TEST_ASSERT_EQUAL(WS_NO_CARD, wifi_setup_may_begin());
}

/* ---- what a scan brings, and what it does not ---- */

// The result of a scan cannot be had (no memory for its records, or the driver does not hand
// them over): the list from before stays, with all it knows, and the page is told.
void test_wifi_setup_a_scan_whose_result_is_lost_keeps_the_list_and_says_so(void) {
    fresh();
    choosing();
    TEST_ASSERT_EQUAL(2, s.view.list.count);
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    hw.scan_lost = true;
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
    TEST_ASSERT_EQUAL(WS_CHOOSE, s.view.state);
    TEST_ASSERT_EQUAL(2, s.view.list.count);
    TEST_ASSERT_EQUAL_STRING("Home", s.view.list.entry[0].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, s.view.list.entry[0].sec);
    TEST_ASSERT_EQUAL_STRING("Cafe", s.view.list.entry[1].ssid);
    // Home is still known as a network with a password.
    ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
    // And the next look is a look like any other.
    hw.scan_lost = false;
    air("New", -30, WS_SEC_PSK, 1);
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_SCAN_RUNNING, s.view.scan);
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);
    TEST_ASSERT_EQUAL(3, s.view.list.count);
    TEST_ASSERT_EQUAL(hw.scan_takes, hw.scan_dones);
}

// Before a look for networks has brought a result, nothing is known to be open: not a network
// of the list (there is none), not a name typed by hand.
void test_wifi_setup_nothing_counts_as_open_before_a_scan_has_brought_a_result(void) {
    // The first scan's result is lost.
    fresh();
    hw.scan_lost = true;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state); // the setup goes on without it
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
    TEST_ASSERT_EQUAL(0, s.view.list.count);
    hw.phones = 1;
    after(100);
    ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NOT_FOUND, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
    // With a password it is the driver's to find out: it joins WPA2 or WPA3 and nothing else.
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.tries);

    // The first scan never starts, or never reports: the same.
    for (int never_starts = 0; never_starts <= 1; never_starts++) {
        fresh();
        hw.scan_ok = !never_starts;
        TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
        after(never_starts ? WS_SCAN_START_MS : WS_SCAN_WAIT_MS);
        TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
        hw.phones = 1;
        after(100);
        ws_request(&s, WS_REQ_PAGE, NULL, NULL, hw.now);
        ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
        TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
        TEST_ASSERT_EQUAL(WS_FAIL_NOT_FOUND, s.view.failure);
        TEST_ASSERT_EQUAL(0, hw.tries);
        // A look that brings one: the open network is one now.
        hw.scan_ok = true;
        ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
        hw.scan_reported = true;
        after(100);
        TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);
        ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
        TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
        TEST_ASSERT_EQUAL(1, hw.tries);
    }
}

// The driver's event says that the scan failed, or says nothing at all: what it holds then (here
// an open network of the home network's name, alone) is not read. The list from before stays,
// and with it what is known of each name.
void test_wifi_setup_a_scan_that_did_not_end_well_is_no_result(void) {
    TEST_ASSERT_TRUE(ws_scan_ended_well(true, 0));
    TEST_ASSERT_FALSE(ws_scan_ended_well(true, 1));
    TEST_ASSERT_FALSE(ws_scan_ended_well(true, 0x100));
    TEST_ASSERT_FALSE(ws_scan_ended_well(false, 0));
    fresh();
    choosing();
    TEST_ASSERT_EQUAL(2, s.view.list.count);
    int takes = hw.scan_takes;
    hw.air_count = 0;
    air("Home", -20, WS_SEC_OPEN, 1);
    for (int kind = 0; kind < 2; kind++) {
        hw.scan_status = kind == 0 ? 1 : 0;
        hw.scan_untold = kind == 1;
        ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
        TEST_ASSERT_EQUAL(WS_SCAN_RUNNING, s.view.scan);
        hw.scan_reported = true;
        after(100);
        TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
        TEST_ASSERT_EQUAL(takes, hw.scan_takes); // nothing was read
        TEST_ASSERT_EQUAL(2, s.view.list.count);
        TEST_ASSERT_EQUAL_STRING("Home", s.view.list.entry[0].ssid);
        TEST_ASSERT_EQUAL(WS_SEC_PSK, s.view.list.entry[0].sec);
        TEST_ASSERT_EQUAL(-48, s.view.list.entry[0].rssi);
        TEST_ASSERT_EQUAL_STRING("Cafe", s.view.list.entry[1].ssid);
        ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
        TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
        TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
        TEST_ASSERT_EQUAL(0, hw.tries);
    }
    // A scan that ends well is read again, and "Home" is still a name with a password.
    hw.scan_status = 0;
    hw.scan_untold = false;
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);
    TEST_ASSERT_EQUAL(takes + 1, hw.scan_takes);
    TEST_ASSERT_EQUAL(0, s.view.list.count);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&s.view.list, "Home"));
    TEST_ASSERT_EQUAL(hw.scan_takes, hw.scan_dones);
    // The first scan of a setup that fails so: the network opens, and nothing counts as open.
    ws_user_end(&s, hw.now);
    hw.scan_status = 1;
    TEST_ASSERT_EQUAL(WS_BEGUN, ws_begin(&s, hw.now));
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_WAIT_PHONE, s.view.state);
    TEST_ASSERT_EQUAL(WS_SCAN_FAILED, s.view.scan);
    TEST_ASSERT_EQUAL(0, s.view.list.count);
    TEST_ASSERT_EQUAL(WS_FAIL_NOT_FOUND, ws_open_refusal(&s.view.list, "Home"));
}

static void look_again(void) {
    ws_request(&s, WS_REQ_SCAN, NULL, NULL, hw.now);
    TEST_ASSERT_EQUAL(WS_SCAN_RUNNING, s.view.scan);
    hw.scan_reported = true;
    after(100);
    TEST_ASSERT_EQUAL(WS_SCAN_DONE, s.view.scan);
}

// "Look again", and the network with the password does not answer this time (too far, or kept
// quiet by whoever put up an open one of its name): for this setup the name stays what it was.
void test_wifi_setup_a_name_once_heard_with_a_password_stays_so_for_the_whole_setup(void) {
    fresh();
    choosing();
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&s.view.list, "Home"));
    hw.air_count = 0;
    air("Home", -20, WS_SEC_OPEN, 1);
    air("Cafe", -70, WS_SEC_OPEN, 11);
    for (int look = 0; look < 3; look++) {
        look_again();
        // The open one is not listed in its place ...
        TEST_ASSERT_EQUAL(1, s.view.list.count);
        TEST_ASSERT_EQUAL_STRING("Cafe", s.view.list.entry[0].ssid);
        TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&s.view.list, "Home"));
        TEST_ASSERT_FALSE(ws_list_partial(&s.view.list));
        // ... and not joined without a password, typed by hand.
        ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
        TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
        TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
        TEST_ASSERT_EQUAL(0, hw.tries);
    }
    // The same for security the device does not join.
    air("Office", -40, WS_SEC_UNSUPPORTED, 1);
    look_again();
    TEST_ASSERT_EQUAL(WS_SEC_UNSUPPORTED, ws_list_heard(&s.view.list, "Office"));
    hw.air_count = 0;
    air("Office", -40, WS_SEC_OPEN, 1);
    look_again();
    TEST_ASSERT_EQUAL(0, s.view.list.count);
    TEST_ASSERT_EQUAL(WS_SEC_UNSUPPORTED, ws_list_heard(&s.view.list, "Office"));
    ws_request(&s, WS_REQ_JOIN, "Office", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAIL_SECURITY, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
    // The real one is heard again: listed as what it is, with its own signal and channel.
    air("Home", -20, WS_SEC_OPEN, 1);
    air("Home", -60, WS_SEC_PSK, 6);
    look_again();
    TEST_ASSERT_EQUAL(1, s.view.list.count);
    TEST_ASSERT_EQUAL_STRING("Home", s.view.list.entry[0].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, s.view.list.entry[0].sec);
    TEST_ASSERT_EQUAL(-60, s.view.list.entry[0].rssi);
    TEST_ASSERT_EQUAL(6, s.view.list.entry[0].channel);
    // Another setup starts from nothing: what this one heard is gone with it.
    ws_user_end(&s, hw.now);
    hw.air_count = 0;
    air("Home", -20, WS_SEC_OPEN, 1);
    choosing();
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, ws_list_heard(&s.view.list, "Home"));
}

// A busy place: the network with the password is the 30th by signal, an open one of its name
// the strongest of all.
void test_wifi_setup_looks_at_more_than_twenty_access_points(void) {
    fresh();
    hw.air_count = 0;
    air("Home", -20, WS_SEC_OPEN, 1);
    char name[8];
    for (int i = 0; i < 28; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        air(name, -40 - i, i % 2 ? WS_SEC_OPEN : WS_SEC_PSK, 1);
    }
    air("Home", -80, WS_SEC_PSK, 6); // the 30th
    choosing();
    TEST_ASSERT_EQUAL(30, s.view.list.seen); // each one looked at, once
    TEST_ASSERT_FALSE(ws_list_partial(&s.view.list));
    TEST_ASSERT_EQUAL(WS_LIST_MAX, s.view.list.count);
    for (int i = 0; i < s.view.list.count; i++)
        TEST_ASSERT_TRUE(strcmp(s.view.list.entry[i].ssid, "Home") != 0);
    assert_strongest_first(&s.view.list);
    TEST_ASSERT_EQUAL(WS_SEC_PSK, ws_list_heard(&s.view.list, "Home"));
    ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
    // All were looked at: an open network is still listed as one, and may be joined.
    TEST_ASSERT_EQUAL_STRING("N1", s.view.list.entry[1].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, s.view.list.entry[1].sec);
    ws_request(&s, WS_REQ_JOIN, "N1", "", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.tries);
}

// More access points than the device reads (WS_SCAN_MAX): one of the rest may be the network
// with the password of any name that looks open here. No open network is listed then and none
// is joined, and the page is told that the list is not all there is.
void test_wifi_setup_with_more_access_points_than_it_reads_none_counts_as_open(void) {
    char name[8];
    fresh();
    hw.air_count = 0;
    air("Home", -20, WS_SEC_OPEN, 1);
    air("Cafe", -25, WS_SEC_OPEN, 11);
    for (int i = 0; i < WS_SCAN_MAX - 2; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        air(name, -40 - i / 2, WS_SEC_PSK, 1);
    }
    air("Home", -95, WS_SEC_PSK, 6); // one more than it reads
    choosing();
    TEST_ASSERT_TRUE(ws_list_partial(&s.view.list));
    TEST_ASSERT_EQUAL(WS_LIST_MAX, s.view.list.count);
    for (int i = 0; i < s.view.list.count; i++)
        TEST_ASSERT_EQUAL(WS_SEC_PSK, s.view.list.entry[i].sec);
    TEST_ASSERT_EQUAL(1, hw.scan_dones);
    ws_request(&s, WS_REQ_JOIN, "Home", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    ws_request(&s, WS_REQ_JOIN, "Never heard", "", hw.now);
    TEST_ASSERT_EQUAL(WS_FAIL_NEEDS_PASSWORD, s.view.failure);
    TEST_ASSERT_EQUAL(0, hw.tries);
    // With its password a network is tried as ever.
    ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
    TEST_ASSERT_EQUAL(1, hw.tries);
    // It stays so for this setup, also when the next look hears fewer.
    ws_request(&s, WS_REQ_END, NULL, NULL, hw.now);

    // Exactly as many as it reads: all were looked at.
    fresh();
    hw.air_count = 0;
    air("Cafe", -25, WS_SEC_OPEN, 11);
    for (int i = 0; i < WS_SCAN_MAX - 1; i++) {
        snprintf(name, sizeof(name), "N%d", i);
        air(name, -40 - i / 2, WS_SEC_PSK, 1);
    }
    choosing();
    TEST_ASSERT_FALSE(ws_list_partial(&s.view.list));
    TEST_ASSERT_EQUAL(WS_SCAN_MAX, s.view.list.seen);
    TEST_ASSERT_EQUAL_STRING("Cafe", s.view.list.entry[0].ssid);
    TEST_ASSERT_EQUAL(WS_SEC_OPEN, s.view.list.entry[0].sec);
    ws_request(&s, WS_REQ_JOIN, "Cafe", "", hw.now);
    TEST_ASSERT_EQUAL(WS_JOINING, s.view.state);
}

/* ---- the network the device has ---- */

// One network is kept. The one the device has is named before a join (the page and the screen
// say "Replaces ..."), and it stays the device's until another has joined: a failed attempt, BACK,
// Cancel, a time-out, a session and an error all leave it, and give the station back to it once.
void test_wifi_setup_the_saved_network_stays_until_another_has_joined(void) {
    for (int ending = 0; ending < 6; ending++) {
        fresh();
        snprintf(hw.network, sizeof(hw.network), "Old place");
        choosing();
        TEST_ASSERT_EQUAL_STRING("Old place", s.view.saved);
        TEST_ASSERT_EQUAL(1, hw.idles); // its own attempts at it stop for the setup
        ws_request(&s, WS_REQ_JOIN, "Home", "wrong horse", hw.now);
        hw.sta_failure = WS_FAIL_WRONG_PASSWORD;
        after(WS_FAILURE_SETTLE_MS);
        TEST_ASSERT_EQUAL(WS_FAILED, s.view.state);
        TEST_ASSERT_EQUAL(0, hw.restores); // the setup goes on: not yet
        TEST_ASSERT_EQUAL_STRING("Old place", s.view.saved);
        switch (ending) {
        case 0: ws_user_end(&s, hw.now); break;
        case 1: ws_request(&s, WS_REQ_END, NULL, NULL, hw.now); break;
        case 2: after(WS_IDLE_MS); break;
        case 3:
            hw.dev.motor = 30;
            after(100);
            break;
        case 4:
            hw.ap_up = false;
            after(100);
            break;
        default: // a second attempt, still running
            hw.sta_failure = WS_FAIL_NONE;
            ws_request(&s, WS_REQ_JOIN, "Home", "correct horse", hw.now);
            ws_user_end(&s, hw.now);
            break;
        }
        TEST_ASSERT_EQUAL_MESSAGE(WS_OFF, s.view.state, "ended");
        TEST_ASSERT_EQUAL_MESSAGE(0, hw.saves, "nothing saved");
        TEST_ASSERT_EQUAL_MESSAGE(1, hw.restores, "the station goes back to the saved network");
        TEST_ASSERT_EQUAL(0, hw.keeps);
    }
    // Joined: now it is replaced.
    fresh();
    snprintf(hw.network, sizeof(hw.network), "Old place");
    joined();
    TEST_ASSERT_EQUAL(1, hw.saves);
    TEST_ASSERT_EQUAL_STRING("Home", hw.saved_ssid);
    TEST_ASSERT_EQUAL(0, hw.restores);
    // No network before: nothing to name.
    fresh();
    choosing();
    TEST_ASSERT_EQUAL_STRING("", s.view.saved);
}

/* ---- the offer at the first start ---- */

void test_wifi_setup_offer_is_for_a_device_that_never_had_a_network(void) {
    bool spend = true;
    // A new device, its settings read from the card (or a new card that got its file).
    TEST_ASSERT_TRUE(ws_offer(&(ws_offer_t){ .card = true, .settings = true }, &spend));
    TEST_ASSERT_FALSE(spend); // by the answer, not by the asking
    // Answered: never again.
    TEST_ASSERT_FALSE(
        ws_offer(&(ws_offer_t){ .card = true, .settings = true, .spent = true }, &spend)
    );
    TEST_ASSERT_FALSE(spend);
    // The settings name a network: no offer, and none later either.
    spend = false;
    TEST_ASSERT_FALSE(
        ws_offer(&(ws_offer_t){ .card = true, .settings = true, .network = true }, &spend)
    );
    TEST_ASSERT_TRUE(spend);
    TEST_ASSERT_FALSE(ws_offer(
        &(ws_offer_t){ .card = true, .settings = true, .network = true, .spent = true }, &spend
    ));
    TEST_ASSERT_FALSE(spend);
    // No card (the settings are the defaults then), or a settings file that could not be read:
    // nothing is known about this device's network. No offer, and it is not spent.
    spend = true;
    TEST_ASSERT_FALSE(ws_offer(&(ws_offer_t){ .card = false, .settings = false }, &spend));
    TEST_ASSERT_FALSE(spend);
    spend = true;
    TEST_ASSERT_FALSE(ws_offer(&(ws_offer_t){ .card = true, .settings = false }, &spend));
    TEST_ASSERT_FALSE(spend);
}

// The same through the device's side: what main.c asks once at a start.
void test_wifi_setup_glue_offer_follows_the_settings(void) {
    // A new device: offered at every start until it is answered.
    glue_fresh();
    TEST_ASSERT_TRUE(wifi_setup_offer_due(true, true));
    TEST_ASSERT_TRUE(wifi_setup_offer_due(true, true));
    TEST_ASSERT_EQUAL(0, hw.offer_spends);
    wifi_setup_offer_answered();
    TEST_ASSERT_EQUAL(1, hw.offer_spends);
    TEST_ASSERT_FALSE(wifi_setup_offer_due(true, true));

    // config.json names a network (written on a computer, or by an earlier version; Wi-Fi on or
    // off is not asked): not offered, not even once.
    glue_fresh();
    snprintf(hw.network, sizeof(hw.network), "Hazelnut");
    TEST_ASSERT_FALSE(wifi_setup_offer_due(true, true));
    TEST_ASSERT_TRUE(hw.offer_spent);
    // The network is taken out of the file later: still not. Networking > WiFi Setup is there.
    hw.network[0] = '\0';
    TEST_ASSERT_FALSE(wifi_setup_offer_due(true, true));
    TEST_ASSERT_EQUAL(1, hw.offer_spends);

    // No card: no offer at any start, and it waits for the card.
    glue_fresh();
    TEST_ASSERT_FALSE(wifi_setup_offer_due(false, false));
    TEST_ASSERT_FALSE(wifi_setup_offer_due(false, false));
    TEST_ASSERT_EQUAL(0, hw.offer_spends);
    TEST_ASSERT_TRUE(wifi_setup_offer_due(true, true));
    // A settings file that could not be read: no offer, and it waits for one that can.
    glue_fresh();
    TEST_ASSERT_FALSE(wifi_setup_offer_due(true, false));
    TEST_ASSERT_EQUAL(0, hw.offer_spends);
    // A file that was read and has an empty wifi_ssid, or none: a device without a network.
    TEST_ASSERT_TRUE(wifi_setup_offer_due(true, true));
}
