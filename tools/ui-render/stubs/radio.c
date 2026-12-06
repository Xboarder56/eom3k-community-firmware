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
WEAK bool action_http_wait_tls_idle(uint32_t t) { return true; }
