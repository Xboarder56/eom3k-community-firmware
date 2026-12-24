/**
 * WiFi Setup: the device's side, WIFI_SETUP_PORT. Every ESP-IDF call of the setup is
 * in this file or in wifi_manager_try_connect() (wifi_manager.c), and each function here is as
 * short as it can be: what to do when is decided in util/wifi_setup_core.c, which asks.
 *
 * NOT YET TRIED ON A DEVICE. THIS FILE HAS NEVER RUN. It compiles for ESP-IDF 6.1 and 4.4, and that
 * is all: the rules, the page's requests, the name answers, the QR codes and the sockets run on a
 * computer, this does not. What to look at first on a device (tools/wifi-setup/README.md):
 *  - hw_ap_open: the access point's address is set before it first starts (DHCP server stopped,
 *    address set, started again). If a phone joins and gets no address, it is here. The driver
 *    is stopped and started for the access point; the station must come back idle.
 *  - hw_scan_take: the scan's records are taken after its event, on the main task, into a
 *    block that is freed again as soon as the rules have read them (hw_scan_done). An event
 *    that says the scan failed (on_wifi_event) is a lost result, not an empty one.
 *  - hw_bt_restore after a join: the web server starts first, then Bluetooth's own check.
 *  - hw_serve_start: the sockets are bound to the access point's address before it is up.
 *  - wifi_manager_try_connect: the station joins without being restarted, in station + access
 *    point mode, and the access point moves to the home network's channel.
 */
#include "system/wifi_setup.h"

#include "assets/setup_page.h"
#include "bluetooth_manager.h"
#include "config.h"
#include "eom-hal.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "orgasm_control.h"
#include "system/motor_output.h"
#include "system/wifi_setup_net.h"
#include "ui/control_lock.h"
#include "update_mode.h"
#include "util/https_setup.h"
#include "wifi_manager.h"
#include <string.h>

static const char* TAG = "wifi_setup";

#define OFFER_NVS_NAMESPACE "wifi_setup"
#define OFFER_NVS_KEY "offered"
#define SERVE_STACK 4096

static esp_netif_t* _ap_netif;
static bool _events_registered;
static volatile bool _scan_reported;
static volatile bool _scan_failed; // with _scan_reported: the driver said it did not succeed
static wifi_ap_record_t* _found;   // a scan's access points, from hw_scan_take to hw_scan_done
static uint16_t _found_count;
static volatile bool _serve_run;
static volatile bool _serve_alive;

static uint32_t hw_now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void hw_device(ws_device_t* d) {
    d->manual = orgasm_control_get_output_mode() == OC_MANUAL_CONTROL;
    d->motor = motor_output_speed();
    d->locked = control_lock_is_locked();
    d->updating = update_mode_active();
    d->card = eom_hal_get_sd_size_bytes() > 0;
    d->bt_running = bluetooth_manager_is_running();
    d->free_heap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

/* ---- Bluetooth: off for the setup, the memory is needed ---- */

static bool hw_bt_stop(void) {
    // As the Networking menu turns it off: the accessories first.
    if (!bluetooth_manager_disconnect_all()) return false;
    return bluetooth_manager_deinit();
}

// Only for a setup that turned Bluetooth off (the rules see to that).
static ws_bt_t hw_bt_restore(bool joined) {
    // hw_save has put the setting right for a device that is on Wi-Fi now: off, unless
    // Bluetooth With WiFi is on.
    if (!Config.bt_on) return WS_BT_OFF_RULE;
    if (bluetooth_manager_is_running()) return WS_BT_SAME;
    // Joined: the usual web server and mDNS first. They start on this task at the next
    // wifi_manager_tick, now that the setup has let go of the station; called here, Bluetooth's
    // check below counts what they took, as it does when the Networking menu turns Bluetooth
    // on beside Wi-Fi.
    if (joined) wifi_manager_tick();
    // The setup's server task was only asked to go (hw_serve_stop): until it has, its stack and
    // buffers (about 9 KB) would count as taken below. Usually 0.1 to 0.2 s. Not with the motor on.
    if (motor_output_speed() == 0) {
        for (int i = 0; i < 30 && _serve_alive; i++)
            vTaskDelay(pdMS_TO_TICKS(10));
        vTaskDelay(pdMS_TO_TICKS(20)); // the idle task frees the stack
    }
    // The check everybody goes through: BLUETOOTH_MIN_FREE_HEAP free, or it stays off.
    if (bluetooth_manager_start()) return WS_BT_SAME;
    ESP_LOGW(TAG, "Bluetooth did not start again");
    return bluetooth_manager_start_error() == BLUETOOTH_START_LOW_MEMORY ? WS_BT_NO_MEMORY
                                                                         : WS_BT_FAILED;
}

static void hw_random(uint8_t* out, size_t n) {
    esp_fill_random(out, n); // the radio is on: this is the hardware's noise
}

static void hw_saved(char ssid[WS_SSID_MAX + 1]) {
    strlcpy(ssid, Config.wifi_ssid, WS_SSID_MAX + 1);
}

/* ---- looking for networks ---- */

static void on_wifi_event(void* arg, esp_event_base_t base, int32_t id, void* data) {
    (void)arg;
    (void)base;
    if (id != WIFI_EVENT_SCAN_DONE) return;
    const wifi_event_sta_scan_done_t* done = data;
    // Kept before _scan_reported is set: the main task reads that one first.
    _scan_failed = !ws_scan_ended_well(done != NULL, done != NULL ? done->status : 0);
    _scan_reported = true;
}

static ws_sec_t sec_of(wifi_auth_mode_t mode) {
    if (mode == WIFI_AUTH_OPEN) return WS_SEC_OPEN;
    // What a password of 8 to 63 characters joins: WPA2 or WPA3 personal, or a mix that has one.
    if (mode == WIFI_AUTH_WPA2_PSK || mode == WIFI_AUTH_WPA_WPA2_PSK ||
        mode == WIFI_AUTH_WPA3_PSK || mode == WIFI_AUTH_WPA2_WPA3_PSK) {
        return WS_SEC_PSK;
    }
    return WS_SEC_UNSUPPORTED;
}

static bool hw_scan_start(void) {
    if (!_events_registered) {
        if (esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, on_wifi_event, NULL) !=
            ESP_OK)
            return false;
        _events_registered = true;
    }
    _scan_reported = false;
    _scan_failed = false;
    return esp_wifi_scan_start(NULL, false) == ESP_OK; // every channel; does not wait
}

static void hw_scan_done(void) {
    free(_found);
    _found = NULL;
    _found_count = 0;
}

// What the rules make of the records (which name stands for what, what is listed, what a failed
// or a partial result means) is theirs: util/wifi_setup_core.c, scan_taken. Here they are only
// fetched: the first WS_SCAN_MAX of them, and whether those were all. (ESP-IDF 6.1 documents
// them as strongest first; the rules do not depend on the order.)
static ws_take_t hw_scan_take(uint16_t* count, bool* all) {
    if (!_scan_reported) return WS_TAKE_NOT_YET;
    _scan_reported = false;
    hw_scan_done(); // nothing left of an earlier one
    if (_scan_failed) {
        // The driver's own word: the scan did not succeed. Whatever it holds is not a result.
        _scan_failed = false;
        esp_wifi_clear_ap_list();
        return WS_TAKE_LOST;
    }
    uint16_t heard = 0;
    if (esp_wifi_scan_get_ap_num(&heard) != ESP_OK) {
        esp_wifi_clear_ap_list(); // the driver's copy
        return WS_TAKE_LOST;
    }
    uint16_t n = heard < WS_SCAN_MAX ? heard : WS_SCAN_MAX;
    if (n == 0) {
        esp_wifi_clear_ap_list();
    } else {
        // One block for a moment (about 100 bytes a record): ESP-IDF 4.4 has no call that hands
        // them over one at a time. Fetching them frees the driver's copy, all of it.
        _found = calloc(n, sizeof(wifi_ap_record_t));
        if (_found == NULL || esp_wifi_scan_get_ap_records(&n, _found) != ESP_OK) {
            hw_scan_done();
            esp_wifi_clear_ap_list();
            return WS_TAKE_LOST;
        }
    }
    _found_count = n;
    *count = n;
    *all = n == heard; // fewer than it heard: the rules count the rest as not known
    return WS_TAKE_READY;
}

static void hw_scan_read(uint16_t i, ws_seen_t* out) {
    if (_found == NULL || i >= _found_count) return; // *out stays empty: no name, not listed
    const wifi_ap_record_t* r = &_found[i];
    memcpy(out->ssid, r->ssid, sizeof(out->ssid));
    out->rssi = r->rssi;
    out->sec = (uint8_t)sec_of(r->authmode);
    out->channel = r->primary;
}

/* ---- the device's own network ---- */

static bool hw_ap_open(const char* ssid, const char* pass, uint8_t channel) {
    if (_ap_netif == NULL) {
        _ap_netif = esp_netif_create_default_wifi_ap();
        if (_ap_netif == NULL) return false;
        // Its address (WS_AP_ADDRESS), given out with the addresses for phones. The DHCP server
        // names itself as the name server by default, which is what util/dns_catch.c answers for.
        const uint8_t a[4] = WS_AP_ADDRESS_BYTES;
        esp_netif_ip_info_t ip;
        memset(&ip, 0, sizeof(ip));
        ip.ip.addr = ESP_IP4TOADDR(a[0], a[1], a[2], a[3]);
        ip.gw.addr = ip.ip.addr;
        ip.netmask.addr = ESP_IP4TOADDR(255, 255, 255, 0);
        esp_netif_dhcps_stop(_ap_netif);
        esp_err_t err = esp_netif_set_ip_info(_ap_netif, &ip);
        esp_netif_dhcps_start(_ap_netif); // starts with the access point
        if (err != ESP_OK) return false;
    }
    wifi_config_t c;
    memset(&c, 0, sizeof(c));
    size_t n = strlen(ssid);
    if (n > sizeof(c.ap.ssid) || strlen(pass) >= sizeof(c.ap.password)) return false;
    memcpy(c.ap.ssid, ssid, n);
    c.ap.ssid_len = (uint8_t)n;
    memcpy(c.ap.password, pass, strlen(pass));
    c.ap.channel = channel;
    c.ap.authmode = WIFI_AUTH_WPA2_PSK;
    c.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    c.ap.max_connection = WS_AP_MAX_PHONES;
    c.ap.beacon_interval = 100;
    // Station and access point at once. Nothing is kept in flash (wifi_manager_init: RAM only),
    // so a restart half-way leaves no network and no password behind.
    //
    // In the order of ESP-IDF's own examples: mode, configuration, start. The driver is stopped
    // for it, which costs nothing here (the station is idle: hw_sta_idle, and the scan has
    // reported). A mode change on a running driver could put the access point on the air with
    // the driver's own defaults, an open network, until the configuration follows.
    esp_wifi_stop();
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &c);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Setup network not opened: %s", esp_err_to_name(err));
        esp_wifi_stop();
        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_start(); // as wifi_manager_init left it
        return false;
    }
    // A phone that goes without a word (it followed another network, or lost this one when the channel
    // moved) is counted as here for 300 s by default, and as long the screen would not show the code
    // that brings it back. The open page asks every second, so 30 s cut nobody off.
    esp_wifi_set_inactive_time(WIFI_IF_AP, 30);
    ESP_LOGI(TAG, "Setup network %s open on channel %u", ssid, (unsigned)channel);
    return true;
}

static void hw_ap_close(void) {
    esp_wifi_set_mode(WIFI_MODE_STA);
    ESP_LOGI(TAG, "Setup network closed");
}

static bool hw_ap_up(void) {
    wifi_mode_t mode;
    return esp_wifi_get_mode(&mode) == ESP_OK && mode == WIFI_MODE_APSTA;
}

static unsigned hw_phones(void) {
    wifi_sta_list_t list;
    return esp_wifi_ap_get_sta_list(&list) == ESP_OK ? (unsigned)list.num : 0;
}

static void serve_task(void* arg) {
    (void)arg;
    while (_serve_run)
        ws_net_poll(200);
    ws_net_close();
    _serve_alive = false;
    vTaskDelete(NULL);
}

static bool hw_serve_start(void) {
    if (_serve_alive) return false; // the last setup's task has not gone yet
    const ws_net_config_t config = {
        .address = WS_AP_ADDRESS_BYTES,
        .http_port = 80,
        .dns_port = 53,
        .host = WS_AP_ADDRESS,
        .own_network_only = true,
        .page = SETUP_PAGE_GZ,
        .page_len = SETUP_PAGE_GZ_LEN,
        .now_ms = hw_now_ms,
    };
    if (!ws_net_open(&config)) return false;
    _serve_run = true;
    _serve_alive = true;
    // On core 0, with the network tasks it serves.
    if (xTaskCreatePinnedToCore(serve_task, "wifi_setup", SERVE_STACK, NULL, 2, NULL, 0) !=
        pdPASS) {
        _serve_alive = false;
        ws_net_close();
        return false;
    }
    return true;
}

static void hw_serve_stop(void) {
    _serve_run = false; // the task closes its sockets and ends; the main task does not wait for it
}

/* ---- the station ---- */

static void hw_sta_idle(void) {
    // The setup has the station from here: no web server, no attempts by itself.
    wifi_manager_set_trial(true);
    wifi_manager_disconnect();
}

static bool hw_sta_try(const char* ssid, const char* key) {
    return wifi_manager_try_connect(ssid, key) == ESP_OK;
}

static bool hw_sta_up(char ip[WS_ADDRESS_SIZE], uint8_t* failure) {
    *failure = (uint8_t)wifi_manager_get_failure();
    if (wifi_manager_get_status() != WIFI_MANAGER_CONNECTED) return false;
    // The web server does not run yet: its port as http_server.c will choose it.
    uint16_t port = Config.use_ssl              ? https_setup_port(Config.websocket_port)
                    : Config.websocket_port > 0 ? Config.websocket_port
                                                : 80;
    ws_page_address(ip, WS_ADDRESS_SIZE, wifi_manager_get_local_ip(), Config.use_ssl, port);
    return true;
}

static void hw_sta_drop(void) {
    wifi_manager_disconnect();
}

static void hw_save(const char* ssid, const char* key) {
    strlcpy(Config.wifi_ssid, ssid, sizeof(Config.wifi_ssid));
    strlcpy(Config.wifi_key, key, sizeof(Config.wifi_key));
    Config.wifi_on = true;
    // The settings' own rule (config_defs.c): no Bluetooth beside Wi-Fi unless Bluetooth With WiFi
    // is on.
    if (!Config.force_bt_coex) Config.bt_on = false;
    config_enqueue_save(0);
    ESP_LOGI(TAG, "Network saved"); // never its name's password
}

static void hw_sta_keep(void) {
    wifi_manager_set_trial(false); // the web server and mDNS start at the next wifi_manager_tick
}

static void hw_sta_restore(void) {
    wifi_manager_set_trial(false);
    // BACK while it looked for networks: that scan's list is nobody's now.
    esp_wifi_scan_stop();
    esp_wifi_clear_ap_list();
    _scan_reported = false;
    _scan_failed = false;
    hw_scan_done();
    if (Config.wifi_on && Config.wifi_ssid[0] != '\0') {
        wifi_manager_start_connect(Config.wifi_ssid, Config.wifi_key);
    }
}

/* ---- the offer at the first start: whether it is spent (ws_offer decides when) ---- */

static bool hw_offer_spent(void) {
    nvs_handle_t nvs;
    uint8_t offered = 0;
    if (nvs_open(OFFER_NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, OFFER_NVS_KEY, &offered);
        nvs_close(nvs);
    }
    return offered != 0;
}

static void hw_offer_spend(void) {
    nvs_handle_t nvs;
    if (nvs_open(OFFER_NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) return;
    nvs_set_u8(nvs, OFFER_NVS_KEY, 1);
    nvs_commit(nvs);
    nvs_close(nvs);
}

const ws_port_t WIFI_SETUP_PORT = {
    .now_ms = hw_now_ms,
    .device = hw_device,
    .bt_stop = hw_bt_stop,
    .bt_restore = hw_bt_restore,
    .random = hw_random,
    .saved = hw_saved,
    .scan_start = hw_scan_start,
    .scan_take = hw_scan_take,
    .scan_read = hw_scan_read,
    .scan_done = hw_scan_done,
    .ap_open = hw_ap_open,
    .ap_close = hw_ap_close,
    .ap_up = hw_ap_up,
    .phones = hw_phones,
    .serve_start = hw_serve_start,
    .serve_stop = hw_serve_stop,
    .sta_idle = hw_sta_idle,
    .sta_try = hw_sta_try,
    .sta_up = hw_sta_up,
    .sta_drop = hw_sta_drop,
    .save = hw_save,
    .sta_keep = hw_sta_keep,
    .sta_restore = hw_sta_restore,
    .offer_spent = hw_offer_spent,
    .offer_spend = hw_offer_spend,
};
