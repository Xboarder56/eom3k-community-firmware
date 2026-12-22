/**
 * Peer addresses for clientList (src/util/ws_peer.c): IPv4 clients arrive IPv4-mapped.
 */
#include "../../src/util/ws_peer.c"

#include <string.h>
#include <unity.h>

void test_ws_peer_ipv4_mapped_is_shown_as_ipv4(void) {
    const uint8_t mapped[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 192, 0, 2, 17 };
    const uint8_t top[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 255, 255, 255, 255 };
    char out[16];
    TEST_ASSERT_TRUE(ws_peer_ipv4_text(mapped, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("192.0.2.17", out);
    TEST_ASSERT_TRUE(ws_peer_ipv4_text(top, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("255.255.255.255", out);
}

void test_ws_peer_other_ipv6_is_left_to_inet_ntop(void) {
    const uint8_t v6[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    const uint8_t compat[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 192, 0, 2, 1 };
    const uint8_t almost[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 192, 0, 2, 1 };
    char out[16] = "x";
    TEST_ASSERT_FALSE(ws_peer_ipv4_text(v6, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_FALSE(ws_peer_ipv4_text(compat, out, sizeof(out)));
    TEST_ASSERT_FALSE(ws_peer_ipv4_text(almost, out, sizeof(out)));
}

void test_ws_peer_too_small_a_buffer_is_refused(void) {
    const uint8_t top[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 255, 255, 255, 255 };
    char out[15];
    TEST_ASSERT_FALSE(ws_peer_ipv4_text(top, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("", out);
}

static bool _self4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    const uint8_t own[4] = { 192, 168, 1, 20 }, from[4] = { a, b, c, d };
    uint8_t peer[16], local[16];
    ws_peer_map_ipv4(own, local);
    ws_peer_map_ipv4(from, peer);
    return ws_peer_is_self(peer, local);
}

void test_ws_peer_self(void) {
    TEST_ASSERT_TRUE(_self4(192, 168, 1, 20));
    TEST_ASSERT_TRUE(_self4(127, 0, 0, 1));
    TEST_ASSERT_TRUE(_self4(127, 255, 1, 2));
    TEST_ASSERT_TRUE(_self4(0, 0, 0, 0));
    TEST_ASSERT_FALSE(_self4(192, 168, 1, 2));
    TEST_ASSERT_FALSE(_self4(192, 168, 1, 21));
    TEST_ASSERT_FALSE(_self4(126, 0, 0, 1));
    TEST_ASSERT_FALSE(_self4(128, 0, 0, 1));
    TEST_ASSERT_FALSE(_self4(0, 0, 0, 1));
    TEST_ASSERT_FALSE(_self4(10, 127, 0, 1));
    // IPv6: ::1, ::, the same address at both ends, others.
    uint8_t peer[16] = { [15] = 1 }, local[16] = { 0xfe, 0x80, [15] = 9 };
    TEST_ASSERT_TRUE(ws_peer_is_self(peer, local));
    peer[15] = 0;
    TEST_ASSERT_TRUE(ws_peer_is_self(peer, local));
    peer[15] = 2;
    TEST_ASSERT_FALSE(ws_peer_is_self(peer, local));
    TEST_ASSERT_TRUE(ws_peer_is_self(local, local));
    memcpy(peer, local, 16);
    peer[15] = 1; // fe80::1
    TEST_ASSERT_FALSE(ws_peer_is_self(peer, local));
}
