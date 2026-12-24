#ifndef __wifi_manager_h
#define __wifi_manager_h

#include "esp_err.h"
#include "esp_wifi.h"
#include "util/wifi_join.h"

#ifdef __cplusplus
extern "C" {
#endif

enum wifi_manager_status {
    WIFI_MANAGER_DISCONNECTED,
    WIFI_MANAGER_CONNECTED,
    WIFI_MANAGER_DISCONNECTING,
    WIFI_MANAGER_RECONNECTING,
};

typedef enum wifi_manager_status wifi_manager_status_t;

void wifi_manager_init(void);
void wifi_manager_deinit(void);
/**
 * Connect to `ssid` and wait (up to 30 s) until the link is up or the quick retries have failed.
 * Either way the device keeps trying by itself afterwards (5 s pauses doubling to 60 s) until
 * wifi_manager_disconnect. Main task: on success it starts the web server and mDNS.
 */
esp_err_t wifi_manager_connect_to_ap(const char* ssid, const char* key);
/**
 * The same without waiting: wifi_manager_tick starts the web server and mDNS once linked. If the
 * station cannot start, returns why (ESP_ERR_NO_MEM: too little heap) and tries nothing more.
 */
esp_err_t wifi_manager_start_connect(const char* ssid, const char* key);
/**
 * Main loop, every pass: starts the web server and mDNS after an IP was obtained by any path
 * (a reconnection by itself included). Does nothing otherwise.
 */
void wifi_manager_tick(void);
/**
 * WiFi Setup (system/wifi_setup_hw.c). While the trial is on, the station is wanted although Wi-Fi
 * may be off in the settings, and the web server and mDNS are not started for a link that comes up:
 * they start at the first wifi_manager_tick after it is turned off.
 */
void wifi_manager_set_trial(bool on);
/**
 * Like wifi_manager_start_connect, without stopping and starting the station: an access point that
 * is open beside it stays open. The answer is in wifi_manager_get_status / wifi_manager_get_failure.
 */
esp_err_t wifi_manager_try_connect(const char* ssid, const char* key);
void wifi_manager_disconnect(void);
wifi_manager_status_t wifi_manager_get_status(void);
/** Why the attempts of the last connect failed; WIFI_JOIN_NO_FAILURE if none has, or once linked. */
wifi_join_failure_t wifi_manager_get_failure(void);
esp_err_t wifi_manager_scan(wifi_ap_record_t* ap_info, uint16_t* count);
const char* wifi_manager_get_local_ip(void);
/**
 * The name the device announces over mDNS now, as <name>.local; "" for none. Not the Host Name setting: that
 * changes at a restart, and mDNS renames a second device of the same name (not seen on ESP-IDF 4.4, whose
 * mDNS cannot be asked). Web server's task: it is stopped before mDNS is.
 */
void wifi_manager_get_mdns_name(char name[64]);
int8_t wifi_manager_get_rssi(void);
/** Whether SNTP has set the clock since the start (WebSocket setTime is refused from then on). */
bool wifi_manager_time_synced(void);

#ifdef __cplusplus
}
#endif

#endif
