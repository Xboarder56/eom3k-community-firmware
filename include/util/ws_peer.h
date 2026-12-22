#ifndef __util__ws_peer_h
#define __util__ws_peer_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * The WebSocket server listens on an IPv6 socket that also takes IPv4 (lwIP dual stack), so
 * getpeername gives an IPv4 client as the IPv4-mapped address ::ffff:a.b.c.d. No dependencies, so
 * the native tests build this file as it is.
 *
 * Writes "a.b.c.d" for such an address (`addr` is the 16 bytes of the IPv6 address, network
 * order).
 * @return false, with `out` left empty, if `addr` is not IPv4-mapped or `out` is too small (16
 *         bytes always suffice).
 */
bool ws_peer_ipv4_text(const uint8_t addr[16], char* out, size_t size);

/** An IPv4 address (4 bytes, network order) as the IPv4-mapped IPv6 one. */
void ws_peer_map_ipv4(const uint8_t ipv4[4], uint8_t out[16]);

/**
 * Does the connection come from the device itself? `peer` and `local`: the two ends of its socket, as 16
 * bytes each (IPv4 mapped). True for 127.0.0.0/8, ::1, 0.0.0.0, :: and when both ends have the same address.
 */
bool ws_peer_is_self(const uint8_t peer[16], const uint8_t local[16]);

#ifdef __cplusplus
}
#endif

#endif
