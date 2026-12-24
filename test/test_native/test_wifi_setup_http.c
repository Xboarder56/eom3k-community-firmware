/**
 * WiFi Setup: what the device answers on its own network (src/util/wifi_setup_http.c),
 * request bytes in and answer bytes out, as the socket layer calls it. The setup and nothing else
 * is served; a phone's check for a way out is sent to the page; a page from elsewhere gets nothing
 * done; what is cut short, too long or not HTTP is refused without reading past its end.
 */
#include "../../src/util/wifi_setup_http.c"

#include <stdio.h>
#include <stdlib.h>
#include <unity.h>

#define HOST "192.168.71.1"
#define PAGE_LEN 6789

static ws_view_t view;
static char out[WS_HTTP_OUT_MAX + 16];
static ws_ask_t ask;
static ws_http_reply_t reply;

static void http_fresh(ws_state_t state) {
    memset(&view, 0, sizeof(view));
    view.state = state;
    snprintf(view.ap_ssid, sizeof(view.ap_ssid), "EOM-7K4Q");
    snprintf(view.ap_pass, sizeof(view.ap_pass), "kmqw-hxtf-cnpa");
    snprintf(view.token, sizeof(view.token), "abcdefgh2345");
    view.phones = 1;
    view.scan = WS_SCAN_DONE;
    ws_list_renew(&view.list); // as after a scan
    ws_list_add(&view.list, (const uint8_t*)"Home", 4, -48, WS_SEC_PSK, 6);
    ws_list_add(&view.list, (const uint8_t*)"Cafe \"Q\"\\", 10, -70, WS_SEC_OPEN, 11);
}

// The answer to `request`, with guard bytes behind the buffer that must stay as they are.
static const char* send(const char* request) {
    memset(out, 0x5a, sizeof(out));
    size_t len = strlen(request);
    TEST_ASSERT_EQUAL(WS_HTTP_READY, ws_http_need(request, len));
    reply = ws_http_respond(&view, HOST, PAGE_LEN, request, len, out, WS_HTTP_OUT_MAX, &ask);
    TEST_ASSERT_TRUE(reply.len > 0 && reply.len < WS_HTTP_OUT_MAX);
    for (size_t i = WS_HTTP_OUT_MAX; i < sizeof(out); i++)
        TEST_ASSERT_EQUAL_HEX8(0x5a, out[i]);
    out[reply.len] = '\0';
    return out;
}

static const char* body(void) {
    const char* b = strstr(out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(b);
    return b + 4;
}

static const char* post(const char* path, const char* origin, const char* form) {
    static char request[1024];
    snprintf(
        request,
        sizeof(request),
        "POST %s HTTP/1.1\r\nHost: " HOST
        "\r\n%s%s%sContent-Type: application/x-www-form-urlencoded\r\n"
        "Content-Length: %u\r\n\r\n%s",
        path,
        origin ? "Origin: " : "",
        origin ? origin : "",
        origin ? "\r\n" : "",
        (unsigned)strlen(form),
        form
    );
    return send(request);
}

void test_wifi_setup_http_serves_the_page(void) {
    http_fresh(WS_WAIT_PAGE);
    const char* a =
        send("GET / HTTP/1.1\r\nHost: " HOST "\r\nUser-Agent: test\r\nAccept: */*\r\n\r\n");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 200 OK\r\n", a, 17);
    TEST_ASSERT_TRUE(reply.page);
    TEST_ASSERT_NOT_NULL(strstr(a, "Content-Length: 6789\r\n"));
    TEST_ASSERT_NOT_NULL(strstr(a, "Content-Encoding: gzip\r\n"));
    TEST_ASSERT_NOT_NULL(strstr(a, "Cache-Control: no-store\r\n"));
    // Nothing from elsewhere runs in the page, and no other page can put it in a frame.
    TEST_ASSERT_NOT_NULL(strstr(a, "Content-Security-Policy: default-src 'none';"));
    TEST_ASSERT_NOT_NULL(strstr(a, "frame-ancestors 'none'"));
    TEST_ASSERT_EQUAL_STRING("", body()); // the page's bytes follow from the socket layer
    TEST_ASSERT_EQUAL(WS_REQ_PAGE, ask.request);

    // The port may be named; what follows a "?" is not read.
    a = send("GET /?ws=evil&x=1 HTTP/1.1\r\nhost: " HOST ":80\r\n\r\n");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 200 OK\r\n", a, 17);
    TEST_ASSERT_TRUE(reply.page);
    a = send("HEAD / HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 200 OK\r\n", a, 17);
    TEST_ASSERT_FALSE(reply.page);
}

void test_wifi_setup_http_status_tells_the_page_how_things_are(void) {
    http_fresh(WS_CHOOSE);
    view.bt_paused = true;
    view.heap_low_kb = 37;
    snprintf(view.saved, sizeof(view.saved), "Old \"place\"");
    const char* a = send("GET /status HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 200 OK\r\n", a, 17);
    TEST_ASSERT_NOT_NULL(strstr(a, "Content-Type: application/json\r\n"));
    TEST_ASSERT_FALSE(reply.page);
    const char* b = body();
    char length[40];
    snprintf(length, sizeof(length), "Content-Length: %u\r\n", (unsigned)strlen(b));
    TEST_ASSERT_NOT_NULL(strstr(a, length));
    TEST_ASSERT_EQUAL_STRING(
        "{\"state\":\"choose\",\"ap\":\"EOM-7K4Q\",\"t\":\"abcdefgh2345\",\"phones\":1,\"bt\":true,"
        "\"scan\":\"done\",\"seen\":2,\"partial\":false,\"networks\":[{\"ssid\":\"Home\",\"rssi\":-"
        "48,\"sec\":"
        "\"psk\"},"
        "{\"ssid\":\"Cafe "
        "\\\"Q\\\"\\\\\",\"rssi\":-70,\"sec\":\"open\"}],\"saved\":\"Old \\\"place\\\"\","
        "\"ssid\":\"\",\"failure\":\"\",\"ip\":\"\",\"heap_low_kb\":37}",
        b
    );
    // A look for networks that failed is said, with the list from before.
    view.scan = WS_SCAN_FAILED;
    send("GET /status HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    ws_list_cut_short(&view.list);
    send("GET /status HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(strstr(
        body(), "\"scan\":\"failed\",\"seen\":2,\"partial\":true,\"networks\":[{\"ssid\":\"Home\""
    ));
    TEST_ASSERT_EQUAL(WS_REQ_PAGE, ask.request);
    // The setup network's password is on the device's screen, never in an answer.
    TEST_ASSERT_NULL(strstr(a, "kmqw"));
}

void test_wifi_setup_http_status_after_an_attempt(void) {
    http_fresh(WS_FAILED);
    snprintf(view.ssid, sizeof(view.ssid), "Home");
    view.failure = WS_FAIL_WRONG_PASSWORD;
    send("GET /status HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(strstr(body(), "\"state\":\"failed\""));
    TEST_ASSERT_NOT_NULL(
        strstr(body(), "\"ssid\":\"Home\",\"failure\":\"wrong_password\",\"ip\":\"\"")
    );
    TEST_ASSERT_EQUAL(WS_REQ_PAGE, ask.request);

    http_fresh(WS_JOINED);
    snprintf(view.ssid, sizeof(view.ssid), "Home");
    snprintf(view.ip, sizeof(view.ip), "192.168.1.20");
    send("GET /status HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(strstr(body(), "\"state\":\"joined\""));
    TEST_ASSERT_NOT_NULL(strstr(body(), "\"ip\":\"192.168.1.20\""));
    // The page has been told that it worked: the main task may close the network soon.
    TEST_ASSERT_EQUAL(WS_REQ_READ, ask.request);
}

void test_wifi_setup_http_names_with_anything_in_them_stay_json(void) {
    http_fresh(WS_CHOOSE);
    ws_list_clear(&view.list);
    // Twelve names of 32 bytes that all need escaping, the longest way: the answer still fits.
    for (int i = 0; i < WS_LIST_MAX; i++) {
        uint8_t name[32];
        memset(name, 0x01, sizeof(name));
        name[0] = (uint8_t)('A' + i);
        TEST_ASSERT_TRUE(
            ws_list_add(&view.list, name, sizeof(name), (int8_t)(-40 - i), WS_SEC_PSK, 1)
        );
    }
    // And the saved network's and the tried one's names, as long and as awkward.
    memset(view.saved, 0x01, WS_SSID_MAX);
    memset(view.ssid, 0x01, WS_SSID_MAX);
    send("GET /status HTTP/1.1\r\nHost: " HOST "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(strstr(body(), "\"saved\":\"\\u0001\\u0001"));
    TEST_ASSERT_NOT_NULL(strstr(body(), "{\"ssid\":\"A\\u0001\\u0001"));
    TEST_ASSERT_NOT_NULL(strstr(body(), "{\"ssid\":\"L\\u0001"));
    TEST_ASSERT_EQUAL('}', body()[strlen(body()) - 1]);
    for (const char* c = body(); *c != '\0'; c++)
        TEST_ASSERT_TRUE((unsigned char)*c >= 0x20);
}

void test_wifi_setup_http_sends_a_phones_check_to_the_page(void) {
    http_fresh(WS_WAIT_PAGE);
    // An iPhone and an Android phone ask a known address for a known answer after joining.
    const char* probes[] = {
        "GET /hotspot-detect.html HTTP/1.0\r\nHost: captive.apple.com\r\nUser-Agent: "
        "CaptiveNetworkSupport\r\n\r\n",
        "GET /generate_204 HTTP/1.1\r\nHost: connectivitycheck.gstatic.com\r\nConnection: "
        "close\r\n\r\n",
        "GET /generate_204 HTTP/1.1\r\nHost: www.google.com\r\n\r\n",
        "GET / HTTP/1.1\r\nHost: example.com\r\n\r\n",
        "GET /status HTTP/1.1\r\nHost: " HOST ".example.com\r\n\r\n",
        "GET / HTTP/1.1\r\nHost: " HOST ":8080\r\n\r\n",
        "GET / HTTP/1.1\r\nUser-Agent: none\r\n\r\n", // no host at all
        "HEAD / HTTP/1.1\r\nHost: example.com\r\n\r\n",
    };
    for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
        const char* a = send(probes[i]);
        TEST_ASSERT_EQUAL_STRING_LEN_MESSAGE("HTTP/1.1 302 Found\r\n", a, 20, probes[i]);
        TEST_ASSERT_NOT_NULL(strstr(a, "Location: http://" HOST "/\r\n"));
        TEST_ASSERT_FALSE(reply.page);
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
        // With a body, but for HEAD: an iPhone wants one to take it for a sign-in page.
        TEST_ASSERT_EQUAL(i == 7 ? 0 : 1, strlen(body()) > 0);
        // And nothing of the setup under another name.
        TEST_ASSERT_NULL(strstr(a, "abcdefgh2345"));
    }
}

void test_wifi_setup_http_serves_nothing_else(void) {
    http_fresh(WS_CHOOSE);
    const char* paths[] = { "/ws",      "/config",      "/api/config", "/index.html",
                            "/status/", "/favicon.ico", "//",          "/STATUS" };
    char request[128];
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        snprintf(request, sizeof(request), "GET %s HTTP/1.1\r\nHost: " HOST "\r\n\r\n", paths[i]);
        TEST_ASSERT_EQUAL_STRING_LEN_MESSAGE("HTTP/1.1 404 ", send(request), 13, paths[i]);
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    }
    TEST_ASSERT_EQUAL_STRING_LEN(
        "HTTP/1.1 405 ",
        send("PUT /join HTTP/1.1\r\nHost: " HOST "\r\nContent-Length: 0\r\n\r\n"),
        13
    );
    TEST_ASSERT_EQUAL_STRING_LEN(
        "HTTP/1.1 405 ", send("DELETE / HTTP/1.1\r\nHost: " HOST "\r\n\r\n"), 13
    );
    TEST_ASSERT_EQUAL_STRING_LEN(
        "HTTP/1.1 405 ", send("OPTIONS /join HTTP/1.1\r\nHost: " HOST "\r\n\r\n"), 13
    );
    TEST_ASSERT_EQUAL_STRING_LEN(
        "HTTP/1.1 404 ",
        send("POST /config HTTP/1.1\r\nHost: " HOST "\r\nContent-Length: 0\r\n\r\n"),
        13
    );
    // The status is for reading only.
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 404 ", post("/status", NULL, "t=abcdefgh2345"), 13);
    TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
}

void test_wifi_setup_http_join_takes_name_and_password(void) {
    http_fresh(WS_CHOOSE);
    const char* a =
        post("/join", "http://" HOST, "t=abcdefgh2345&s=Caf%C3%A9+%26+Bar&k=p%25ss+w%2Brd%3D1");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 200 OK\r\n", a, 17);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true}", body());
    TEST_ASSERT_EQUAL(WS_REQ_JOIN, ask.request);
    TEST_ASSERT_EQUAL_STRING("Caf\xc3\xa9 & Bar", ask.ssid);
    TEST_ASSERT_EQUAL_STRING("p%ss w+rd=1", ask.key);
    // The password goes in and never comes out.
    TEST_ASSERT_NULL(strstr(a, "ss w"));

    // The fields in another order, no origin named, an open network; after a failure too.
    http_fresh(WS_FAILED);
    post("/join", NULL, "k=&s=Guests&t=abcdefgh2345");
    TEST_ASSERT_EQUAL(WS_REQ_JOIN, ask.request);
    TEST_ASSERT_EQUAL_STRING("Guests", ask.ssid);
    TEST_ASSERT_EQUAL_STRING("", ask.key);
}

void test_wifi_setup_http_no_join_without_a_password_where_the_scan_heard_one(void) {
    http_fresh(WS_CHOOSE);
    ws_list_add(&view.list, (const uint8_t*)"Old", 3, -80, WS_SEC_UNSUPPORTED, 3);
    // "Home" was heard with a password: an open network of that name is not the one meant.
    const char* a = post("/join", "http://" HOST, "t=abcdefgh2345&s=Home&k=");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 409 ", a, 13);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"error\":\"needs_password\"}", body());
    TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    TEST_ASSERT_EQUAL_STRING("", ask.ssid);
    // Heard with security the device does not join: the same, with that reason.
    a = post("/join", "http://" HOST, "t=abcdefgh2345&s=Old&k=");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 409 ", a, 13);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"error\":\"security\"}", body());
    TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);

    // With its password; a network heard without one; one that was not heard (hidden): taken.
    post("/join", "http://" HOST, "t=abcdefgh2345&s=Home&k=correct+horse");
    TEST_ASSERT_EQUAL(WS_REQ_JOIN, ask.request);
    post("/join", "http://" HOST, "t=abcdefgh2345&s=Cafe+%22Q%22%5C&k=");
    TEST_ASSERT_EQUAL(WS_REQ_JOIN, ask.request);
    TEST_ASSERT_EQUAL_STRING("Cafe \"Q\"\\", ask.ssid);
    post("/join", "http://" HOST, "t=abcdefgh2345&s=Basement&k=");
    TEST_ASSERT_EQUAL(WS_REQ_JOIN, ask.request);

    // Before any look for networks has brought a result, nothing is known to be open.
    http_fresh(WS_CHOOSE);
    ws_list_clear(&view.list);
    a = post("/join", "http://" HOST, "t=abcdefgh2345&s=Basement&k=");
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 409 ", a, 13);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"error\":\"not_found\"}", body());
    TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    // With a password it is for the driver to find out: WPA2 or WPA3 only, whatever is in the air.
    post("/join", "http://" HOST, "t=abcdefgh2345&s=Basement&k=correct+horse");
    TEST_ASSERT_EQUAL(WS_REQ_JOIN, ask.request);
}

void test_wifi_setup_http_join_refuses_what_is_not_a_name_or_password(void) {
    http_fresh(WS_CHOOSE);
    const struct {
        const char* form;
        const char* error;
    } bad[] = {
        { "t=abcdefgh2345&k=12345678", "bad_name" }, // no name
        { "t=abcdefgh2345&s=&k=12345678", "bad_name" },
        { "t=abcdefgh2345&s=Home", "bad_password" },            // no password field at all
        { "t=abcdefgh2345&s=Home&k=1234567", "bad_password" },  // too short
        { "t=abcdefgh2345&s=Home%00x&k=12345678", "bad_name" }, // a NUL
        { "t=abcdefgh2345&s=Home%zz&k=12345678", "bad_name" },  // not an escape
        { "t=abcdefgh2345&s=Home%4&k=12345678", "bad_name" },   // cut short
        { "t=abcdefgh2345&s=%ff%fe&k=12345678", "bad_name" },   // not UTF-8
        { "t=abcdefgh2345&s=012345678901234567890123456789012&k=12345678", "bad_name" }, // 33 bytes
        { "t=abcdefgh2345&s=Home&k="
          "12345678901234567890123456789012345678901234567890123456789012345",
          "bad_password" },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        const char* a = post("/join", NULL, bad[i].form);
        TEST_ASSERT_EQUAL_STRING_LEN_MESSAGE("HTTP/1.1 400 ", a, 13, bad[i].form);
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(body(), bad[i].error), bad[i].form);
        // Nothing of it is handed on, not even to be thrown away later.
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
        for (size_t k = 0; k < sizeof(ask); k++)
            TEST_ASSERT_EQUAL(0, ((const char*)&ask)[k]);
    }
}

void test_wifi_setup_http_a_page_from_elsewhere_gets_nothing_done(void) {
    http_fresh(WS_CHOOSE);
    const char* form = "t=abcdefgh2345&s=Home&k=12345678";
    // Without the token, with a wrong one, with one that only begins right.
    const char* forms[] = { "s=Home&k=12345678",
                            "t=&s=Home&k=12345678",
                            "t=abcdefgh2346&s=Home&k=12345678",
                            "t=abcdefgh234&s=Home&k=12345678",
                            "t=abcdefgh23456&s=Home&k=12345678",
                            "x=abcdefgh2345&s=Home&k=12345678" };
    for (size_t i = 0; i < sizeof(forms) / sizeof(forms[0]); i++) {
        TEST_ASSERT_EQUAL_STRING_LEN_MESSAGE(
            "HTTP/1.1 403 ", post("/join", NULL, forms[i]), 13, forms[i]
        );
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    }
    // With the token, but the browser says the request comes from another page.
    const char* origins[] = {
        "http://evil.example",          "null", "https://" HOST, "http://" HOST ":8080",
        "http://" HOST ".evil.example", ""
    };
    for (size_t i = 0; i < sizeof(origins) / sizeof(origins[0]); i++) {
        TEST_ASSERT_EQUAL_STRING_LEN_MESSAGE(
            "HTTP/1.1 403 ", post("/join", origins[i], form), 13, origins[i]
        );
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
        TEST_ASSERT_EQUAL_STRING_LEN(
            "HTTP/1.1 403 ", post("/end", origins[i], "t=abcdefgh2345"), 13
        );
        TEST_ASSERT_EQUAL_STRING_LEN(
            "HTTP/1.1 403 ", post("/scan", origins[i], "t=abcdefgh2345"), 13
        );
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    }
    // Under another host name (a name pointed at the device): refused, and not sent to the page.
    const char* a = send(
        "POST /join HTTP/1.1\r\nHost: evil.example\r\nContent-Length: "
        "32\r\n\r\nt=abcdefgh2345&s=Home&k=12345678"
    );
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 403 ", a, 13);
    TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    // A setup that has ended has no token: an empty one opens nothing.
    view.token[0] = '\0';
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 403 ", post("/join", NULL, "t=&s=Home&k=12345678"), 13);
    TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
}

void test_wifi_setup_http_scan_and_end(void) {
    http_fresh(WS_CHOOSE);
    TEST_ASSERT_EQUAL_STRING_LEN(
        "HTTP/1.1 200 OK\r\n", post("/scan", "http://" HOST, "t=abcdefgh2345"), 17
    );
    TEST_ASSERT_EQUAL(WS_REQ_SCAN, ask.request);
    TEST_ASSERT_EQUAL_STRING_LEN(
        "HTTP/1.1 200 OK\r\n", post("/end", "http://" HOST, "t=abcdefgh2345"), 17
    );
    TEST_ASSERT_EQUAL(WS_REQ_END, ask.request);
    // While a network is tried, or after it was joined: no scan, no other join, but Cancel still.
    const ws_state_t busy[] = { WS_JOINING, WS_JOINED, WS_STARTING, WS_DONE, WS_OFF };
    for (size_t i = 0; i < sizeof(busy) / sizeof(busy[0]); i++) {
        view.state = busy[i];
        TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 409 ", post("/scan", NULL, "t=abcdefgh2345"), 13);
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
        TEST_ASSERT_EQUAL_STRING_LEN(
            "HTTP/1.1 409 ", post("/join", NULL, "t=abcdefgh2345&s=Home&k=12345678"), 13
        );
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
        TEST_ASSERT_EQUAL_STRING("", ask.key);
        TEST_ASSERT_EQUAL_STRING_LEN(
            "HTTP/1.1 200 OK\r\n", post("/end", NULL, "t=abcdefgh2345"), 17
        );
        TEST_ASSERT_EQUAL(WS_REQ_END, ask.request);
    }
}

void test_wifi_setup_http_waits_for_the_whole_request(void) {
    const char* request = "POST /join HTTP/1.1\r\nHost: " HOST
                          "\r\nContent-Length: 32\r\n\r\nt=abcdefgh2345&s=Home&k=12345678";
    size_t len = strlen(request);
    // Every beginning of it is "not yet", and answered as a bad request if it were handed in.
    http_fresh(WS_CHOOSE);
    for (size_t n = 0; n < len; n++) {
        TEST_ASSERT_EQUAL_MESSAGE(WS_HTTP_MORE, ws_http_need(request, n), "cut short");
        reply = ws_http_respond(&view, HOST, PAGE_LEN, request, n, out, WS_HTTP_OUT_MAX, &ask);
        TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 400 ", out, 13);
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    }
    TEST_ASSERT_EQUAL(WS_HTTP_READY, ws_http_need(request, len));
}

void test_wifi_setup_http_refuses_what_is_too_long_or_not_http(void) {
    char big[WS_HTTP_REQ_MAX + 64];
    // A head that never ends.
    memset(big, 'a', sizeof(big));
    memcpy(big, "GET / HTTP/1.1\r\nX: ", 19);
    TEST_ASSERT_EQUAL(WS_HTTP_MORE, ws_http_need(big, WS_HTTP_REQ_MAX - 1));
    TEST_ASSERT_EQUAL(WS_HTTP_BAD, ws_http_need(big, WS_HTTP_REQ_MAX));
    // A body longer than a name and a password can be.
    const char* long_body = "POST /join HTTP/1.1\r\nHost: " HOST "\r\nContent-Length: 513\r\n\r\n";
    TEST_ASSERT_EQUAL(WS_HTTP_BAD, ws_http_need(long_body, strlen(long_body)));
    const char* bad[] = {
        "POST /join HTTP/1.1\r\nHost: " HOST "\r\nContent-Length: 99999999999999999999\r\n\r\n",
        "POST /join HTTP/1.1\r\nHost: " HOST "\r\nContent-Length: -1\r\n\r\n",
        "POST /join HTTP/1.1\r\nHost: " HOST
        "\r\nContent-Length: 4\r\nContent-Length: 400\r\n\r\nt=ab",
        "POST /join HTTP/1.1\r\nHost: " HOST "\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
        "GET / HTTP/1.1\r\nHost: " HOST "\r\nHost: evil.example\r\n\r\n", // which one would count?
        "GET /\r\n\r\n",
        "GET / FTP/1.1\r\nHost: " HOST "\r\n\r\n",
        "\r\n\r\n",
        " / HTTP/1.1\r\n\r\n",
        "GET / HTTP/1.1\r\nno colon here\r\n\r\n",
        "GET / HTTP/1.1\nHost: " HOST "\n\r\n\r\n",
    };
    http_fresh(WS_CHOOSE);
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_EQUAL_MESSAGE(WS_HTTP_BAD, ws_http_need(bad[i], strlen(bad[i])), bad[i]);
        reply = ws_http_respond(
            &view, HOST, PAGE_LEN, bad[i], strlen(bad[i]), out, WS_HTTP_OUT_MAX, &ask
        );
        TEST_ASSERT_EQUAL_STRING_LEN_MESSAGE("HTTP/1.1 400 ", out, 13, bad[i]);
        TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
    }
    char refused[256];
    size_t n = ws_http_refuse(refused, sizeof(refused));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_STRING_LEN("HTTP/1.1 400 ", refused, 13);
    TEST_ASSERT_EQUAL(0, ws_http_refuse(refused, 64)); // no room: nothing, not half an answer
}

// Thousands of requests that are almost right, and of bytes that are nothing: every one gets an
// answer or a "not yet", nothing is written past the buffer, and nothing is asked of the device
// that was not asked for in so many words. Under the address checker, tools/wifi-setup/check.sh
// also sees every byte read.
void test_wifi_setup_http_stands_up_to_broken_requests(void) {
    const char* good = "POST /join HTTP/1.1\r\nHost: " HOST "\r\nOrigin: http://" HOST
                       "\r\nContent-Length: 32\r\n\r\nt=abcdefgh2345&s=Home&k=12345678";
    size_t len = strlen(good);
    http_fresh(WS_CHOOSE);
    srandom(20261223);
    int joins = 0;
    for (int round = 0; round < 20000; round++) {
        // Its own exact size on the heap, so that a read past the end is seen.
        size_t n = round % 4 == 3 ? (size_t)(random() % 300) : len;
        char* request = malloc(n + 1);
        if (round % 4 == 3) {
            for (size_t i = 0; i < n; i++)
                request[i] = (char)random();
        } else {
            memcpy(request, good, len);
            int changes = 1 + (int)(random() % 3);
            for (int c = 0; c < changes; c++)
                request[random() % len] = (char)random();
        }
        memset(out, 0x5a, sizeof(out));
        ws_http_need_t need = ws_http_need(request, n);
        reply = ws_http_respond(&view, HOST, PAGE_LEN, request, n, out, WS_HTTP_OUT_MAX, &ask);
        TEST_ASSERT_TRUE(reply.len <= WS_HTTP_OUT_MAX);
        for (size_t i = WS_HTTP_OUT_MAX; i < sizeof(out); i++)
            TEST_ASSERT_EQUAL_HEX8(0x5a, out[i]);
        if (need != WS_HTTP_READY) TEST_ASSERT_EQUAL(WS_REQ_NONE, ask.request);
        if (ask.request == WS_REQ_JOIN) {
            joins++;
            TEST_ASSERT_EQUAL(WS_INPUT_OK, ws_check_input(ask.ssid, ask.key));
        } else {
            TEST_ASSERT_EQUAL_STRING("", ask.key);
        }
        free(request);
    }
    TEST_ASSERT_TRUE(joins > 0); // some changes hit nothing that matters
}

void test_wifi_setup_http_only_the_devices_own_network_counts(void) {
    const uint8_t ap[4] = { 192, 168, 71, 1 };
    const uint8_t phone[4] = { 192, 168, 71, 2 };
    const uint8_t home_device[4] = { 192, 168, 1, 20 }; // the device's address in the home network
    const uint8_t home_pc[4] = { 192, 168, 1, 50 };
    const uint8_t net[4] = { 192, 168, 71, 0 };
    const uint8_t all[4] = { 192, 168, 71, 255 };
    TEST_ASSERT_TRUE(ws_http_from_ap(ap, phone, ap));
    // Asked over the home network, at the device's address there.
    TEST_ASSERT_FALSE(ws_http_from_ap(home_device, home_pc, ap));
    // Sent from the home network to the setup network's address.
    TEST_ASSERT_FALSE(ws_http_from_ap(ap, home_pc, ap));
    TEST_ASSERT_FALSE(ws_http_from_ap(home_device, phone, ap));
    // Not a phone's address.
    TEST_ASSERT_FALSE(ws_http_from_ap(ap, ap, ap));
    TEST_ASSERT_FALSE(ws_http_from_ap(ap, net, ap));
    TEST_ASSERT_FALSE(ws_http_from_ap(ap, all, ap));
}
