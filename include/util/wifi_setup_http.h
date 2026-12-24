#ifndef __util__wifi_setup_http_h
#define __util__wifi_setup_http_h

/**
 * WiFi Setup: what the device answers on its own network, bytes in and bytes out. Plain
 * C, no sockets: system/wifi_setup_net.c carries the bytes, and the tests call this directly.
 *
 * It serves the setup and nothing else:
 *   GET  /        the page (web/setup/index.html, gzip)
 *   GET  /status  how things are, as JSON: the list of networks, the attempt, how it ended
 *   POST /scan    look for networks again           body: t=<token>
 *   POST /join    try a network                     body: t=<token>&s=<name>&k=<password>
 *   POST /end     end the setup                     body: t=<token>
 * A request for any other host gets a redirect to the page: that is what makes a phone open its
 * sign-in window (it asks a known address for a known answer and gets this instead). The password
 * that is sent in is never sent out again, and nothing here logs.
 *
 * Against a web site in the phone's browser that tries to use the setup from outside: a change
 * needs the token, which only the page itself can read (/status, same origin); a request that names
 * another origin is refused; and a request under another host name never reaches the handlers, so
 * a name that is pointed at the device gets nothing.
 */

#include "util/wifi_setup_core.h"
#include <stdbool.h>
#include <stddef.h>

#define WS_HTTP_REQ_MAX 2048 // a whole request, head and body
#define WS_HTTP_BODY_MAX 512
#define WS_HTTP_OUT_MAX 4096

typedef enum { WS_HTTP_MORE = 0, WS_HTTP_READY, WS_HTTP_BAD } ws_http_need_t;

// Is the request complete, with `len` bytes received? BAD: it never will be (too long, or not
// HTTP).
ws_http_need_t ws_http_need(const char* req, size_t len);

typedef struct {
    size_t len; // bytes written to `out`: the head, and the body unless `page`
    bool page;  // the page's bytes follow the head
} ws_http_reply_t;

/**
 * The answer to one complete request. `host` is the device's address as a browser writes it
 * ("192.168.71.1"); `page_len` the size of the page as it is sent. `out` holds WS_HTTP_OUT_MAX.
 * `ask` is what the main task is to do about it (ws_ask_t, util/wifi_setup_core.h: the same
 * request whichever way it came in).
 */
ws_http_reply_t ws_http_respond(
    const ws_view_t* view,
    const char* host,
    size_t page_len,
    const char* req,
    size_t len,
    char* out,
    size_t out_size,
    ws_ask_t* ask
);

// The answer to a request that ws_http_need() called BAD.
size_t ws_http_refuse(char* out, size_t out_size);

// Did a connection come over the device's own network? Its own end must be the device's address
// there, and the other end an address of that network (addresses as four bytes).
bool ws_http_from_ap(const uint8_t local[4], const uint8_t peer[4], const uint8_t ap[4]);

#endif
