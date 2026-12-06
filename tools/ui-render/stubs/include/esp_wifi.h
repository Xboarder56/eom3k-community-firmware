#pragma once
/* ESP-IDF Wi-Fi types used in project headers. */
#include <stdint.h>
typedef struct { uint8_t bssid[6]; uint8_t ssid[33]; uint8_t primary; int8_t rssi; int authmode; } wifi_ap_record_t;
#define ESP_ERR_WIFI_BASE 0x3000
#define ESP_ERR_WIFI_TIMEOUT (ESP_ERR_WIFI_BASE + 7)
#define ESP_ERR_WIFI_NOT_CONNECT (ESP_ERR_WIFI_BASE + 15)
