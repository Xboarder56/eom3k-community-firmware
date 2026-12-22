#ifndef __util__wifi_join_h
#define __util__wifi_join_h

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Joining a Wi-Fi network (wifi_manager.c): what the driver is given, and what its reason for a
 * failed attempt means to the user. No dependencies, so the native tests build this file as it is.
 */

/**
 * Copy `text` into a fixed field of the driver's configuration (ssid[32], password[64]). The rest
 * is zeroed. A text that fills the field has no NUL after it: a name may have 32 bytes and a
 * key 64 hex digits, and the driver takes them that way.
 */
void wifi_join_copy(uint8_t* field, size_t size, const char* text);

/** Why no connection came about, the more telling the higher. */
typedef enum {
    WIFI_JOIN_NO_FAILURE,
    WIFI_JOIN_FAILED,         // anything not listed below
    WIFI_JOIN_NOT_FOUND,      // no network of that name
    WIFI_JOIN_SECURITY,       // found, but without WPA2 or WPA3 (told apart by ESP-IDF 6.1 only)
    WIFI_JOIN_NEEDS_PASSWORD, // no password is set, but the network has one
    WIFI_JOIN_WRONG_PASSWORD, // the network and the device could not agree on the key
} wifi_join_failure_t;

/**
 * What the driver's reason code (wifi_err_reason_t of its disconnected event) means.
 * has_password: one was given; without one the device looks for an open network.
 */
wifi_join_failure_t wifi_join_failure(uint8_t reason, bool has_password);

/** The more telling of two failures: a connect makes several attempts, which can fail differently. */
wifi_join_failure_t wifi_join_worse(wifi_join_failure_t a, wifi_join_failure_t b);

/** For the log. */
const char* wifi_join_failure_text(wifi_join_failure_t failure);

#ifdef __cplusplus
}
#endif

#endif
