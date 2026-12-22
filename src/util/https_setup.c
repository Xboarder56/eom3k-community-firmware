#include "util/https_setup.h"

#include <string.h>

uint16_t https_setup_port(int websocket_port) {
    return websocket_port == 80 ? 443 : (uint16_t)websocket_port;
}

uint16_t https_setup_fallback_port(int websocket_port) {
    return websocket_port == 443 ? 80 : (uint16_t)websocket_port;
}

bool https_setup_is_certificate(const char* text) {
    return text != NULL && strstr(text, "-----BEGIN CERTIFICATE-----") != NULL;
}

bool https_setup_is_private_key(const char* text) {
    // "PRIVATE KEY", "RSA PRIVATE KEY", "EC PRIVATE KEY". An encrypted one needs a password that
    // nothing here has.
    return text != NULL && strstr(text, "-----BEGIN ") != NULL &&
           strstr(text, "PRIVATE KEY-----") != NULL && strstr(text, "ENCRYPTED") == NULL;
}
