/**
 * The browser UI (doc/WebUI.md): one gzipped HTML page with its JS, CSS and SVG inlined, built
 * from web/ui by bin/pio/web_ui.py on every firmware build and embedded in the app image.
 *
 * - A plain GET / gets it (websocket_handler calls web_ui_send_page; there is no route of its
 *   own), straight from flash, a slice at a time: no heap buffer, whatever its size.
 * - Heap: lwIP copies the page into its send queue, and the Wi-Fi driver copies each segment
 *   again until it is on air. With Nagle's algorithm on for the page's connection
 *   (_coalesce_writes) that is 11-15 KB, held for the 0.1-0.3 s of the send.
 * - The entity tag is the firmware version and the CRC-32 the gzip trailer holds, so a browser
 *   revalidates (Cache-Control: no-cache) and gets 304 until the page changes.
 * - Every response here closes its connection: the server has four sockets, and a browser keeps
 *   an idle connection open for minutes. The page then needs one, for its WebSocket.
 * - Development aid: /sdcard/www/index.html.gz, if present at boot (web_ui_init), is served
 *   instead, but only while the card is free (no session, no recording, no update), as for logGet.
 *   It is read on the httpd task, and the screen updates between two of its reads at most
 *   (system/sd_display_bus.h). A file added later needs a restart; without the file a page load
 *   never touches the card.
 * - Bounded: while the server sends the page it runs no WebSocket command from any client, a
 *   `stop` included. Every write first waits, for at most the time left before the deadline
 *   (WEB_UI_DEADLINE_MS), until lwIP has room for all of it (_tx_wait); a client that reads
 *   slowly or not at all is cut off at the deadline. See WEB_UI_DEADLINE_MS for the worst case.
 *   Only a load that keeps nobody waiting may take longer (WEB_UI_ALONE_DEADLINE_MS, _alone).
 *
 * Runs on the httpd task, like every WebSocket command: nothing here touches the control loop.
 */
#include "system/web_ui.h"

#include "config.h"
#include "data_logger.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/opt.h"
#include "lwip/sockets.h"
#include "orgasm_control.h"
#include "system/http_server.h"
#include "system/motor_output.h"
#include "system/phone_link.h"
#include "system/wifi_setup.h"
#include "update_mode.h"
#include "util/fs.h"
#include "util/web_ui_http.h"
#include "version.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>

static const char* TAG = "web_ui";

// web/ui/build/index.html.gz, embedded by src/CMakeLists.txt (EMBED_FILES).
extern const uint8_t _web_ui_page_start[] asm("_binary_index_html_gz_start");
extern const uint8_t _web_ui_page_end[] asm("_binary_index_html_gz_end");

// Bytes handed to the network per write. The data stays in flash; see the top of the file.
// _tx_wait guarantees room for one whole write only: a slice, or the response head (under
// WEB_UI_HEAD_MAX), must fit within TCP_SNDLOWAT, the free send buffer that select()'s "writable"
// stands for (lwIP opt.h: 2881 bytes with our 5760-byte buffer and 1440-byte MSS). With use_ssl a
// TLS record adds under 100 bytes.
#define WEB_UI_SLICE 2048
#define WEB_UI_HEAD_MAX 320
_Static_assert(
    WEB_UI_SLICE + 256 <= TCP_SNDLOWAT && WEB_UI_HEAD_MAX <= WEB_UI_SLICE,
    "a write must fit in the send buffer that select() reports as writable"
);

// Most time one page load may hold the server. While it sends the page, the server runs no
// WebSocket command from any client (a stop included), so a phone on a weak link, a client that
// stops reading, or several loads in a row must not hold it long. The page is about 65 KB: well
// under a second on any working link (0.1-0.3 s measured with 30 KB). Each write waits in select() for at
// most the time left (to the 10 ms tick), and once select() reports room the write does not block
// (WEB_UI_SLICE), so a load ends within this time plus the copying of one slice. The one
// exception is lwIP failing to allocate a segment (ERR_MEM, the heap exhausted): that write then
// waits in lwIP until WEB_UI_SEND_TIMEOUT_MS, which lwIP checks on an ACK or on its 1 s poll, so
// at most about 1.5 s more; the same bounds the FIN (_done) in that case.
#define WEB_UI_DEADLINE_MS 2000

// Most time a page load may take while it keeps nobody waiting (_alone): no other connection to the
// server, no phone, and nobody who connects meanwhile. On a weak link the page does not arrive
// within WEB_UI_DEADLINE_MS: it needs about 15 round trips, and one lost packet alone costs 1.5 s
// (lwIP's first resend), so the page was cut off again at every try. With this much, a round trip
// may take about 0.5 s, or three packets may be lost. The limit is there for a browser that has
// gone: its connection holds one of the server's four, and 11-15 KB of memory, until the end.
#define WEB_UI_ALONE_DEADLINE_MS 8000
_Static_assert(WEB_UI_ALONE_DEADLINE_MS >= WEB_UI_DEADLINE_MS, "the longer time is the longer one");

// SO_SNDTIMEO for the page's connection, in place of the server's 3 s (http_server.c): the
// backstop above. lwIP also uses it as the close timeout when the FIN cannot be queued.
#define WEB_UI_SEND_TIMEOUT_MS 500

#define WEB_UI_SD_FILE "www/index.html.gz"
#define WEB_UI_SD_PIECE 1024

static char _etag[WEB_UI_ETAG_MAX] = "";

// /sdcard/www/index.html.gz was there at boot (web_ui_init).
static bool _sd_page_present = false;

static int64_t _now_ms(void) {
    return esp_timer_get_time() / 1000;
}

// One page load, on the server's task: what the bounded send (util/web_ui_http.h) works on.
typedef struct {
    httpd_req_t* req;
    int fd; // its connection
    // When the load ends once anybody else needs the server: WEB_UI_DEADLINE_MS after its start.
    int64_t deadline_ms;
    // The longer time. Used only while listen_fd is known.
    web_ui_alone_t alone;
    // The server's listening socket, where somebody who connects during the load shows (_tx_wait).
    // -1: not looked for (the card's page) or not found: then there is no longer time.
    int listen_fd;
    // The load is on its longer time, as _alone last said: _tx_wait watches listen_fd as well.
    bool watch;
    // Somebody has connected since the load began (_tx_wait). _alone says no from then on.
    bool came;
} page_load_t;

static int64_t _tx_now(void* ctx) {
    (void)ctx;
    return _now_ms();
}

/**
 * Waits until the connection's send buffer has room for one write of ours (WEB_UI_SLICE), for at
 * most timeout_ms. lwIP marks a TCP socket writable only while more than TCP_SNDLOWAT bytes of
 * its send buffer are free (api_msg.c: NETCONN_EVT_SENDMINUS after each write that leaves less,
 * NETCONN_EVT_SENDPLUS from sent_tcp and poll_tcp once there is more), so the write that follows
 * is queued at once. select() wakes on an ACK, an error, or the timeout.
 *
 * On the longer time it also wakes when somebody connects to the server: lwIP marks a listening
 * socket readable for every connection that waits to be accepted (api_msg.c, accept_function:
 * NETCONN_EVT_RCVPLUS), which is how the server itself learns of one (httpd_server). Nobody accepts
 * it while this load runs, so it stays readable: once seen, the socket is not watched again
 * (_alone clears `watch`), or every wait would end at once.
 */
static int _tx_wait(void* ctx, int64_t timeout_ms) {
    page_load_t* load = ctx;
    fd_set rd, wr, ex;
    FD_ZERO(&rd);
    FD_ZERO(&wr);
    FD_ZERO(&ex);
    FD_SET(load->fd, &wr);
    FD_SET(load->fd, &ex);
    int top = load->fd;
    if (load->watch) {
        FD_SET(load->listen_fd, &rd);
        if (load->listen_fd > top) top = load->listen_fd;
    }
    struct timeval tv = {.tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000};
    int n = select(top + 1, load->watch ? &rd : NULL, &wr, &ex, &tv);
    if (n == 0) return 0;
    if (n < 0 || FD_ISSET(load->fd, &ex)) return -1;
    bool came = load->watch && FD_ISSET(load->listen_fd, &rd);
    if (came) load->came = true;
    if (FD_ISSET(load->fd, &wr)) return 1;
    // Woken by the listening socket alone: no room yet. The caller asks _alone again.
    return came ? 0 : -1;
}

/**
 * One write through the server's own send function (httpd_send), so that with use_ssl it goes
 * through TLS. Called only after _tx_wait.
 */
static int _tx_send(void* ctx, const uint8_t* buf, size_t len) {
    return httpd_send(((page_load_t*)ctx)->req, (const char*)buf, len);
}

/**
 * The server's listening socket: the one TCP socket of the device that listens. The server does not
 * tell which it is, so it is looked for among lwIP's sockets (the device makes outgoing connections
 * only, apart from this server). -1 if none or more than one listens: then nobody who connects
 * would be noticed, and there is no longer time.
 */
static int _listen_fd(void) {
    int found = -1;
    for (int fd = LWIP_SOCKET_OFFSET; fd < FD_SETSIZE; fd++) {
        int listens = 0;
        socklen_t size = sizeof(listens);
        // Fails for a number that is no socket, and for one that is not TCP.
        if (getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &listens, &size) != 0 || !listens) continue;
        if (found >= 0) return -1;
        found = fd;
    }
    return found;
}

/**
 * Whether this load keeps nobody waiting, so that it may go on past WEB_UI_DEADLINE_MS
 * (web_ui_alone_t; asked before every wait and every write, on the server's task). Everything that
 * waits for the server's task is looked at:
 * - Another connection to the server: a page's or an app's WebSocket, whose commands (a stop
 *   among them) run on this task. None is accepted or closed while the load runs, so the server's
 *   own list is the same throughout.
 * - Somebody who connects meanwhile: seen by _tx_wait at once, also in the middle of a wait.
 * - A phone on Phone Link: its commands run on this task while the server runs. (Not its Stop,
 *   which never waits for anything.) A phone that connects is seen at the next look, within
 *   WEB_UI_ALONE_LOOK_MS and a tick, while its link is still being encrypted: no command of a
 *   phone runs before that.
 * - The server being stopped (Wi-Fi turned off at the device): the main task waits for this one,
 *   and for no longer than it does anyway (httpd_stop looks every 100 ms).
 * The device's own STOP, its buttons and the control loop never wait for this task.
 */
static bool _alone(void* ctx) {
    page_load_t* load = ctx;
    load->watch = false;
    if (load->came) return false;

    // Room for two: more are an error, which counts as "not alone".
    int fds[2];
    size_t count = sizeof(fds) / sizeof(fds[0]);
    if (httpd_get_client_list(load->req->handle, &count, fds) != ESP_OK) return false;
    if (count != 1 || fds[0] != load->fd) return false;

    if (phone_link_linked() || http_server_stopping()) return false;

    load->watch = true;
    return true;
}

/** Sends buf, bounded by the load's deadline (util/web_ui_http.h, web_ui_send_all). */
static esp_err_t _send(page_load_t* load, const void* buf, size_t len) {
    web_ui_tx_t tx = {
        .ctx = load, .now_ms = _tx_now, .wait_writable = _tx_wait, .send = _tx_send,
        .alone = load->listen_fd >= 0 ? &load->alone : NULL,
    };
    switch (web_ui_send_all(&tx, buf, len, WEB_UI_SLICE, load->deadline_ms)) {
    case WEB_UI_TX_OK: return ESP_OK;
    case WEB_UI_TX_TIMEOUT: return ESP_ERR_TIMEOUT;
    default: return ESP_FAIL;
    }
}

/** The status line and headers (util/web_ui_http.h, web_ui_response_head). */
static esp_err_t _send_head(
    page_load_t* load, bool not_modified, const char* cache_control, const char* etag,
    size_t content_length
) {
    char head[WEB_UI_HEAD_MAX];
    size_t n = web_ui_response_head(
        head, sizeof(head), not_modified, cache_control, etag, content_length
    );
    if (n == 0) return ESP_ERR_INVALID_SIZE;
    return _send(load, head, n);
}

/**
 * Close the connection once the response has gone out. esp_http_server would keep it open for the
 * next request (it does not act on its own "Connection: close" header). Shutting down our sending
 * side queues a FIN behind the response; the browser reads it all, closes its side, and the server
 * drops the session at once. (httpd_sess_trigger_close is not used: its close is queued behind
 * pending broadcasts, by which time the slot may hold the page's new WebSocket.)
 */
static esp_err_t _done(httpd_req_t* req) {
    shutdown(httpd_req_to_sockfd(req), SHUT_WR);
    return ESP_OK;
}

static const char* _page_etag(void) {
    if (_etag[0] == '\0') {
        uint32_t crc = 0;
        size_t len = _web_ui_page_end - _web_ui_page_start;
        if (!web_ui_gzip_crc32(_web_ui_page_start, len, &crc) ||
            !web_ui_etag(_etag, sizeof(_etag), EOM_VERSION, crc)) {
            _etag[0] = '\0';
        }
    }
    return _etag;
}

/**
 * True if the request's If-None-Match names our page. Read before the response starts: the
 * request's headers are gone after the first chunk.
 */
static bool _not_modified(httpd_req_t* req, const char* etag) {
    char value[WEB_UI_IF_NONE_MATCH_MAX + 1];
    size_t len = httpd_req_get_hdr_value_len(req, "If-None-Match");
    if (etag[0] == '\0' || len == 0 || len > WEB_UI_IF_NONE_MATCH_MAX) return false;
    if (httpd_req_get_hdr_value_str(req, "If-None-Match", value, sizeof(value)) != ESP_OK) {
        return false;
    }
    return web_ui_etag_matches(value, etag);
}

static esp_err_t _send_builtin(page_load_t* load) {
    size_t len = _web_ui_page_end - _web_ui_page_start;
    const char* etag = _page_etag();

    if (_not_modified(load->req, etag)) {
        return _send_head(load, true, "no-cache", etag, 0);
    }
    esp_err_t err = _send_head(load, false, "no-cache", etag, len);
    if (err != ESP_OK) return err;
    return _send(load, _web_ui_page_start, len);
}

/**
 * The card is used here only when the development page was there at boot and nothing else needs
 * the card, as for logGet (src/api/fsutils.c).
 */
static bool _card_free(void) {
    return _sd_page_present && !update_mode_active() &&
           orgasm_control_get_output_mode() == OC_MANUAL_CONTROL &&
           motor_output_speed() == 0 && !data_logger_file_open() &&
           eom_hal_get_sd_size_bytes() > 0;
}

/**
 * Send /sdcard/www/index.html.gz if it is there and is gzip.
 * @return ESP_ERR_NOT_FOUND if not, with nothing sent (the built-in page is used); otherwise the
 *         result of sending it.
 */
static esp_err_t _send_sd(page_load_t* load) {
    char path[CONFIG_PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", fs_sd_root(), WEB_UI_SD_FILE);

    FILE* f = fopen(path, "rb");
    if (f == NULL) return ESP_ERR_NOT_FOUND;

    struct stat st;
    uint8_t* buf = malloc(WEB_UI_SD_PIECE);
    size_t n = 0;
    if (buf != NULL && fstat(fileno(f), &st) == 0 && st.st_size > 0) {
        n = fread(buf, 1, WEB_UI_SD_PIECE, f);
    }
    if (n < 2 || buf[0] != 0x1f || buf[1] != 0x8b) {
        if (buf != NULL) ESP_LOGW(TAG, "%s is not a gzip file; serving the built-in page", path);
        free(buf);
        fclose(f);
        return ESP_ERR_NOT_FOUND;
    }

    ESP_LOGI(TAG, "Serving the page from %s", path);
    size_t left = (size_t)st.st_size;
    esp_err_t err = _send_head(load, false, "no-store", NULL, left);
    while (err == ESP_OK && left > 0) {
        if (n == 0) {
            // Shorter than its size said: the browser would wait for the rest.
            err = ESP_FAIL;
            break;
        }
        if (n > left) n = left;
        err = _send(load, buf, n);
        left -= n;
        if (err == ESP_OK && left > 0) n = fread(buf, 1, WEB_UI_SD_PIECE, f);
    }
    free(buf);
    fclose(f);
    return err;
}

/**
 * Turn Nagle's algorithm back on for this connection; websocket_open_fd turns it off for every
 * one. Without it each small write (with the chunked framing used before 2.1.1-dev.15, the size
 * line and the CRLF after each slice) left as a segment of its own, and with TCP_OVERSIZE each segment is a full-MSS block
 * (about 1.5 KB) however little it carries: the send queue's 16 segments then held about 25 KB of
 * heap for a few bytes each (measured: the free heap fell by 26-28 KB per page). With Nagle the
 * segments are full and the 5.7 KB send buffer holds about 5 of them: 11-15 KB measured, the
 * queued segments plus the Wi-Fi driver's copies. The connection closes after the response, so
 * nothing else sees the change.
 *
 * Also shortens the connection's send timeout (WEB_UI_SEND_TIMEOUT_MS).
 */
static void _coalesce_writes(httpd_req_t* req) {
    int fd = httpd_req_to_sockfd(req);
    int nodelay = 0;
    if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay)) != 0) {
        ESP_LOGW(TAG, "Could not turn Nagle's algorithm on: %d", errno);
    }
    struct timeval tv = {
        .tv_sec = WEB_UI_SEND_TIMEOUT_MS / 1000, .tv_usec = (WEB_UI_SEND_TIMEOUT_MS % 1000) * 1000
    };
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
        ESP_LOGW(TAG, "Could not set the send timeout: %d", errno);
    }
}

void web_ui_init(void) {
    char path[CONFIG_PATH_MAX];
    struct stat st;
    snprintf(path, sizeof(path), "%s/%s", fs_sd_root(), WEB_UI_SD_FILE);
    _sd_page_present = eom_hal_get_sd_size_bytes() > 0 && stat(path, &st) == 0 &&
                       S_ISREG(st.st_mode) && st.st_size > 0;
    if (_sd_page_present) ESP_LOGI(TAG, "Development page found: %s", path);
}

esp_err_t web_ui_send_page(httpd_req_t* req) {
    // The control page is asked for over Wi-Fi: a WiFi Setup that shows where it is has done its work.
    wifi_setup_page_opened();
    int64_t start_ms = _now_ms();
    page_load_t load = {
        .req = req,
        .fd = httpd_req_to_sockfd(req),
        .deadline_ms = start_ms + WEB_UI_DEADLINE_MS,
        .listen_fd = -1,
    };
    _coalesce_writes(req);

    // The response is written here, head included (web_ui_response_head), not with
    // httpd_resp_send_chunk: its httpd_send_all loops until every byte is out, each send blocking
    // up to the send timeout, so nothing could bound it.
    esp_err_t err = _card_free() ? _send_sd(&load) : ESP_ERR_NOT_FOUND;
    if (err == ESP_ERR_NOT_FOUND) {
        // The longer time is for the built-in page only: the card's page is a development aid, and
        // the card is not to be held for longer.
        load.listen_fd = _listen_fd();
        load.alone = (web_ui_alone_t){
            .check = _alone, .deadline_ms = start_ms + WEB_UI_ALONE_DEADLINE_MS
        };
        err = _send_builtin(&load);
    }

    if (err != ESP_OK) {
        // A failed handler makes the server drop the connection: a half-sent page cannot go on.
        ESP_LOGW(TAG, "Sending the page failed: %s", esp_err_to_name(err));
        return ESP_FAIL;
    }
    return _done(req);
}
