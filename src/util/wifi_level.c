#include "util/wifi_level.h"

int wifi_level(bool connected, int rssi, int shown) {
    if (!connected || rssi == -1) return WIFI_LEVEL_DISCONNECTED;
    int strong = WIFI_LEVEL_STRONG_DBM - (shown >= WIFI_LEVEL_STRONG ? WIFI_LEVEL_MARGIN_DB : 0);
    int weak = WIFI_LEVEL_WEAK_DBM - (shown >= WIFI_LEVEL_WEAK ? WIFI_LEVEL_MARGIN_DB : 0);
    if (rssi >= strong) return WIFI_LEVEL_STRONG;
    return rssi >= weak ? WIFI_LEVEL_WEAK : WIFI_LEVEL_POOR;
}
