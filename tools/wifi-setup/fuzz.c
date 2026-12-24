/**
 * WiFi Setup's readers under the address and undefined-behaviour checkers: the page's requests
 * (src/util/wifi_setup_http.c), the name questions (src/util/dns_catch.c) and the QR encoder
 * (src/util/qr_small.c) are given a few hundred thousand inputs that are broken in every way a
 * random number can break them. Each input has its own block of exactly its size, so one byte
 * read or written past it stops the program. Built and run by tools/wifi-setup/check.sh.
 */
#include "util/dns_catch.h"
#include "util/qr_small.h"
#include "util/wifi_setup_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t seed = 71;
static uint32_t rnd(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

#define HOST "Host: 192.168.71.1\r\n"
#define TOKEN "t=abcdefgh2345"
static const char JOIN[] = "POST /join HTTP/1.1\r\n" HOST "Origin: http://192.168.71.1\r\n"
                           "Content-Length: 46\r\n\r\n" TOKEN "&s=Caf%C3%A9&k=correct+horse%21";
static const char* GOOD[] = {
    "GET / HTTP/1.1\r\n" HOST "User-Agent: x\r\nAccept: */*\r\n\r\n",
    "GET /status HTTP/1.1\r\n" HOST "\r\n",
    "GET /generate_204 HTTP/1.1\r\nHost: connectivitycheck.gstatic.com\r\n\r\n",
    JOIN,
    "POST /scan HTTP/1.1\r\n" HOST "Content-Length: 14\r\n\r\n" TOKEN,
    "POST /end HTTP/1.1\r\n" HOST "Content-Length: 14\r\n\r\n" TOKEN,
};

int main(void) {
    ws_view_t view;
    memset(&view, 0, sizeof(view));
    snprintf(view.ap_ssid, sizeof(view.ap_ssid), "EOM-7K4Q");
    snprintf(view.token, sizeof(view.token), "abcdefgh2345");
    ws_list_renew(&view.list); // as after a scan
    for (int i = 0; i < WS_LIST_MAX; i++) {
        uint8_t name[32];
        for (size_t k = 0; k < sizeof(name); k++)
            name[k] = (uint8_t)(1 + rnd() % 127);
        ws_list_add(&view.list, name, sizeof(name), (int8_t)(-30 - i), WS_SEC_PSK, 1);
    }
    long asked = 0, joins = 0, answers = 0;
    for (int round = 0; round < 300000; round++) {
        view.state = (ws_state_t)(rnd() % 9);
        const char* good = GOOD[rnd() % (sizeof(GOOD) / sizeof(GOOD[0]))];
        size_t len = strlen(good);
        size_t n = len;
        int kind = (int)(rnd() % 6);
        if (kind == 0) n = rnd() % (len + 1);  // cut short
        if (kind == 1) n = rnd() % 400;        // nothing but noise
        if (kind == 5) n = len + rnd() % 2200; // far too long
        char* req = malloc(n ? n : 1);
        for (size_t i = 0; i < n; i++)
            req[i] = i < len && kind != 1 ? good[i] : (char)rnd();
        if (kind == 2 || kind == 3) {
            for (int c = (int)(1 + rnd() % 4); c > 0; c--)
                req[rnd() % n] = (char)rnd();
        }
        size_t room = kind == 4 ? rnd() % 300 : WS_HTTP_OUT_MAX;
        char* out = malloc(room ? room : 1);
        ws_ask_t ask;
        ws_http_need_t need = ws_http_need(req, n);
        ws_http_reply_t reply =
            ws_http_respond(&view, "192.168.71.1", 5326, req, n, out, room, &ask);
        if (reply.len > room) return 1;
        if (need != WS_HTTP_READY && ask.request != WS_REQ_NONE) return 2;
        if (ask.request == WS_REQ_JOIN && ws_check_input(ask.ssid, ask.key) != WS_INPUT_OK)
            return 3;
        asked += ask.request != WS_REQ_NONE;
        joins += ask.request == WS_REQ_JOIN;
        free(out);
        free(req);
    }
    for (int round = 0; round < 300000; round++) {
        size_t n = rnd() % 90;
        uint8_t* q = malloc(n ? n : 1);
        for (size_t i = 0; i < n; i++)
            q[i] = (uint8_t)rnd();
        if (round % 2 == 0 && n >= 12) {
            q[2] &= 0x07;
            q[4] = 0;
            q[5] = 1;
            // Mostly short labels, so that many of them are whole names.
            for (size_t i = 12; i < n; i += 1 + q[i])
                q[i] &= 0x07;
        }
        size_t room = rnd() % 120;
        uint8_t* a = malloc(room ? room : 1);
        const uint8_t ip[4] = { 192, 168, 71, 1 };
        size_t len = dns_catch_answer(q, n, ip, a, room);
        if (len > room) return 4;
        answers += len > 0;
        free(a);
        free(q);
    }
    for (int round = 0; round < 20000; round++) {
        size_t n = rnd() % 50;
        char* text = malloc(n ? n : 1);
        for (size_t i = 0; i < n; i++)
            text[i] = (char)rnd();
        qr_small_t q;
        bool ok = qr_small_encode(text, n, &q);
        if (ok != (n <= QR_SMALL_MAX_BYTES)) return 5;
        free(text);
    }
    printf(
        "fuzz: 620000 inputs, %ld requests understood (%ld joins), %ld name answers, no fault\n",
        asked,
        joins,
        answers
    );
    return asked > 1000 && joins > 100 && answers > 1000 ? 0 : 6;
}
