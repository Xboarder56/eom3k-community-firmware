#include "wifi_manager.h"
#include "config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include "mdns.h"
#include "nvs_flash.h"
#include "esp_idf_version.h"
#if ESP_IDF_VERSION_MAJOR >= 5
#include "esp_sntp.h"
#else
#include "sntp.h"
#endif
#include "system/http_server.h"
#include "esp_timer.h"
#include "util/wifi_backoff.h"
#include "util/wifi_join.h"
#include <stdbool.h>
#include <string.h>

static const char* TAG = "wifi_manager";

static EventGroupHandle_t s_wifi_event_group;
// Quick retries made since the link was last up (or since a connect was asked for).
static int s_retry_num = 0;
static char s_wifi_ip_addr_str[20] = "";
static bool s_initialized = false;
static wifi_manager_status_t s_wifi_status = WIFI_MANAGER_DISCONNECTED;
static bool s_mdns_running = false;
#if ESP_IDF_VERSION_MAJOR < 5
static char s_mdns_name[64]; // its mDNS cannot be asked for its name
#endif
// Set once SNTP has set the clock; it stays set (SNTP keeps it right from then on).
static volatile bool s_time_synced = false;

static void _on_time_sync(struct timeval* tv) {
    s_time_synced = true;
}

bool wifi_manager_time_synced(void) {
    return s_time_synced;
}

#define WIFI_MAX_CONNECTION_RETRY 5

// How long wifi_manager_connect_to_ap waits for the quick retries to succeed or fail. They take a
// few seconds each when the network is missing (a full scan); the attempts go on after a timeout.
#define WIFI_CONNECT_WAIT_MS 30000

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1

// Reconnecting by itself. After a drop, the station retries WIFI_MAX_CONNECTION_RETRY times at
// once; after that, one attempt after each pause of wifi_backoff_delay_ms (5 s doubling to 60 s),
// from s_retry_timer, for as long as a connection is wanted and Wi-Fi is on. A connect asked for
// (wifi_manager_start_connect) wants one; wifi_manager_disconnect (menu Disconnect, Wi-Fi off)
// does not. The pauses keep the scans gentle on Bluetooth when both radios are on.
static volatile bool s_want_connected = false;
static esp_timer_handle_t s_retry_timer = NULL;
static uint32_t s_backoff_step = 0;
static uint32_t s_backoff_logged_ms = 0; // the pause last logged: one line per new pause
// The most telling failure of an attempt since a connect was asked for or the link was last up
// (util/wifi_join.h). Written on the event task, except where a connect clears it.
static volatile wifi_join_failure_t s_failure = WIFI_JOIN_NO_FAILURE;
// WiFi Setup has the station (system/wifi_setup_hw.c): it tries a network before anything is
// saved, so the station is wanted although Wi-Fi may be off in the settings, and the web server
// and mDNS wait until the setup has closed its own network.
static volatile bool s_trial = false;
#define wifi_wanted() (Config.wifi_on || s_trial)

// A password was given for the network asked for: only WPA2 or WPA3 will do then.
static volatile bool s_has_password = false;

// util/wifi_join.c knows the driver's reasons by number.
_Static_assert(
    WIFI_AUTH_OPEN < WIFI_AUTH_WPA2_PSK && WIFI_AUTH_WEP < WIFI_AUTH_WPA2_PSK &&
        WIFI_AUTH_WPA_PSK < WIFI_AUTH_WPA2_PSK && WIFI_AUTH_WPA3_PSK > WIFI_AUTH_WPA2_PSK,
    "the modes below WPA2 are the weaker ones"
);
_Static_assert(
    WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT == 15 && WIFI_REASON_NO_AP_FOUND == 201 &&
        WIFI_REASON_AUTH_FAIL == 202 && WIFI_REASON_HANDSHAKE_TIMEOUT == 204,
    "wifi_join_failure() has the driver's reason codes"
);
#if ESP_IDF_VERSION_MAJOR >= 6
_Static_assert(
    WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY == 210 &&
        WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD == 211 &&
        WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD == 212,
    "wifi_join_failure() has the driver's reason codes"
);
#endif
// Set between the esp_wifi_stop() of a connect and the station's next start: the disconnection
// that stop reports is not a drop to retry.
static volatile bool s_restarting = false;
// An IP was obtained and the web server and mDNS have not been started for it yet. They are
// started on the main task (wifi_manager_tick), never in the event handler: the event task's
// stack is small, the HTTPS server reads the card, and mDNS registers event handlers.
static volatile bool s_services_pending = false;

static void schedule_retry(void) {
    uint32_t delay_ms = wifi_backoff_delay_ms(s_backoff_step);
    if (s_backoff_step < UINT32_MAX) s_backoff_step++;

    if (delay_ms != s_backoff_logged_ms) {
        s_backoff_logged_ms = delay_ms;
        ESP_LOGW(TAG, "WiFi not connected; trying again every %u s", (unsigned)(delay_ms / 1000));
    }

    esp_timer_stop(s_retry_timer); // not running is fine
    esp_err_t err = esp_timer_start_once(s_retry_timer, (uint64_t)delay_ms * 1000);
    if (err != ESP_OK) ESP_LOGE(TAG, "WiFi retry timer: %s", esp_err_to_name(err));
}

// esp_timer task: one more connection attempt. A failed attempt reports a disconnection, which
// schedules the next one.
static void on_retry_timer(void* arg) {
    (void)arg;
    // A connect restarting the station (s_restarting) makes its own attempts.
    if (!s_want_connected || !wifi_wanted() || s_restarting ||
        s_wifi_status == WIFI_MANAGER_CONNECTED || s_wifi_status == WIFI_MANAGER_DISCONNECTING) {
        return;
    }

    s_wifi_status = WIFI_MANAGER_RECONNECTING;
    esp_err_t err = esp_wifi_connect();
    if (!s_want_connected) {
        // A disconnect (main task, menu Disconnect or Wi-Fi off) came between the check above and
        // the attempt: undo it. Should it still get through, the link is dropped when it comes up
        // (drop_unwanted_link).
        s_wifi_status = err == ESP_OK ? WIFI_MANAGER_DISCONNECTING : WIFI_MANAGER_DISCONNECTED;
        esp_wifi_disconnect();
        return;
    }
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "WiFi retry not started: %s", esp_err_to_name(err));
        // A connect restarting the station meanwhile makes its own attempts.
        if (s_restarting) return;
        // No disconnection will follow to schedule the next attempt: schedule it here.
        s_wifi_status = WIFI_MANAGER_DISCONNECTED;
        schedule_retry();
    }
}

// A link that came up although none is wanted any more (wifi_manager_disconnect raced an attempt
// already under way, from the retry timer or a quick retry): dropped, with no web server or mDNS.
// Its disconnection then reports DISCONNECTED. Event task.
static bool drop_unwanted_link(void) {
    if (s_want_connected) return false;
    ESP_LOGI(TAG, "WiFi link up after a disconnect was asked for: dropping it");
    s_wifi_status = WIFI_MANAGER_DISCONNECTING;
    esp_wifi_disconnect();
    return true;
}

static void
event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            s_restarting = false;

            wifi_config_t config = { 0 };
            esp_wifi_get_config(WIFI_IF_STA, &config);

            if (config.sta.ssid[0] != '\0' && wifi_wanted() && s_want_connected) {
                // A name of 32 bytes has no NUL, and the password follows it in the struct.
                ESP_LOGI(
                    TAG, "Auto-connect WiFi to: %.*s", (int)sizeof(config.sta.ssid),
                    (const char*)config.sta.ssid
                );
                esp_wifi_connect();
            }
        } else if (event_id == WIFI_EVENT_STA_CONNECTED) {
            if (drop_unwanted_link()) return;
            // The driver is told to take nothing weaker (threshold.authmode). Should it ever do
            // so all the same, an open network of the same name must not get the device: leave
            // before it asks for an address. The disconnection counts as a failed attempt.
            wifi_auth_mode_t mode = ((wifi_event_sta_connected_t*)event_data)->authmode;
            if (s_has_password && mode < WIFI_AUTH_WPA2_PSK) {
                ESP_LOGE(TAG, "WiFi link without WPA2 or WPA3 (mode %d): dropping it", (int)mode);
                s_failure = wifi_join_worse(s_failure, WIFI_JOIN_SECURITY);
                esp_wifi_disconnect();
                return;
            }
            s_failure = WIFI_JOIN_NO_FAILURE;
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            // mDNS stays up: it follows the link through its own WIFI_EVENT/IP_EVENT handler and
            // announces again on the next IP. Never mdns_free() here. This runs on the event loop
            // while it walks the WIFI_EVENT handlers, and ESP-IDF 4.4's loop has already read the
            // next node, mDNS's own handler, which mdns_free() frees: the loop then called freed
            // memory and the device halted on every Wi-Fi drop with mDNS on, a restart included
            // (esp_wifi_stop). ESP-IDF 5+ defers such removals. A requested disconnect
            // (wifi_manager_disconnect) still stops mDNS, outside the loop.
            xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);

            if (s_restarting) {
                // Reported by the esp_wifi_stop() of a connect, which starts the station again.
                return;
            } else if (s_wifi_status == WIFI_MANAGER_DISCONNECTING || !s_want_connected ||
                       !wifi_wanted()) {
                s_wifi_status = WIFI_MANAGER_DISCONNECTED;
                return;
            }

            uint8_t reason = ((wifi_event_sta_disconnected_t*)event_data)->reason;
            wifi_join_failure_t failure = wifi_join_failure(reason, s_has_password);
            s_failure = wifi_join_worse(s_failure, failure);

            if (s_retry_num < WIFI_MAX_CONNECTION_RETRY) {
                s_wifi_status = WIFI_MANAGER_RECONNECTING;
                esp_wifi_connect();
                s_retry_num++;
                ESP_LOGI(
                    TAG, "WiFi Disconnected (%s, reason %u), Retrying (attempt %d)",
                    wifi_join_failure_text(failure), (unsigned)reason, s_retry_num
                );
            } else {
                // The quick retries are used up: tell a waiting connect, and go on trying after
                // ever longer pauses (each failed attempt lands here again).
                s_wifi_status = WIFI_MANAGER_DISCONNECTED;
                xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
                if (s_backoff_step == 0) {
                    ESP_LOGW(
                        TAG, "WiFi Disconnected (%s, reason %u), exceeded retry limit.",
                        wifi_join_failure_text(failure), (unsigned)reason
                    );
                }
                schedule_retry();
            }
        }
    } else if (event_base == IP_EVENT) {
        if (event_id == IP_EVENT_STA_GOT_IP) {
            // Not CONNECTED, and no web server or mDNS, for a link no one wants.
            if (drop_unwanted_link()) return;
            ip_event_got_ip_t* event = (ip_event_got_ip_t*)event_data;
            snprintf(s_wifi_ip_addr_str, 20, IPSTR, IP2STR(&event->ip_info.ip));
            ESP_LOGI(TAG, "Got IP: %s", s_wifi_ip_addr_str);
            s_retry_num = 0;
            s_backoff_step = 0;
            s_backoff_logged_ms = 0;
            esp_timer_stop(s_retry_timer); // not running is fine
            xEventGroupClearBits(s_wifi_event_group, WIFI_FAIL_BIT);
            xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
            s_wifi_status = WIFI_MANAGER_CONNECTED;
            // However the link came about (a connect, a quick retry, a retry after a pause), the
            // web server and mDNS are started for it: wifi_manager_tick on the main task.
            s_services_pending = true;
        }
    }
}

void wifi_manager_init(void) {
    if (s_initialized) return;

    s_wifi_event_group = xEventGroupCreate();

    const esp_timer_create_args_t retry_timer_args = {
        .callback = on_retry_timer,
        .name = "wifi_retry",
    };
    ESP_ERROR_CHECK(esp_timer_create(&retry_timer_args, &s_retry_timer));

    ESP_ERROR_CHECK(esp_netif_init());

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, &instance_any_id
    ));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL, &instance_got_ip
    ));

    // Don't save WiFi creds.
    esp_wifi_set_storage(WIFI_STORAGE_RAM);

    // initialize wifi with default config
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    // Use Internet Time
#if ESP_IDF_VERSION_MAJOR >= 5
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    sntp_set_time_sync_notification_cb(_on_time_sync);
    esp_sntp_init();
#else
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, "pool.ntp.org");
    sntp_set_time_sync_notification_cb(_on_time_sync);
    sntp_init();
#endif

    s_initialized = true;
}

/** @todo Pelase actually implement me for the love of Yusuke Kitagawa. */
void wifi_manager_deinit(void) {
    wifi_manager_disconnect();
}

// Main task: start the web server and mDNS for the IP just obtained, if they are not running.
// Each is tried once per IP: a server that cannot start (a missing HTTPS certificate) is not
// retried on every pass of the main loop.
static void start_services(void) {
    s_services_pending = false;
    if (!s_want_connected || s_wifi_status != WIFI_MANAGER_CONNECTED) return;

    // Ask the time server now that there is a network. SNTP is started with Wi-Fi itself
    // (wifi_manager_init), before any link: its first request then finds no network, and it asks
    // again only after 15 s, 30 s, 60 s, 120 s and then every 150 s, however soon the link came.
    // Started afresh it asks within 5 s (the delay lwIP draws for a first request). Only while the
    // clock is not set: from then on SNTP keeps it right by itself. The restart is handed to lwIP's
    // task and not waited for.
    if (!s_time_synced) {
#if ESP_IDF_VERSION_MAJOR >= 5
        esp_sntp_restart();
#else
        sntp_restart();
#endif
    }

    if (!s_mdns_running && Config.mdns_enabled && Config.hostname[0] != '\0') {
        esp_err_t mdns_err = mdns_init();
        if (mdns_err == ESP_OK) {
            mdns_hostname_set(Config.hostname);
            mdns_instance_name_set(Config.bt_display_name);
#if ESP_IDF_VERSION_MAJOR < 5
            strlcpy(s_mdns_name, Config.hostname, sizeof(s_mdns_name));
#endif
            s_mdns_running = true;
            ESP_LOGI(TAG, "mDNS started: %s.local", Config.hostname);
        } else {
            ESP_LOGE(TAG, "mDNS init failed: %s", esp_err_to_name(mdns_err));
        }
    }

    if (Config.websocket_port > 0) {
        // Keep the device usable (UI, edging, BLE) if the server cannot start, e.g. a
        // missing HTTPS certificate: aborting here halted the device on the boot screen.
        // http_server_connect does nothing if the server already runs (it is kept across drops).
        if (http_server_connect() != ESP_OK) {
            ESP_LOGE(TAG, "Web server failed to start; continuing without it.");
        }
    }
}

void wifi_manager_set_trial(bool on) {
    s_trial = on;
}

void wifi_manager_tick(void) {
    // Not while WiFi Setup has its own network open: they start when it has closed it.
    if (s_services_pending && !s_trial) start_services();
}

// What the station is given for a network. Without a password: an open network. With one: WPA2
// or WPA3, never anything weaker of the same name (WEP and WPA1 are not supported).
static wifi_config_t station_config(const char* ssid, const char* key, bool has_password) {
    wifi_config_t wifi_config = {
        .sta = {
            // Listen on every channel, then join the strongest access point of that name. The
            // default (WIFI_FAST_SCAN) joins the first one found, starting on the channel last
            // used: after a drop it went back to the same access point, however far away.
            // The driver spends up to 120 ms on a channel, so this makes an attempt that succeeds
            // up to 2 s longer (4.4: 13 channels; 6.1: 11, and 12 and 13 passively, 360 ms each).
            // An attempt that finds nothing goes over all channels either way: the radio time the
            // retries take from Bluetooth while a network is away is the same.
            .scan_method = WIFI_ALL_CHANNEL_SCAN,
            .sort_method = WIFI_CONNECT_AP_BY_SIGNAL,
            .threshold.rssi = -127, // any signal
            .threshold.authmode = has_password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
            .pmf_cfg = {
                .capable = true,
                .required = false,
            },
        },
    };

    wifi_join_copy(wifi_config.sta.ssid, sizeof(wifi_config.sta.ssid), ssid);
    wifi_join_copy(wifi_config.sta.password, sizeof(wifi_config.sta.password), key);
    return wifi_config;
}

esp_err_t wifi_manager_start_connect(const char* ssid, const char* key) {
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    if (ssid == NULL || ssid[0] == '\0') {
        ESP_LOGW(TAG, "Connecting to AP requires SSID. Aborting.");
        return ESP_ERR_INVALID_ARG;
    }

    bool has_password = key != NULL && key[0] != '\0';
    wifi_config_t wifi_config = station_config(ssid, key, has_password);

    // A fresh start: no pause running, all quick retries left, no answer from an earlier attempt
    // (the menu's Connect used to see the failure bit of the boot's attempt and give up at once).
    esp_timer_stop(s_retry_timer); // not running is fine
    s_want_connected = true;
    s_retry_num = 0;
    s_backoff_step = 0;
    s_backoff_logged_ms = 0;
    s_wifi_status = WIFI_MANAGER_RECONNECTING;

    s_restarting = true; // cleared by the station's start event
    esp_wifi_stop();
    s_failure = WIFI_JOIN_NO_FAILURE;
    s_has_password = has_password;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    // Reachable from the menu's Wi-Fi On (no restart), so not ESP_ERROR_CHECK: with too little heap
    // the start fails (ESP_ERR_NO_MEM), and an abort there halted the device. The station stays
    // stopped, no attempt is made, and the caller says why.
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err == ESP_OK) err = esp_wifi_start(); // its start event connects
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WiFi could not start: %s", esp_err_to_name(err));
        s_want_connected = false;
        s_restarting = false; // no start event will clear it
        s_wifi_status = WIFI_MANAGER_DISCONNECTED;
        return err;
    }

    ESP_LOGI(TAG, "Connecting to WiFi: \"%s\"", ssid);
    return ESP_OK;
}

esp_err_t wifi_manager_try_connect(const char* ssid, const char* key) {
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    if (ssid == NULL || ssid[0] == '\0') return ESP_ERR_INVALID_ARG;

    bool has_password = key != NULL && key[0] != '\0';
    wifi_config_t wifi_config = station_config(ssid, key, has_password);

    // As wifi_manager_start_connect, but the station is not stopped and started: that would take
    // WiFi Setup's own network down with it, and the phone that is on it.
    esp_timer_stop(s_retry_timer); // not running is fine
    s_want_connected = true;
    s_retry_num = 0;
    s_backoff_step = 0;
    s_backoff_logged_ms = 0;
    s_failure = WIFI_JOIN_NO_FAILURE;
    s_has_password = has_password;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    s_wifi_status = WIFI_MANAGER_RECONNECTING;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err == ESP_OK) err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WiFi attempt not started: %s", esp_err_to_name(err));
        s_want_connected = false;
        s_wifi_status = WIFI_MANAGER_DISCONNECTED;
    }
    return err;
}

esp_err_t wifi_manager_connect_to_ap(const char* ssid, const char* key) {
    esp_err_t err = wifi_manager_start_connect(ssid, key);
    if (err != ESP_OK) return err;

    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(WIFI_CONNECT_WAIT_MS)
    );

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "Connected to AP.");
        start_services();
        return ESP_OK;
    } else if (bits & WIFI_FAIL_BIT) {
        ESP_LOGE(TAG, "Connection failure, check other logs. Retrying in the background.");
        return ESP_FAIL;
    } else {
        ESP_LOGE(TAG, "No connection yet; still trying in the background.");
        return ESP_ERR_TIMEOUT;
    }
}

/**
 * Scan for WiFi networks and populate a buffer. *count should initially contain the maximum number
 * of networks to scan. After this function returns, it will contain the number of networks found.
 */
esp_err_t wifi_manager_scan(wifi_ap_record_t* ap_info, uint16_t* count) {
    esp_err_t err = ESP_OK;
    uint16_t len = *count;
    uint16_t ap_count = 0;
    memset(ap_info, 0, sizeof(wifi_ap_record_t) * len);

    // Start a blocking scan:
    err = esp_wifi_scan_start(NULL, true);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_wifi_scan_get_ap_records(count, ap_info);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_wifi_scan_get_ap_num(&ap_count);
    if (err != ESP_OK) {
        return err;
    }

    if (ap_count < *count) {
        *count = ap_count;
    }
    return err;
}

void wifi_manager_disconnect(void) {
    // Asked for (menu Disconnect, Wi-Fi off): no more attempts until a connect is asked for.
    s_want_connected = false;
    s_services_pending = false;
    if (s_retry_timer != NULL) esp_timer_stop(s_retry_timer); // not running is fine
    // Only a station that is linked or trying reports the disconnection that ends DISCONNECTING.
    s_wifi_status = s_wifi_status == WIFI_MANAGER_DISCONNECTED ? WIFI_MANAGER_DISCONNECTED
                                                              : WIFI_MANAGER_DISCONNECTING;
    http_server_disconnect();
    if (s_mdns_running) {
        mdns_free();
        s_mdns_running = false;
        ESP_LOGI(TAG, "mDNS stopped (disconnect request)");
    }
    esp_wifi_disconnect();
}

wifi_join_failure_t wifi_manager_get_failure(void) {
    return s_failure;
}

wifi_manager_status_t wifi_manager_get_status(void) {
    return s_wifi_status;
}

int8_t wifi_manager_get_rssi(void) {
    wifi_ap_record_t ap;
    // Not associated (e.g. the link just dropped): no valid record, report -1 like before.
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return -1;
    return ap.rssi;
}

const char* wifi_manager_get_local_ip(void) {
    return s_wifi_ip_addr_str;
}

void wifi_manager_get_mdns_name(char name[64]) {
    name[0] = '\0';
    if (!s_mdns_running) return;
#if ESP_IDF_VERSION_MAJOR < 5
    strlcpy(name, s_mdns_name, 64);
#else
    if (mdns_hostname_get(name) != ESP_OK) name[0] = '\0';
#endif
}
