#include "util/wifi_setup_http.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ---- reading the request ---- */

typedef struct {
    const char* p;
    size_t len;
} span_t;

static bool span_is(span_t s, const char* text) {
    size_t n = strlen(text);
    return s.len == n && memcmp(s.p, text, n) == 0;
}

static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

// Header names are in any case.
static bool name_is(span_t s, const char* name) {
    size_t n = strlen(name);
    if (s.len != n) return false;
    for (size_t i = 0; i < n; i++) {
        if (lower(s.p[i]) != name[i]) return false;
    }
    return true;
}

// Where the head ends (after the empty line), 0 if it has not yet.
static size_t head_end(const char* req, size_t len) {
    for (size_t i = 0; i + 3 < len; i++) {
        if (req[i] == '\r' && req[i + 1] == '\n' && req[i + 2] == '\r' && req[i + 3] == '\n')
            return i + 4;
    }
    return 0;
}

typedef struct {
    span_t method, path, host, origin;
    bool has_origin;
    bool chunked;
    size_t body_len; // as the head says
    bool ok;
} head_t;

static head_t read_head(const char* req, size_t end) {
    head_t h;
    memset(&h, 0, sizeof(h));
    // Lines end with CR LF and nothing else does; no other control characters but the tab.
    for (size_t k = 0; k < end; k++) {
        unsigned char c = (unsigned char)req[k];
        if (c == '\r') {
            if (k + 1 >= end || req[k + 1] != '\n') return h;
        } else if (c == '\n') {
            if (k == 0 || req[k - 1] != '\r') return h;
        } else if ((c < 0x20 && c != '\t') || c == 0x7f) {
            return h;
        }
    }
    // The request line: METHOD SP target SP HTTP/1.x
    size_t i = 0;
    while (i < end && req[i] != ' ' && req[i] != '\r')
        i++;
    h.method = (span_t){ req, i };
    if (i == 0 || i >= end || req[i] != ' ') return h;
    size_t start = ++i;
    while (i < end && req[i] != ' ' && req[i] != '\r')
        i++;
    if (i == start || i >= end || req[i] != ' ') return h;
    // The page reads nothing from what follows a "?", and neither does the device.
    size_t stop = start;
    while (stop < i && req[stop] != '?')
        stop++;
    h.path = (span_t){ req + start, stop - start };
    if (i + 8 > end || memcmp(req + i, " HTTP/1.", 8) != 0) return h;
    while (i < end && req[i] != '\n')
        i++;
    i++;

    bool has_length = false;
    while (i < end) {
        size_t line = i;
        while (i < end && req[i] != '\r')
            i++;
        if (i + 1 >= end || req[i + 1] != '\n') return h;
        size_t line_end = i;
        i += 2;
        if (line_end == line) break; // the empty line
        size_t colon = line;
        while (colon < line_end && req[colon] != ':')
            colon++;
        if (colon == line || colon == line_end) return h;
        span_t name = { req + line, colon - line };
        size_t v = colon + 1;
        while (v < line_end && (req[v] == ' ' || req[v] == '\t'))
            v++;
        size_t ve = line_end;
        while (ve > v && (req[ve - 1] == ' ' || req[ve - 1] == '\t'))
            ve--;
        span_t value = { req + v, ve - v };
        if (name_is(name, "host")) {
            if (h.host.p != NULL) return h; // twice: which one would count?
            h.host = value;
        } else if (name_is(name, "origin")) {
            h.origin = value;
            h.has_origin = true;
        } else if (name_is(name, "transfer-encoding")) {
            h.chunked = true;
        } else if (name_is(name, "content-length")) {
            if (has_length || value.len == 0 || value.len > 6) return h;
            size_t n = 0;
            for (size_t k = 0; k < value.len; k++) {
                if (value.p[k] < '0' || value.p[k] > '9') return h;
                n = n * 10 + (size_t)(value.p[k] - '0');
            }
            h.body_len = n;
            has_length = true;
        }
    }
    h.ok = !h.chunked;
    return h;
}

ws_http_need_t ws_http_need(const char* req, size_t len) {
    size_t end = head_end(req, len);
    if (end == 0) return len >= WS_HTTP_REQ_MAX ? WS_HTTP_BAD : WS_HTTP_MORE;
    head_t h = read_head(req, end);
    if (!h.ok || h.body_len > WS_HTTP_BODY_MAX || end + h.body_len > WS_HTTP_REQ_MAX)
        return WS_HTTP_BAD;
    return len >= end + h.body_len ? WS_HTTP_READY : WS_HTTP_MORE;
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// One field of a form's body ("t=..&s=..&k=.."), decoded. False: not there, not well-formed, a NUL
// in it, or longer than `max` bytes.
static bool form_field(span_t body, char name, char* out, size_t max) {
    size_t i = 0;
    while (i < body.len) {
        size_t start = i;
        while (i < body.len && body.p[i] != '&')
            i++;
        size_t stop = i;
        i++;
        if (stop - start < 2 || body.p[start] != name || body.p[start + 1] != '=') continue;
        size_t n = 0;
        for (size_t k = start + 2; k < stop; k++) {
            char c = body.p[k];
            if (c == '+') {
                c = ' ';
            } else if (c == '%') {
                if (k + 2 >= stop) return false;
                int hi = hex_value(body.p[k + 1]);
                int lo = hex_value(body.p[k + 2]);
                if (hi < 0 || lo < 0) return false;
                c = (char)(hi * 16 + lo);
                k += 2;
            }
            if (c == '\0' || n >= max) return false;
            out[n++] = c;
        }
        out[n] = '\0';
        return true;
    }
    return false;
}

/* ---- writing the answer ---- */

typedef struct {
    char* p;
    size_t size;
    size_t len;
    bool full;
} out_t;

static void put(out_t* o, const char* text, size_t n) {
    if (o->full || n > o->size - o->len) {
        o->full = true;
        return;
    }
    memcpy(o->p + o->len, text, n);
    o->len += n;
}

static void puts_(out_t* o, const char* text) {
    put(o, text, strlen(text));
}

static void putf(out_t* o, const char* format, ...) {
    char text[96];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(text)) {
        o->full = true;
        return;
    }
    put(o, text, (size_t)n);
}

// A JSON string. The text is UTF-8 that was checked on its way in.
static void put_string(out_t* o, const char* text) {
    puts_(o, "\"");
    for (const unsigned char* c = (const unsigned char*)text; *c != '\0'; c++) {
        if (*c == '"' || *c == '\\') {
            char esc[2] = { '\\', (char)*c };
            put(o, esc, 2);
        } else if (*c < 0x20 || *c == 0x7f) {
            putf(o, "\\u%04x", (unsigned)*c);
        } else {
            put(o, (const char*)c, 1);
        }
    }
    puts_(o, "\"");
}

#define COMMON_HEAD                                                                                \
    "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n"
// The page: nothing loaded from anywhere, nothing sent anywhere but here, no frame around it.
#define PAGE_HEAD                                                                                  \
    "Content-Type: text/html; charset=utf-8\r\nContent-Encoding: gzip\r\n"                         \
    "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src "          \
    "'unsafe-inline'; "                                                                            \
    "connect-src 'self'; img-src data:; base-uri 'none'; form-action 'none'; frame-ancestors "     \
    "'none'\r\n"                                                                                   \
    "Referrer-Policy: no-referrer\r\n"

// A whole answer with a short body.
static size_t answer(
    char* out,
    size_t out_size,
    const char* status,
    const char* type,
    const char* extra,
    const char* body
) {
    int n = snprintf(
        out,
        out_size,
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n%s" COMMON_HEAD "\r\n%s",
        status,
        type,
        (unsigned)strlen(body),
        extra,
        body
    );
    return n > 0 && (size_t)n < out_size ? (size_t)n : 0;
}

static size_t answer_json(char* out, size_t out_size, const char* status, const char* body) {
    return answer(out, out_size, status, "application/json", "", body);
}

size_t ws_http_refuse(char* out, size_t out_size) {
    return answer(out, out_size, "400 Bad Request", "text/plain", "", "Bad request\n");
}

static void status_json(out_t* o, const ws_view_t* v) {
    puts_(o, "{\"state\":");
    put_string(o, ws_state_name(v->state));
    puts_(o, ",\"ap\":");
    put_string(o, v->ap_ssid);
    puts_(o, ",\"t\":");
    put_string(o, v->token);
    putf(
        o,
        ",\"phones\":%u,\"bt\":%s,\"scan\":\"%s\",\"seen\":%u,\"partial\":%s,\"networks\":[",
        (unsigned)v->phones,
        v->bt_paused ? "true" : "false",
        ws_scan_name(v->scan),
        (unsigned)v->list.seen,
        ws_list_partial(&v->list) ? "true" : "false"
    );
    for (size_t i = 0; i < v->list.count && i < WS_LIST_MAX; i++) {
        const ws_net_t* e = &v->list.entry[i];
        puts_(o, i == 0 ? "{\"ssid\":" : ",{\"ssid\":");
        put_string(o, e->ssid);
        putf(o, ",\"rssi\":%d,\"sec\":\"%s\"}", (int)e->rssi, ws_sec_name((ws_sec_t)e->sec));
    }
    // The network the device has now, which a join replaces: its name, never its password.
    puts_(o, "],\"saved\":");
    put_string(o, v->saved);
    puts_(o, ",\"ssid\":");
    put_string(o, v->ssid);
    puts_(o, ",\"failure\":");
    put_string(o, v->state == WS_FAILED ? ws_failure_name(v->failure) : "");
    puts_(o, ",\"ip\":");
    put_string(o, v->state == WS_JOINED ? v->ip : "");
    putf(o, ",\"heap_low_kb\":%u}", (unsigned)v->heap_low_kb);
}

// No early way out: how long it takes says nothing about where the two differ.
static bool same_text(const char* a, const char* b) {
    size_t n = strlen(a);
    size_t m = strlen(b);
    unsigned char diff = (unsigned char)(n != m);
    for (size_t i = 0; i < n && i < m; i++)
        diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

ws_http_reply_t ws_http_respond(
    const ws_view_t* view,
    const char* host,
    size_t page_len,
    const char* req,
    size_t len,
    char* out,
    size_t out_size,
    ws_ask_t* ask
) {
    ws_http_reply_t reply = { 0, false };
    memset(ask, 0, sizeof(*ask));
    size_t end = head_end(req, len);
    head_t h;
    memset(&h, 0, sizeof(h));
    if (end != 0) h = read_head(req, end);
    if (end == 0 || !h.ok || h.body_len > WS_HTTP_BODY_MAX || len < end + h.body_len) {
        reply.len = ws_http_refuse(out, out_size);
        return reply;
    }
    bool get = span_is(h.method, "GET");
    bool head_only = span_is(h.method, "HEAD");
    bool post = span_is(h.method, "POST");

    // The host first. Under any other name nothing is served: a phone that asks its known address
    // for its known answer is sent to the page (that opens its sign-in window), and a page from
    // elsewhere that has a name pointed at the device gets no further than this.
    char with_port[72];
    snprintf(with_port, sizeof(with_port), "%s:80", host);
    bool right_host =
        h.host.p != NULL &&
        (span_is(h.host, host) || (strchr(host, ':') == NULL && span_is(h.host, with_port)));
    if (!right_host) {
        if (get || head_only) {
            char extra[96];
            snprintf(extra, sizeof(extra), "Location: http://%s/\r\n", host);
            // With a body: an iPhone takes a redirect without one for no sign-in page at all
            // (so says Espressif's captive portal example).
            reply.len = answer(
                out,
                out_size,
                "302 Found",
                "text/plain",
                extra,
                head_only ? "" : "Open the setup page.\n"
            );
        } else {
            reply.len = answer(out, out_size, "403 Forbidden", "text/plain", "", "Forbidden\n");
        }
        return reply;
    }

    if (get || head_only) {
        if (span_is(h.path, "/")) {
            int n = snprintf(
                out,
                out_size,
                "HTTP/1.1 200 OK\r\n" PAGE_HEAD "Content-Length: %u\r\n" COMMON_HEAD "\r\n",
                (unsigned)page_len
            );
            reply.len = n > 0 && (size_t)n < out_size ? (size_t)n : 0;
            reply.page = get && reply.len != 0;
            ask->request = WS_REQ_PAGE;
            return reply;
        }
        if (span_is(h.path, "/status") && get) {
            // The body first, behind room for the head, which needs its length.
            enum { HEAD_ROOM = 192 };
            if (out_size <= HEAD_ROOM) return reply;
            out_t body = { out + HEAD_ROOM, out_size - HEAD_ROOM, 0, false };
            status_json(&body, view);
            if (body.full) {
                reply.len = answer(
                    out, out_size, "500 Internal Server Error", "text/plain", "", "Too long\n"
                );
                return reply;
            }
            char head[HEAD_ROOM];
            int n = snprintf(
                head,
                sizeof(head),
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                "%u\r\n" COMMON_HEAD "\r\n",
                (unsigned)body.len
            );
            if (n <= 0 || (size_t)n >= sizeof(head)) return reply;
            memmove(out + n, out + HEAD_ROOM, body.len);
            memcpy(out, head, (size_t)n);
            reply.len = (size_t)n + body.len;
            // This answer tells the page that it worked: the device's network may close soon.
            ask->request = view->state == WS_JOINED ? WS_REQ_READ : WS_REQ_PAGE;
            return reply;
        }
        reply.len = answer(out, out_size, "404 Not Found", "text/plain", "", "Not found\n");
        return reply;
    }
    if (!post) {
        reply.len = answer(
            out,
            out_size,
            "405 Method Not Allowed",
            "text/plain",
            "Allow: GET, POST\r\n",
            "Not allowed\n"
        );
        return reply;
    }

    bool scan = span_is(h.path, "/scan");
    bool join = span_is(h.path, "/join");
    bool stop = span_is(h.path, "/end");
    if (!scan && !join && !stop) {
        reply.len = answer(out, out_size, "404 Not Found", "text/plain", "", "Not found\n");
        return reply;
    }
    // Asked for by a page from somewhere else: refused. A browser names the origin of a POST.
    char origin[80];
    snprintf(origin, sizeof(origin), "http://%s", host);
    span_t body = { req + end, h.body_len };
    char token[WS_TOKEN_LEN + 1];
    if ((h.has_origin && !span_is(h.origin, origin)) || view->token[0] == '\0' ||
        !form_field(body, 't', token, WS_TOKEN_LEN) || !same_text(token, view->token)) {
        reply.len =
            answer_json(out, out_size, "403 Forbidden", "{\"ok\":false,\"error\":\"forbidden\"}");
        return reply;
    }
    if (stop) {
        ask->request = WS_REQ_END;
        reply.len = answer_json(out, out_size, "200 OK", "{\"ok\":true}");
        return reply;
    }
    bool open = view->state == WS_WAIT_PHONE || view->state == WS_WAIT_PAGE ||
                view->state == WS_CHOOSE || view->state == WS_FAILED;
    if (!open) {
        reply.len = answer_json(out, out_size, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
        return reply;
    }
    if (scan) {
        ask->request = WS_REQ_SCAN;
        reply.len = answer_json(out, out_size, "200 OK", "{\"ok\":true}");
        return reply;
    }
    bool has_name = form_field(body, 's', ask->ssid, WS_SSID_MAX);
    bool has_key = form_field(body, 'k', ask->key, WS_KEY_MAX);
    ws_input_t input = !has_name  ? WS_BAD_NAME
                       : !has_key ? WS_BAD_KEY
                                  : ws_check_input(ask->ssid, ask->key);
    if (input != WS_INPUT_OK) {
        memset(ask, 0, sizeof(*ask));
        reply.len = answer_json(
            out,
            out_size,
            "400 Bad Request",
            input == WS_BAD_NAME ? "{\"ok\":false,\"error\":\"bad_name\"}"
                                 : "{\"ok\":false,\"error\":\"bad_password\"}"
        );
        return reply;
    }
    // No password for a name that was heard with one, or before anything was heard at all: the
    // rules will not try it (ws_open_refusal, asked again where an attempt starts). Said here
    // as well, so that whoever asks knows at once.
    if (ask->key[0] == '\0') {
        uint8_t why = ws_open_refusal(&view->list, ask->ssid);
        if (why != WS_FAIL_NONE) {
            char body[64];
            snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}", ws_failure_name(why));
            memset(ask, 0, sizeof(*ask));
            reply.len = answer_json(out, out_size, "409 Conflict", body);
            return reply;
        }
    }
    ask->request = WS_REQ_JOIN;
    reply.len = answer_json(out, out_size, "200 OK", "{\"ok\":true}");
    return reply;
}

bool ws_http_from_ap(const uint8_t local[4], const uint8_t peer[4], const uint8_t ap[4]) {
    // The device's network is its address and the 253 others that share its first three bytes.
    return memcmp(local, ap, 4) == 0 && memcmp(peer, ap, 3) == 0 && peer[3] != ap[3] &&
           peer[3] != 0 && peer[3] != 255;
}
