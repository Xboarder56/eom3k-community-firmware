/**
 * Serving the web UI page (src/util/web_ui_http.c): which calls of the "/" handler get the page,
 * the entity tag from the gzip trailer, and If-None-Match.
 */
#include "../../src/util/web_ui_http.c"

#include <string.h>
#include <unity.h>

void test_web_ui_gzip_crc_is_read_from_the_trailer(void) {
    // gzip of "hello\n" (gzip -n): CRC-32 0x363a3020, size 6.
    static const uint8_t gz[] = { 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
                                  0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0xe7, 0x02, 0x00, 0x20, 0x30,
                                  0x3a, 0x36, 0x06, 0x00, 0x00, 0x00 };
    uint32_t crc = 0;
    TEST_ASSERT_TRUE(web_ui_gzip_crc32(gz, sizeof(gz), &crc));
    TEST_ASSERT_EQUAL_HEX32(0x363a3020, crc);
}

void test_web_ui_gzip_crc_refuses_what_is_not_gzip(void) {
    static const uint8_t short_gz[17] = { 0x1f, 0x8b, 0x08 };
    static const uint8_t not_gz[20] = { '<', 'h', 't', 'm', 'l', '>' };
    static const uint8_t not_deflate[20] = { 0x1f, 0x8b, 0x07 };
    uint32_t crc = 0x12345678;
    TEST_ASSERT_FALSE(web_ui_gzip_crc32(NULL, 20, &crc));
    TEST_ASSERT_FALSE(web_ui_gzip_crc32(short_gz, sizeof(short_gz), &crc));
    TEST_ASSERT_FALSE(web_ui_gzip_crc32(not_gz, sizeof(not_gz), &crc));
    TEST_ASSERT_FALSE(web_ui_gzip_crc32(not_deflate, sizeof(not_deflate), &crc));
    TEST_ASSERT_EQUAL_HEX32(0x12345678, crc); // untouched
}

void test_web_ui_etag_format(void) {
    char out[WEB_UI_ETAG_MAX];
    TEST_ASSERT_TRUE(web_ui_etag(out, sizeof(out), "2.1.1-dev.15+ui.abc1234", 0x0000beefu));
    TEST_ASSERT_EQUAL_STRING("\"2.1.1-dev.15+ui.abc1234-0000beef\"", out);
    TEST_ASSERT_TRUE(web_ui_etag(out, sizeof(out), "", 0xffffffffu));
    TEST_ASSERT_EQUAL_STRING("\"-ffffffff\"", out);
    TEST_ASSERT_TRUE(web_ui_etag(out, sizeof(out), NULL, 1));
    TEST_ASSERT_EQUAL_STRING("\"-00000001\"", out);
}

void test_web_ui_etag_is_always_a_valid_header(void) {
    char out[WEB_UI_ETAG_MAX];
    // A quote, a space, a control character and a byte that is not ASCII each become '_'.
    TEST_ASSERT_TRUE(web_ui_etag(out, sizeof(out), "a\"b c\x01\xc3\xa9", 0x10));
    TEST_ASSERT_EQUAL_STRING("\"a_b_c___-00000010\"", out);
    // A version over 31 characters is cut there.
    TEST_ASSERT_TRUE(web_ui_etag(out, sizeof(out), "0123456789012345678901234567890123456789", 0));
    TEST_ASSERT_EQUAL_STRING("\"0123456789012345678901234567890-00000000\"", out);
    TEST_ASSERT_TRUE(strlen(out) < WEB_UI_ETAG_MAX);
}

void test_web_ui_etag_needs_room(void) {
    char out[16] = "x";
    // "1.0" needs 3 + 12 = 15 bytes.
    TEST_ASSERT_TRUE(web_ui_etag(out, 15, "1.0", 0xabcdef01u));
    TEST_ASSERT_EQUAL_STRING("\"1.0-abcdef01\"", out);
    strcpy(out, "x");
    TEST_ASSERT_FALSE(web_ui_etag(out, 14, "1.0", 0xabcdef01u));
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_FALSE(web_ui_etag(NULL, 14, "1.0", 0));
    TEST_ASSERT_FALSE(web_ui_etag(out, 0, "1.0", 0));
}

void test_web_ui_if_none_match_single_and_weak(void) {
    const char* tag = "\"2.1.1-0000beef\"";
    TEST_ASSERT_TRUE(web_ui_etag_matches("\"2.1.1-0000beef\"", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches("W/\"2.1.1-0000beef\"", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches("  \"2.1.1-0000beef\"  ", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"2.1.1-0000beee\"", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"2.1.1-0000bee\"", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"2.1.1-0000beef0\"", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("2.1.1-0000beef", tag)); // not quoted
    TEST_ASSERT_FALSE(web_ui_etag_matches("w/\"2.1.1-0000beef\"", tag)); // W/ is case-sensitive
}

void test_web_ui_if_none_match_lists_and_star(void) {
    const char* tag = "\"v-00000001\"";
    TEST_ASSERT_TRUE(web_ui_etag_matches("\"a\", \"v-00000001\"", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches("\"a\",W/\"v-00000001\",\"b\"", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches("\"a,b\", \"v-00000001\"", tag)); // a comma inside a tag
    TEST_ASSERT_TRUE(web_ui_etag_matches("garbage, \"v-00000001\"", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"a\", \"b\"", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches("*", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches(" * ", tag));
    TEST_ASSERT_TRUE(web_ui_etag_matches("\"a\", *", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("*x", tag));
}

void test_web_ui_if_none_match_odd_input(void) {
    const char* tag = "\"v-00000001\"";
    TEST_ASSERT_FALSE(web_ui_etag_matches(NULL, tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches(" , ,, ", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"v-00000001", tag)); // unterminated
    TEST_ASSERT_FALSE(web_ui_etag_matches("W/", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"\"", tag));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"v-00000001\"", NULL));
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"v-00000001\"", "v-00000001")); // ours unquoted
    TEST_ASSERT_FALSE(web_ui_etag_matches("\"\"", "\""));
    // An empty tag of ours matches only an empty quoted member.
    TEST_ASSERT_TRUE(web_ui_etag_matches("\"x\", \"\"", "\"\""));
}

// Only a GET on a connection that is not a WebSocket gets the page. A GET on an upgraded connection
// is the handshake (ESP-IDF 4.4/5.x call the handler after answering it): it must get nothing more,
// or the page's bytes would go down the new WebSocket. Frames never come with GET.
void test_web_ui_route_plain_get_gets_the_page(void) {
    TEST_ASSERT_EQUAL(WEB_UI_ROUTE_PAGE, web_ui_route(true, false));
}

void test_web_ui_route_handshake_and_frames_do_not(void) {
    TEST_ASSERT_EQUAL(WEB_UI_ROUTE_HANDSHAKE, web_ui_route(true, true));
    TEST_ASSERT_EQUAL(WEB_UI_ROUTE_FRAME, web_ui_route(false, true));
    TEST_ASSERT_EQUAL(WEB_UI_ROUTE_FRAME, web_ui_route(false, false));
}

// ---- The response head ----

void test_web_ui_head_for_the_page(void) {
    char out[320];
    size_t n = web_ui_response_head(out, sizeof(out), false, "no-cache", "\"v-0000abcd\"", 31234);
    TEST_ASSERT_EQUAL_size_t(strlen(out), n);
    TEST_ASSERT_EQUAL_STRING(
        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Encoding: gzip\r\n"
        "Content-Length: 31234\r\nCache-Control: no-cache\r\nETag: \"v-0000abcd\"\r\n"
        "Connection: close\r\n\r\n",
        out
    );
    // The card's page: no ETag.
    n = web_ui_response_head(out, sizeof(out), false, "no-store", NULL, 7);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NULL(strstr(out, "ETag"));
    TEST_ASSERT_NOT_NULL(strstr(out, "Content-Length: 7\r\nCache-Control: no-store\r\nConnection"));
}

void test_web_ui_head_not_modified_has_no_body_headers(void) {
    char out[320];
    size_t n = web_ui_response_head(out, sizeof(out), true, "no-cache", "\"v-1\"", 999);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_STRING(
        "HTTP/1.1 304 Not Modified\r\nCache-Control: no-cache\r\nETag: \"v-1\"\r\n"
        "Connection: close\r\n\r\n",
        out
    );
}

void test_web_ui_head_needs_room(void) {
    char out[64];
    TEST_ASSERT_EQUAL_size_t(0, web_ui_response_head(out, sizeof(out), false, "no-cache", "\"x\"", 1));
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_EQUAL_size_t(0, web_ui_response_head(NULL, 10, false, "no-cache", NULL, 1));
    // The longest real head (a 48-byte tag, a 6-digit length) fits web_ui.c's 320 bytes.
    char big[320];
    TEST_ASSERT_TRUE(web_ui_response_head(
                         big, sizeof(big), false, "no-cache",
                         "\"0123456789012345678901234567890-0123abcd\"", 999999
                     ) > 0);
}

// ---- The bounded send ----
//
// A simulated connection: `room` bytes can be written before the peer must acknowledge; each wait
// for room costs `ack_ms` of the clock (or, with a stalled peer, the whole timeout).

typedef struct {
    int64_t now;
    size_t room;
    size_t window;     // room restored by one acknowledgement
    int64_t ack_ms;    // time until the next acknowledgement; < 0: never (stalled peer)
    int64_t late_ms;   // extra time a wait takes after it ends (the scheduler's tick)
    size_t sent;
    size_t max_write;
    int writes;
    int64_t last_write_at;
    int send_result;   // if not 0, what send returns
    int wait_result;   // if not 0, what wait returns
} sim_peer_t;

static int64_t sim_now(void* ctx) {
    return ((sim_peer_t*)ctx)->now;
}

static int sim_wait(void* ctx, int64_t timeout_ms) {
    sim_peer_t* p = ctx;
    if (p->wait_result != 0) return p->wait_result;
    if (p->room > 0) return 1;
    if (p->ack_ms < 0 || p->ack_ms > timeout_ms) {
        p->now += timeout_ms + p->late_ms;
        return 0;
    }
    p->now += p->ack_ms + p->late_ms;
    p->room = p->window;
    return 1;
}

static int sim_send(void* ctx, const uint8_t* buf, size_t len) {
    sim_peer_t* p = ctx;
    (void)buf;
    if (p->send_result != 0) return p->send_result;
    // As lwIP after select(): never blocks, takes what fits.
    size_t n = len < p->room ? len : p->room;
    TEST_ASSERT_TRUE_MESSAGE(n > 0, "send called without room");
    p->room -= n;
    p->sent += n;
    p->writes++;
    if (len > p->max_write) p->max_write = len;
    p->last_write_at = p->now;
    return (int)n;
}

static web_ui_tx_t sim_tx(sim_peer_t* p) {
    web_ui_tx_t tx = {.ctx = p, .now_ms = sim_now, .wait_writable = sim_wait, .send = sim_send};
    return tx;
}

static uint8_t page[30000];

void test_web_ui_send_all_sends_everything_in_slices(void) {
    sim_peer_t p = {.room = 5760, .window = 2900, .ack_ms = 20};
    web_ui_tx_t tx = sim_tx(&p);
    TEST_ASSERT_EQUAL(WEB_UI_TX_OK, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_size_t(sizeof(page), p.sent);
    TEST_ASSERT_TRUE(p.max_write <= 2048);
    TEST_ASSERT_TRUE(p.now < 2000);
}

// A client that stops reading (zero window, no ACKs): cut off at the deadline, not later.
void test_web_ui_send_all_stalled_peer_ends_at_the_deadline(void) {
    sim_peer_t p = {.room = 5760, .ack_ms = -1};
    web_ui_tx_t tx = sim_tx(&p);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_INT64(2000, p.now);
    TEST_ASSERT_EQUAL_size_t(5760, p.sent);
}

// A client that reads slowly (an ACK of 100 bytes every 290 ms): the deadline is for the whole
// page, not for each write.
void test_web_ui_send_all_slow_peer_ends_at_the_deadline(void) {
    sim_peer_t p = {.room = 5760, .window = 100, .ack_ms = 290};
    web_ui_tx_t tx = sim_tx(&p);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_TRUE(p.now <= 2000);
    TEST_ASSERT_TRUE(p.last_write_at < 2000);
    TEST_ASSERT_TRUE(p.sent < sizeof(page));
}

// select() returning a tick after the deadline: no write then.
void test_web_ui_send_all_never_writes_after_the_deadline(void) {
    sim_peer_t p = {.room = 0, .window = 2900, .ack_ms = 1995, .late_ms = 10};
    web_ui_tx_t tx = sim_tx(&p);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL(0, p.writes);
    // Already past it: nothing is even waited for.
    sim_peer_t q = {.now = 2000, .room = 5760};
    tx = sim_tx(&q);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, 10, 2048, 2000));
    TEST_ASSERT_EQUAL(0, q.writes);
}

void test_web_ui_send_all_errors(void) {
    // A dropped client: the wait reports the error, or the write does.
    sim_peer_t p = {.room = 5760, .wait_result = -1};
    web_ui_tx_t tx = sim_tx(&p);
    TEST_ASSERT_EQUAL(WEB_UI_TX_FAIL, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    sim_peer_t q = {.room = 5760, .send_result = -1};
    tx = sim_tx(&q);
    TEST_ASSERT_EQUAL(WEB_UI_TX_FAIL, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    // Nothing to send: done at once, even past the deadline.
    sim_peer_t s = {.now = 5000};
    tx = sim_tx(&s);
    TEST_ASSERT_EQUAL(WEB_UI_TX_OK, web_ui_send_all(&tx, page, 0, 2048, 2000));
}

static int zero_send(void* ctx, const uint8_t* buf, size_t len) {
    (void)ctx;
    (void)buf;
    (void)len;
    return 0;
}

void test_web_ui_send_all_a_write_taking_nothing_fails(void) {
    sim_peer_t p = {.room = 5760};
    web_ui_tx_t tx = sim_tx(&p);
    tx.send = zero_send;
    TEST_ASSERT_EQUAL(WEB_UI_TX_FAIL, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
}

// ---- The longer time of a load that keeps nobody waiting ----
//
// A second simulated connection, with a clock of its own: the peer acknowledges at fixed times
// (every `ack_every` ms; 0: never), whatever the waits in between. "Alone" until `alone_until`
// (somebody comes at that moment; < 0: nobody comes); a wait that is under way then ends at once,
// as select() does for a connection that arrives.

typedef struct {
    int64_t now;
    size_t room;
    size_t window;
    int64_t ack_every;
    int64_t next_ack;
    int64_t alone_until;
    int64_t alone_again; // from this time on the check would say yes again (0: never)
    size_t sent;
    int writes;
    int64_t last_write_at;
    int checks;          // how often the check was asked
    int checks_after_no; // of them, after it had said no
    bool said_no;
    int64_t longest_wait; // the longest wait asked for while the check still said yes
    int64_t longest_gap;  // the longest time between two checks, while it still said yes
    int64_t last_check_at;
} alone_peer_t;

static int64_t alone_now(void* ctx) {
    return ((alone_peer_t*)ctx)->now;
}

static bool alone_yes(const alone_peer_t* p) {
    if (p->alone_until < 0 || p->now < p->alone_until) return true;
    return p->alone_again > 0 && p->now >= p->alone_again;
}

static bool alone_check(void* ctx) {
    alone_peer_t* p = ctx;
    p->checks++;
    if (p->said_no) p->checks_after_no++;
    if (!p->said_no && p->now - p->last_check_at > p->longest_gap) {
        p->longest_gap = p->now - p->last_check_at;
    }
    p->last_check_at = p->now;
    bool yes = alone_yes(p);
    if (!yes) p->said_no = true;
    return yes;
}

static int alone_wait(void* ctx, int64_t timeout_ms) {
    alone_peer_t* p = ctx;
    TEST_ASSERT_TRUE_MESSAGE(timeout_ms > 0, "a wait of no time");
    if (!p->said_no && timeout_ms > p->longest_wait) p->longest_wait = timeout_ms;
    if (p->room > 0) return 1;
    int64_t end = p->now + timeout_ms;
    // Somebody comes during this wait: it ends then, without room (only while the load is on its
    // longer time: afterwards the listening socket is not watched).
    bool comes = !p->said_no && p->alone_until >= 0 && p->alone_until > p->now &&
                 p->alone_until <= end;
    bool acked = p->ack_every > 0 && p->next_ack <= end;
    if (comes && (!acked || p->alone_until < p->next_ack)) {
        p->now = p->alone_until;
        return 0;
    }
    if (!acked) {
        p->now = end;
        return 0;
    }
    if (p->next_ack > p->now) p->now = p->next_ack;
    p->next_ack += p->ack_every;
    p->room = p->window;
    return 1;
}

static int alone_send(void* ctx, const uint8_t* buf, size_t len) {
    alone_peer_t* p = ctx;
    (void)buf;
    size_t n = len < p->room ? len : p->room;
    TEST_ASSERT_TRUE_MESSAGE(n > 0, "send called without room");
    p->room -= n;
    p->sent += n;
    p->writes++;
    p->last_write_at = p->now;
    return (int)n;
}

static web_ui_tx_t alone_tx(alone_peer_t* p, web_ui_alone_t* alone) {
    web_ui_tx_t tx = {
        .ctx = p, .now_ms = alone_now, .wait_writable = alone_wait, .send = alone_send,
        .alone = alone,
    };
    return tx;
}

// A weak link: 2900 bytes acknowledged every 400 ms, so the 30000 bytes take 3.6 s.
#define WEAK_LINK .room = 5760, .window = 2900, .ack_every = 400, .next_ack = 400

// Nobody else there: the page arrives, after the usual deadline. Without the longer time the same
// load is cut off at 2 s, as before.
void test_web_ui_send_all_alone_takes_the_longer_time(void) {
    alone_peer_t p = {WEAK_LINK, .alone_until = -1};
    web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
    web_ui_tx_t tx = alone_tx(&p, &alone);
    TEST_ASSERT_EQUAL(WEB_UI_TX_OK, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_size_t(sizeof(page), p.sent);
    TEST_ASSERT_TRUE(p.now > 2000 && p.now < 8000);
    TEST_ASSERT_FALSE(alone.over);
    TEST_ASSERT_EQUAL_INT64(WEB_UI_ALONE_LOOK_MS, p.longest_wait);
    TEST_ASSERT_TRUE(p.longest_gap <= WEB_UI_ALONE_LOOK_MS);

    alone_peer_t q = {WEAK_LINK, .alone_until = -1};
    tx = alone_tx(&q, NULL);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_INT64(2000, q.now);
    TEST_ASSERT_EQUAL(0, q.checks);
}

// A browser that has gone, nobody else there: the load ends at the longer deadline, and somebody
// who came would have been noticed within WEB_UI_ALONE_LOOK_MS all the time.
void test_web_ui_send_all_alone_ends_at_the_longer_deadline(void) {
    alone_peer_t p = {.room = 5760, .alone_until = -1};
    web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
    web_ui_tx_t tx = alone_tx(&p, &alone);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_INT64(8000, p.now);
    TEST_ASSERT_EQUAL_size_t(5760, p.sent);
    TEST_ASSERT_EQUAL_INT64(WEB_UI_ALONE_LOOK_MS, p.longest_wait);
    TEST_ASSERT_TRUE(p.longest_gap <= WEB_UI_ALONE_LOOK_MS);
    // Already past it: nothing is even waited for.
    alone_peer_t q = {.now = 8000, .room = 5760, .alone_until = -1};
    web_ui_alone_t alone_q = {.check = alone_check, .deadline_ms = 8000};
    tx = alone_tx(&q, &alone_q);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, 10, 2048, 2000));
    TEST_ASSERT_EQUAL(0, q.writes);
}

// Somebody comes before the usual deadline: the load ends at that deadline, exactly as without
// the longer time, whenever before it they came (also from the very start).
void test_web_ui_send_all_somebody_before_the_deadline_waits_as_before(void) {
    static const int64_t comes_at[] = {0, 1, 950, 1999};
    for (size_t i = 0; i < sizeof(comes_at) / sizeof(comes_at[0]); i++) {
        alone_peer_t p = {WEAK_LINK, .alone_until = comes_at[i]};
        web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
        web_ui_tx_t tx = alone_tx(&p, &alone);
        TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
        TEST_ASSERT_EQUAL_INT64(2000, p.now);
        TEST_ASSERT_TRUE(alone.over);

        // The same link without the longer time: the same bytes at the same moments.
        alone_peer_t q = {WEAK_LINK, .alone_until = -1};
        tx = alone_tx(&q, NULL);
        TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
        TEST_ASSERT_EQUAL_INT64(q.now, p.now);
        TEST_ASSERT_EQUAL_size_t(q.sent, p.sent);
        TEST_ASSERT_EQUAL_INT64(q.last_write_at, p.last_write_at);
    }
}

// Somebody comes after the usual deadline, in the middle of a wait: the load ends at that very
// moment, and nothing more is written.
void test_web_ui_send_all_somebody_after_the_deadline_ends_the_load_at_once(void) {
    static const int64_t comes_at[] = {2000, 2001, 2650, 3333, 7999};
    for (size_t i = 0; i < sizeof(comes_at) / sizeof(comes_at[0]); i++) {
        // A link that is too slow even for the longer time.
        alone_peer_t p = {
            .room = 5760, .window = 2048, .ack_every = 1000, .next_ack = 1000,
            .alone_until = comes_at[i],
        };
        web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
        web_ui_tx_t tx = alone_tx(&p, &alone);
        TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
        TEST_ASSERT_EQUAL_INT64(comes_at[i], p.now);
        TEST_ASSERT_TRUE(p.last_write_at < comes_at[i]);
    }
}

// Room and somebody at the same moment: no write then (the check is asked again after the wait).
void test_web_ui_send_all_no_write_once_somebody_has_come(void) {
    alone_peer_t p = {
        .room = 0, .window = 2900, .ack_every = 500, .next_ack = 3000, .alone_until = 3000,
    };
    web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
    web_ui_tx_t tx = alone_tx(&p, &alone);
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_INT64(3000, p.now);
    TEST_ASSERT_EQUAL(0, p.writes);
}

// Somebody came and went: the usual deadline counts for the rest of the load, in a later call for
// the same load too, and the check is not asked again.
void test_web_ui_send_all_not_alone_once_is_for_the_rest_of_the_load(void) {
    alone_peer_t p = {WEAK_LINK, .alone_until = 300, .alone_again = 600};
    web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
    web_ui_tx_t tx = alone_tx(&p, &alone);
    // The head: goes out at once, while still alone.
    TEST_ASSERT_EQUAL(WEB_UI_TX_OK, web_ui_send_all(&tx, page, 200, 2048, 2000));
    TEST_ASSERT_FALSE(alone.over);
    // The page: somebody is there from 300 to 600 ms.
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_INT64(2000, p.now);
    TEST_ASSERT_TRUE(alone.over);
    TEST_ASSERT_EQUAL(0, p.checks_after_no);
    int checks = p.checks;
    TEST_ASSERT_EQUAL(WEB_UI_TX_TIMEOUT, web_ui_send_all(&tx, page, 10, 2048, 2000));
    TEST_ASSERT_EQUAL(checks, p.checks);
}

// With the longer time and nobody coming, a link that is good enough for the usual deadline sends
// the same bytes at the same moments as without it.
void test_web_ui_send_all_the_longer_time_changes_nothing_on_a_good_link(void) {
    alone_peer_t p = {.room = 5760, .window = 2900, .ack_every = 20, .next_ack = 20, .alone_until = -1};
    web_ui_alone_t alone = {.check = alone_check, .deadline_ms = 8000};
    web_ui_tx_t tx = alone_tx(&p, &alone);
    TEST_ASSERT_EQUAL(WEB_UI_TX_OK, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    alone_peer_t q = {.room = 5760, .window = 2900, .ack_every = 20, .next_ack = 20, .alone_until = -1};
    tx = alone_tx(&q, NULL);
    TEST_ASSERT_EQUAL(WEB_UI_TX_OK, web_ui_send_all(&tx, page, sizeof(page), 2048, 2000));
    TEST_ASSERT_EQUAL_INT64(q.now, p.now);
    TEST_ASSERT_EQUAL(q.writes, p.writes);
    TEST_ASSERT_EQUAL_size_t(sizeof(page), p.sent);
    TEST_ASSERT_TRUE(p.now < 2000);
}
