#ifndef __util__web_origin_h
#define __util__web_origin_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Was a WebSocket opened by the device's own page? (2.1.3) Only firmware updates ask: they are taken from
 * the own page alone, so that no other web page open in a browser on the same network can replace the
 * firmware. No device dependencies: test_web_origin.c.
 *
 * A browser names the page's site in the Origin header, and a page cannot change that. It is compared with
 * what the device knows of itself, never with the Host header: under DNS rebinding a foreign name points
 * at the device, and Origin and Host are then equal.
 *
 * Without an Origin it is no browser but a program, which could write any header it likes: allowed.
 */

typedef enum {
    WEB_ORIGIN_FOREIGN = 0, // another site, "null" (a file, a sandbox), or not an origin at all
    WEB_ORIGIN_OWN,
    WEB_ORIGIN_NONE, // no such header
} web_origin_t;

typedef struct {
    bool https;
    uint16_t port;
    const char* ip;        // "192.168.1.20"; "" or NULL: none
    const char* mdns_name; // announced as <name>.local
    const char* dhcp_name; // told to the router
} web_origin_self_t;

// Room for the longest origin of our own ("https://" + 63 + ".local." + ":65535"); a longer one is
// foreign.
#define WEB_ORIGIN_MAX 96

/**
 * `origin`: the header's text, NULL if there was none. A name of ours counts only if it is a single label
 * (letters, digits, "-", "_"): the Host Name setting is open to every client, and set to "evil.example"
 * it would otherwise let that site in.
 */
web_origin_t web_origin_check(const char* origin, const web_origin_self_t* self);

#ifdef __cplusplus
}
#endif

#endif
