/**
 * WiFi Setup: where its two tasks meet. The rules (util/wifi_setup_core.c) run on the
 * main task and nowhere else. The setup's web server has a task of its own; it reads a copy of
 * the view and leaves what the page asked for in a box, both under a lock that is held for a copy
 * and no longer. The next tick of the main task empties the box.
 *
 * No ESP-IDF calls here but the lock: this file is built into the tests as it is.
 */
#include "system/wifi_setup.h"

#include "freertos/FreeRTOS.h"
#include <string.h>

static portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
static ws_t _ws;         // the main task's
static ws_view_t _shown; // under the lock: what the other tasks see
static struct {          // under the lock: what the page asked for since the last tick
    bool page, read, scan, join, end;
    char ssid[WS_SSID_MAX + 1];
    char key[WS_KEY_MAX + 1];
} _box;
static volatile bool _page_opened;

static void wipe(void* p, size_t n) {
    volatile char* v = p;
    while (n--)
        *v++ = 0;
}

static void publish(void) {
    portENTER_CRITICAL(&_mux);
    _shown = _ws.view;
    portEXIT_CRITICAL(&_mux);
}

static void ready(void) {
    if (_ws.port == NULL) ws_init(&_ws, &WIFI_SETUP_PORT);
}

ws_begin_t wifi_setup_may_begin(void) {
    ready();
    if (_ws.view.state != WS_OFF && _ws.view.state != WS_DONE) return WS_BEGUN; // it runs already
    ws_device_t d;
    memset(&d, 0, sizeof(d));
    _ws.port->device(&d);
    return ws_may_begin(&d);
}

ws_begin_t wifi_setup_begin(void) {
    ready();
    // What an earlier setup's page left behind is not for this one.
    portENTER_CRITICAL(&_mux);
    wipe(&_box, sizeof(_box));
    portEXIT_CRITICAL(&_mux);
    _page_opened = false;
    ws_begin_t why = ws_begin(&_ws, _ws.port->now_ms());
    publish();
    return why;
}

void wifi_setup_end(void) {
    ready();
    ws_user_end(&_ws, _ws.port->now_ms());
    publish();
}

bool wifi_setup_active(void) {
    return _ws.view.state != WS_OFF;
}

void wifi_setup_view(ws_view_t* out) {
    portENTER_CRITICAL(&_mux);
    *out = _shown;
    portEXIT_CRITICAL(&_mux);
}

void wifi_setup_post(const ws_ask_t* ask) {
    portENTER_CRITICAL(&_mux);
    switch (ask->request) {
    case WS_REQ_PAGE: _box.page = true; break;
    case WS_REQ_READ: _box.read = true; break;
    case WS_REQ_SCAN: _box.scan = true; break;
    case WS_REQ_END: _box.end = true; break;
    case WS_REQ_JOIN:
        // The last one asked for counts.
        _box.join = true;
        memcpy(_box.ssid, ask->ssid, sizeof(_box.ssid));
        memcpy(_box.key, ask->key, sizeof(_box.key));
        break;
    default: break;
    }
    portEXIT_CRITICAL(&_mux);
}

void wifi_setup_page_opened(void) {
    _page_opened = true;
}

bool wifi_setup_offer_due(bool card, bool settings) {
    ready();
    char saved[WS_SSID_MAX + 1] = "";
    _ws.port->saved(saved);
    const ws_offer_t in = {
        .card = card,
        .settings = settings,
        .network = saved[0] != '\0',
        .spent = _ws.port->offer_spent(),
    };
    bool spend = false;
    bool due = ws_offer(&in, &spend);
    if (spend) _ws.port->offer_spend();
    return due;
}

void wifi_setup_offer_answered(void) {
    ready();
    _ws.port->offer_spend();
}

void wifi_setup_main_tick(void) {
    if (_ws.port == NULL || _ws.view.state == WS_OFF) return;
    uint32_t now = _ws.port->now_ms();

    char ssid[WS_SSID_MAX + 1];
    char key[WS_KEY_MAX + 1];
    portENTER_CRITICAL(&_mux);
    bool page = _box.page, read = _box.read, scan = _box.scan, join = _box.join, end = _box.end;
    memcpy(ssid, _box.ssid, sizeof(ssid));
    memcpy(key, _box.key, sizeof(key));
    wipe(&_box, sizeof(_box));
    portEXIT_CRITICAL(&_mux);

    if (page) ws_request(&_ws, WS_REQ_PAGE, NULL, NULL, now);
    if (read) ws_request(&_ws, WS_REQ_READ, NULL, NULL, now);
    if (scan) ws_request(&_ws, WS_REQ_SCAN, NULL, NULL, now);
    if (join) ws_request(&_ws, WS_REQ_JOIN, ssid, key, now);
    wipe(key, sizeof(key));
    if (end) ws_request(&_ws, WS_REQ_END, NULL, NULL, now);

    if (_page_opened) {
        _page_opened = false;
        ws_control_page(&_ws, now);
    }
    ws_tick(&_ws, now);
    publish();
}
