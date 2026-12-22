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
    const char* mdns_name; // announced as <name>.local; "" or NULL: none
} web_origin_self_t;

// Room for the longest origin of our own ("https://" + 63 + ".local." + ":65535"); a longer one is
// foreign.
#define WEB_ORIGIN_MAX 96

/**
 * `origin`: the header's text, NULL if there was none. Ours are the IP address and <name>.local, nothing
 * else. Any client can change the Host Name, and a name without .local is resolved by DNS, where it can be
 * somebody's site; .local is resolved on the local network only. The name must be a single label (letters,
 * digits, "-", "_").
 */
web_origin_t web_origin_check(const char* origin, const web_origin_self_t* self);

/**
 * May the client at `peer` (its IP address) update the firmware? The own page and programs may, but never the
 * device itself: a plugin, which any web page can install, could open a WebSocket to the device it
 * runs on with http_request, and would come without an Origin.
 */
bool web_origin_may_update(const char* origin, const char* peer, const web_origin_self_t* self);

#ifdef __cplusplus
}
#endif

#endif
