/* Wi-Fi, Bluetooth, HTTP, the accessory port: nothing is found, nothing is connected. Only the
 * calls whose 0 would mean "failed" are here; everything else is auto-stubbed (returns 0). */
#include "host.h"
#include "wifi_manager.h"
WEAK wifi_manager_status_t wifi_manager_get_status(void) { return host_wifi_connected ? WIFI_MANAGER_CONNECTED : WIFI_MANAGER_DISCONNECTED; }
WEAK esp_err_t wifi_manager_connect_to_ap(const char* ssid, const char* key) { host_wifi_connected = true; return ESP_OK; }
WEAK void wifi_manager_disconnect(void) { host_wifi_connected = false; }
WEAK void wifi_manager_deinit(void) { host_wifi_connected = false; }
WEAK const char* wifi_manager_get_local_ip(void) { return "192.168.1.50"; }
WEAK bool bluetooth_manager_deinit(void) { return true; }
WEAK bool bluetooth_manager_start(void) { return true; }
WEAK bool bluetooth_manager_disconnect_all(void) { return true; }
/* Phone Link: the phones of host_phone_names paired (one without a name), the Pair a Device window open and waiting, or (host_phone_question) a phone that asks. */
#include "system/phone_link.h"
WEAK uint32_t host_phone_question;
WEAK int host_phone_answer = -1;
WEAK const char* host_phone_names[2] = { "" };
WEAK int host_phone_connected = -1;
WEAK int phone_link_paired_count(void) { return !!host_phone_names[0] + !!host_phone_names[1]; }
WEAK bool phone_link_paired_connected(int index) { return index == host_phone_connected; }
WEAK void phone_link_paired_name(int index, char* name, size_t size) {
    strlcpy(name, index >= 0 && index < 2 && host_phone_names[index] ? host_phone_names[index] : "", size);
}
WEAK phone_pair_state_t phone_link_pair_state(int* seconds_left, uint32_t* question) {
    if (seconds_left) *seconds_left = host_phone_question ? 25 : 52;
    if (question) *question = host_phone_question;
    return host_phone_question ? PHONE_PAIR_ASK : PHONE_PAIR_WAITING;
}
WEAK void phone_link_pair_answer(bool allow, uint32_t question) { if (question == host_phone_question) host_phone_answer = allow; }
WEAK bool action_http_wait_tls_idle(uint32_t t) { return true; }

/* WiFi Setup: the firmware's own rules (src/util/wifi_setup_core.c) and their meeting point
 * (src/system/wifi_setup.c) run here as they are; this is the device they ask, which render.c
 * steers through host_ws. A tree without WiFi Setup has none of it. */
#if __has_include("system/wifi_setup.h")
#include "system/wifi_setup.h"
#include "config.h"
#include "ui/control_lock.h"
WEAK host_ws_t host_ws;
static uint32_t ws_now(void) { return (uint32_t)(host_clock_us / 1000); }
static void ws_device(ws_device_t* d) {
    d->manual = host_mode == 0; d->motor = host_motor; d->locked = control_lock_is_locked(); d->updating = false;
    d->card = !host_ws.no_card; d->bt_running = host_ws.bt_running; d->free_heap = host_free_heap;
}
static bool ws_bt_stop(void) { if (host_ws.bt_stays) return false; host_ws.bt_running = false; return true; }
static ws_bt_t ws_bt_restore(bool joined) { /* as system/wifi_setup_hw.c */
    host_ws.bt_restores++;
    if (!Config.bt_on) return WS_BT_OFF_RULE;
    if (host_ws.bt_no_room) return WS_BT_NO_MEMORY;
    host_ws.bt_running = true;
    return WS_BT_SAME;
}
static void ws_saved(char ssid[WS_SSID_MAX + 1]) { strlcpy(ssid, Config.wifi_ssid, WS_SSID_MAX + 1); }
/* Not random: every picture shows the same made-up name and password, "EOM-7K4Q" and "kmqw-hxtf-cnpa". */
static void ws_random(uint8_t* out, size_t n) {
    static const char want[] = "7K4Qkmqwhxtfcnpa";
    static const char name[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789", pass[] = "abcdefghjkmnpqrstuvwxyz";
    for (size_t i = 0; i < n; i++) {
        int at = host_ws.random_at++;
        const char* in = at < 4 ? strchr(name, want[at]) : at < 16 ? strchr(pass, want[at]) : NULL;
        out[i] = in ? (uint8_t)(in - (at < 4 ? name : pass)) : (uint8_t)(at * 7);
    }
}
static bool ws_scan_start(void) { host_ws.scans++; return true; }
static ws_take_t ws_scan_take(uint16_t* count, bool* all) {
    if (host_ws.scan_holds) return WS_TAKE_NOT_YET;
    *count = 2; *all = true;
    return WS_TAKE_READY;
}
static void ws_scan_read(uint16_t i, ws_seen_t* out) {
    static const char* const names[] = { "Hazelnut", "Hazelnut-Guest" };
    if (i > 1) return;
    memcpy(out->ssid, names[i], strlen(names[i]));
    out->rssi = i ? -50 : -48; out->sec = i ? WS_SEC_OPEN : WS_SEC_PSK; out->channel = 6;
}
static void ws_scan_done(void) {}
static bool ws_ap_open(const char* ssid, const char* pass, uint8_t channel) { host_ws.ap_up = !host_ws.ap_fails; return host_ws.ap_up; }
static void ws_ap_close(void) { host_ws.ap_up = false; host_ws.phones = 0; host_ws.ap_closes++; }
static bool ws_ap_up(void) { return host_ws.ap_up; }
static unsigned ws_phones(void) { return (unsigned)host_ws.phones; }
static bool ws_serve_start(void) { return true; }
static void ws_serve_stop(void) {}
static void ws_sta_idle(void) { host_wifi_connected = false; }
static bool ws_sta_try(const char* ssid, const char* key) { host_ws.tries++; return true; }
static bool ws_sta_up(char ip[WS_ADDRESS_SIZE], uint8_t* failure) {
    *failure = (uint8_t)host_ws.sta_failure;
    if (!host_ws.sta_up) return false;
    strlcpy(ip, host_ws.ip[0] ? host_ws.ip : "192.168.1.20", WS_ADDRESS_SIZE);
    return true;
}
static void ws_sta_drop(void) {}
static void ws_save(const char* ssid, const char* key) { /* as system/wifi_setup_hw.c */
    strlcpy(Config.wifi_ssid, ssid, sizeof(Config.wifi_ssid)); strlcpy(Config.wifi_key, key, sizeof(Config.wifi_key));
    Config.wifi_on = true; if (!Config.force_bt_coex) Config.bt_on = false;
    host_ws.saves++;
}
static void ws_sta_keep(void) { host_wifi_connected = true; }
static void ws_sta_restore(void) { host_ws.restores++; }
static bool ws_offer_spent(void) { return host_ws.offer_spent; }
static void ws_offer_spend(void) { host_ws.offer_spent = true; }
WEAK const ws_port_t WIFI_SETUP_PORT = {
    .now_ms = ws_now, .device = ws_device, .bt_stop = ws_bt_stop, .bt_restore = ws_bt_restore, .random = ws_random,
    .saved = ws_saved, .scan_start = ws_scan_start, .scan_take = ws_scan_take, .scan_read = ws_scan_read, .scan_done = ws_scan_done,
    .ap_open = ws_ap_open, .ap_close = ws_ap_close, .ap_up = ws_ap_up,
    .phones = ws_phones, .serve_start = ws_serve_start, .serve_stop = ws_serve_stop, .sta_idle = ws_sta_idle, .sta_try = ws_sta_try,
    .sta_up = ws_sta_up, .sta_drop = ws_sta_drop, .save = ws_save, .sta_keep = ws_sta_keep, .sta_restore = ws_sta_restore,
    .offer_spent = ws_offer_spent, .offer_spend = ws_offer_spend,
};
#endif
