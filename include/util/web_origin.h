#ifndef __util__web_origin_h
#define __util__web_origin_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Was a WebSocket opened by the device's own page? (2.1.3) Only firmware updates ask, and configSet for
 * their address: they are taken from the own page alone, so that no other web page open in a browser on
 * the same network can replace the firmware. No device dependencies: test_web_origin.c.
 *
 * A browser names the page's site in the Origin header. The own page is one whose site is where the
 * request itself went: the Host header, or what a reverse proxy says it was (X-Forwarded-Host). A page can
 * set none of the three in a WebSocket's handshake. So any name works by which the device is reached: a
 * router's, a proxy's, a forwarded port. The device's own address and name count too, whatever Host says.
 *
 * Not kept out: DNS rebinding, a foreign name pointed at the device's address (Origin and Host agree).
 *
 * Without an Origin it is no browser but a program, which could write any header it likes: allowed.
 */

typedef enum {
    WEB_ORIGIN_FOREIGN = 0, // another site, "null" (a file, a sandbox), or not an origin at all
    WEB_ORIGIN_OWN,
    WEB_ORIGIN_NONE, // no such header
} web_origin_t;

typedef struct {
    const char* host;           // Host, NULL if there was none
    const char* forwarded_host; // X-Forwarded-Host, NULL if there was none; its first entry counts
    bool https;                 // how the device's server runs
    uint16_t port;
    const char* ip;        // "192.168.1.20"; "" or NULL: none
    const char* mdns_name; // announced as <name>.local; "" or NULL: none
} web_origin_self_t;

// The longest origin: "https://", a name of 253 characters, a dot, ":65535" and the end.
#define WEB_ORIGIN_MAX 272

/**
 * `origin`: the header's text, NULL if there was none. Host and port are compared, without letter case, a
 * dot at the end, and a port that is the default of the Origin's scheme (a Host without a port, too: a
 * proxy may speak https where the device speaks http).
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
