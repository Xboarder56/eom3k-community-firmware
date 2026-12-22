#include "util/wifi_join.h"

#include <string.h>

void wifi_join_copy(uint8_t* field, size_t size, const char* text) {
    size_t len = text != NULL ? strlen(text) : 0;
    if (len > size) len = size;
    memset(field, 0, size);
    if (len > 0) memcpy(field, text, len);
}

// By number: ESP-IDF 4.4 has no names for 210 to 212 (it reports 201 for them).
// wifi_manager.c checks the numbers that have a name in both versions.
wifi_join_failure_t wifi_join_failure(uint8_t reason, bool has_password) {
    switch (reason) {
    case 15:  // WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: WPA2, the usual answer to a wrong password
    case 202: // WIFI_REASON_AUTH_FAIL: WPA3
    case 204: // WIFI_REASON_HANDSHAKE_TIMEOUT
        return has_password ? WIFI_JOIN_WRONG_PASSWORD : WIFI_JOIN_NEEDS_PASSWORD;
    case 201: // WIFI_REASON_NO_AP_FOUND
    case 212: // WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD
        return WIFI_JOIN_NOT_FOUND;
    case 210: // WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY
    case 211: // WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD
        return has_password ? WIFI_JOIN_SECURITY : WIFI_JOIN_NEEDS_PASSWORD;
    default: return WIFI_JOIN_FAILED;
    }
}

wifi_join_failure_t wifi_join_worse(wifi_join_failure_t a, wifi_join_failure_t b) {
    return a > b ? a : b;
}

const char* wifi_join_failure_text(wifi_join_failure_t failure) {
    switch (failure) {
    case WIFI_JOIN_NOT_FOUND: return "network not found";
    case WIFI_JOIN_SECURITY: return "network without WPA2 or WPA3";
    case WIFI_JOIN_NEEDS_PASSWORD: return "the network needs a password";
    case WIFI_JOIN_WRONG_PASSWORD: return "wrong password?";
    default: return "failed";
    }
}
