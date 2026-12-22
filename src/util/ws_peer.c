#include "util/ws_peer.h"
#include <string.h>

#include <stdio.h>

bool ws_peer_ipv4_text(const uint8_t addr[16], char* out, size_t size) {
    static const uint8_t prefix[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };
    if (size > 0) out[0] = '\0';
    for (size_t i = 0; i < sizeof(prefix); i++) {
        if (addr[i] != prefix[i]) return false;
    }
    int n = snprintf(out, size, "%u.%u.%u.%u", addr[12], addr[13], addr[14], addr[15]);
    if (n < 0 || (size_t)n >= size) {
        if (size > 0) out[0] = '\0';
        return false;
    }
    return true;
}

void ws_peer_map_ipv4(const uint8_t ipv4[4], uint8_t out[16]) {
    memset(out, 0, 10);
    out[10] = out[11] = 0xff;
    memcpy(out + 12, ipv4, 4);
}

bool ws_peer_is_self(const uint8_t peer[16], const uint8_t local[16]) {
    static const uint8_t mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };
    static const uint8_t zero[16] = { 0 };
    if (memcmp(peer, local, 16) == 0) return true;
    if (memcmp(peer, mapped, 12) == 0) return peer[12] == 127 || memcmp(peer + 12, zero, 4) == 0;
    return memcmp(peer, zero, 15) == 0 && peer[15] <= 1; // :: and ::1
}
