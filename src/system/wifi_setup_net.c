/**
 * WiFi Setup: the sockets of the device's own network (see the header). What is
 * answered is decided in util/wifi_setup_http.c and util/dns_catch.c; this file moves the bytes.
 *
 * A connection is read when it has something to read, answered in one go and closed. Four may be
 * open at once: a browser opens spare ones and leaves them silent, and those are closed after a
 * few seconds. The buffer a request was read into is wiped before it is freed: one of them
 * carries the home network's password.
 */
#include "system/wifi_setup_net.h"

#include "system/wifi_setup.h"
#include "util/dns_catch.h"
#include "util/wifi_setup_http.h"
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "lwip/sockets.h"
#define sock_close lwip_close
#define sock_select lwip_select
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#define sock_close close
#define sock_select select
#endif

#define CLIENTS 4
#define CLIENT_IDLE_MS 4000 // a connection that sends nothing, or not all of it
#define SEND_WAIT_S 3       // a phone that does not take the answer
#define DNS_MAX 512

typedef struct {
    int fd; // -1: free
    char* buf;
    size_t len;
    uint32_t since;
} client_t;

static struct {
    ws_net_config_t config;
    int http;
    int dns;
    client_t client[CLIENTS];
    char* out;       // WS_HTTP_OUT_MAX
    ws_view_t* view; // the copy an answer is made from
    bool open;
} net = { .http = -1, .dns = -1 };

static void wipe(void* p, size_t n) {
    volatile char* v = p;
    while (n--)
        *v++ = 0;
}

static void client_close(client_t* c) {
    if (c->fd >= 0) sock_close(c->fd);
    c->fd = -1;
    if (c->buf != NULL) {
        wipe(c->buf, WS_HTTP_REQ_MAX);
        free(c->buf);
    }
    c->buf = NULL;
    c->len = 0;
}

static bool send_all(int fd, const void* data, size_t len) {
    const char* p = data;
    while (len > 0) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL; // a phone that has gone is no reason to end the program
#endif
        long n = (long)send(fd, p, len, flags);
        if (n <= 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return true;
}

static int listen_on(int type, uint16_t port) {
    int fd = socket(AF_INET, type, 0);
    if (fd < 0) return -1;
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    struct sockaddr_in me;
    memset(&me, 0, sizeof(me));
    me.sin_family = AF_INET;
    me.sin_port = htons(port);
    // On the device's own address only, not on the home network's.
    memcpy(&me.sin_addr.s_addr, net.config.address, 4);
    if (bind(fd, (struct sockaddr*)&me, sizeof(me)) != 0 ||
        (type == SOCK_STREAM && listen(fd, CLIENTS) != 0)) {
        sock_close(fd);
        return -1;
    }
    return fd;
}

bool ws_net_open(const ws_net_config_t* config) {
    if (net.open) return false;
    net.config = *config;
    for (int i = 0; i < CLIENTS; i++) {
        net.client[i].fd = -1;
        net.client[i].buf = NULL;
    }
    net.out = malloc(WS_HTTP_OUT_MAX);
    net.view = malloc(sizeof(ws_view_t));
    net.http = listen_on(SOCK_STREAM, config->http_port);
    net.dns = listen_on(SOCK_DGRAM, config->dns_port);
    net.open = true;
    if (net.out == NULL || net.view == NULL || net.http < 0 || net.dns < 0) {
        ws_net_close();
        return false;
    }
    return true;
}

void ws_net_close(void) {
    if (!net.open) return;
    for (int i = 0; i < CLIENTS; i++)
        client_close(&net.client[i]);
    if (net.http >= 0) sock_close(net.http);
    if (net.dns >= 0) sock_close(net.dns);
    net.http = -1;
    net.dns = -1;
    if (net.out != NULL) wipe(net.out, WS_HTTP_OUT_MAX);
    free(net.out);
    if (net.view != NULL) wipe(net.view, sizeof(ws_view_t)); // it has the setup network's password
    free(net.view);
    net.out = NULL;
    net.view = NULL;
    net.open = false;
}

static void name_answer(void) {
    uint8_t query[DNS_MAX];
    uint8_t answer[DNS_MAX];
    struct sockaddr_in from;
    socklen_t from_len = sizeof(from);
    long n = (long)recvfrom(net.dns, query, sizeof(query), 0, (struct sockaddr*)&from, &from_len);
    if (n <= 0) return;
    size_t len = dns_catch_answer(query, (size_t)n, net.config.address, answer, sizeof(answer));
    if (len > 0) sendto(net.dns, answer, len, 0, (struct sockaddr*)&from, from_len);
}

static void accept_one(void) {
    struct sockaddr_in peer;
    socklen_t peer_len = sizeof(peer);
    int fd = accept(net.http, (struct sockaddr*)&peer, &peer_len);
    if (fd < 0) return;
    client_t* slot = NULL;
    for (int i = 0; i < CLIENTS; i++) {
        if (net.client[i].fd < 0) {
            slot = &net.client[i];
            break;
        }
    }
    struct sockaddr_in me;
    socklen_t me_len = sizeof(me);
    bool mine = getsockname(fd, (struct sockaddr*)&me, &me_len) == 0;
    if (mine && net.config.own_network_only) {
        mine = ws_http_from_ap(
            (const uint8_t*)&me.sin_addr.s_addr,
            (const uint8_t*)&peer.sin_addr.s_addr,
            net.config.address
        );
    }
    char* buf = slot != NULL && mine ? malloc(WS_HTTP_REQ_MAX) : NULL;
    if (buf == NULL) {
        sock_close(fd); // from elsewhere, no room, or no memory: not served
        return;
    }
    struct timeval wait = { .tv_sec = SEND_WAIT_S, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    slot->fd = fd;
    slot->buf = buf;
    slot->len = 0;
    slot->since = net.config.now_ms();
}

static void client_read(client_t* c) {
    long n = (long)recv(c->fd, c->buf + c->len, WS_HTTP_REQ_MAX - c->len, 0);
    if (n <= 0) {
        client_close(c);
        return;
    }
    c->len += (size_t)n;
    ws_http_need_t need = ws_http_need(c->buf, c->len);
    if (need == WS_HTTP_MORE && c->len < WS_HTTP_REQ_MAX) return;
    if (need != WS_HTTP_READY) {
        send_all(c->fd, net.out, ws_http_refuse(net.out, WS_HTTP_OUT_MAX));
        client_close(c);
        return;
    }
    ws_ask_t ask;
    wifi_setup_view(net.view);
    ws_http_reply_t reply = ws_http_respond(
        net.view,
        net.config.host,
        net.config.page_len,
        c->buf,
        c->len,
        net.out,
        WS_HTTP_OUT_MAX,
        &ask
    );
    bool sent = reply.len > 0 && send_all(c->fd, net.out, reply.len);
    if (sent && reply.page) send_all(c->fd, net.config.page, net.config.page_len);
    // Asked for is asked for, whether or not the answer got through.
    if (ask.request != WS_REQ_NONE) wifi_setup_post(&ask);
    wipe(&ask, sizeof(ask));
    client_close(c);
}

void ws_net_poll(int wait_ms) {
    if (!net.open) return;
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(net.dns, &readable);
    int top = net.dns;
    bool room = false;
    for (int i = 0; i < CLIENTS; i++) {
        int fd = net.client[i].fd;
        if (fd < 0) {
            room = true;
            continue;
        }
        FD_SET(fd, &readable);
        if (fd > top) top = fd;
    }
    if (room) {
        FD_SET(net.http, &readable);
        if (net.http > top) top = net.http;
    }
    struct timeval wait = { .tv_sec = wait_ms / 1000, .tv_usec = (wait_ms % 1000) * 1000 };
    int n = sock_select(top + 1, &readable, NULL, NULL, &wait);
    if (n > 0) {
        if (FD_ISSET(net.dns, &readable)) name_answer();
        for (int i = 0; i < CLIENTS; i++) {
            if (net.client[i].fd >= 0 && FD_ISSET(net.client[i].fd, &readable))
                client_read(&net.client[i]);
        }
        if (room && FD_ISSET(net.http, &readable)) accept_one();
    }
    uint32_t now = net.config.now_ms();
    for (int i = 0; i < CLIENTS; i++) {
        if (net.client[i].fd >= 0 && now - net.client[i].since >= CLIENT_IDLE_MS)
            client_close(&net.client[i]);
    }
}
