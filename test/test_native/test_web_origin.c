/**
 * Whose page opened a WebSocket (src/util/web_origin.c): firmware updates are for the device's own.
 */
#include "../../src/util/web_origin.c"

#include <unity.h>

static web_origin_self_t self;

static void _is_own(const char* origin) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(WEB_ORIGIN_OWN, web_origin_check(origin, &self), origin);
}
static void _is_foreign(const char* origin) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(WEB_ORIGIN_FOREIGN, web_origin_check(origin, &self), origin);
}
static void _plain(void) {
    self = (web_origin_self_t){ false, 80, "192.168.1.20", "eom3k" };
}

void test_web_origin_own_addresses(void) {
    _plain();
    _is_own("http://192.168.1.20");
    _is_own("http://192.168.1.20:80");
    _is_own("http://eom3k.local");
    // Case and a trailing dot.
    _is_own("HTTP://EOM3K.Local");
    _is_own("http://eom3k.local.");
    _is_own("http://eom3k.local.:80");
}

void test_web_origin_scheme_and_port(void) {
    _plain();
    _is_foreign("https://eom3k.local");
    _is_foreign("http://eom3k.local:8080");
    _is_foreign("http://192.168.1.20:443");
    _is_foreign("ws://eom3k.local");
    _is_foreign("file://eom3k.local");
    self.port = 8080;
    _is_own("http://eom3k.local:8080");
    _is_foreign("http://eom3k.local");
    _is_foreign("http://eom3k.local:80");
    self.https = true;
    self.port = 443;
    _is_own("https://eom3k.local");
    _is_own("https://192.168.1.20:443");
    _is_foreign("http://eom3k.local");
    _is_foreign("http://eom3k.local:443");
    self.port = 8443;
    _is_own("https://eom3k.local:8443");
}

void test_web_origin_foreign_sites(void) {
    _plain();
    _is_foreign("http://evil.example"); // also with DNS rebinding: Host would say the same
    _is_foreign("http://192.168.1.2");
    _is_foreign("http://192.168.1.200");
    _is_foreign("http://192.168.1.20.evil.example");
    _is_foreign("http://eom3k.local.evil.example");
    _is_foreign("http://eom3k.evil.example");
    _is_foreign("http://evil-eom3k.local");
    _is_foreign("http://eom3k.lan");       // the router's own name for it
    _is_foreign("http://eom3k");           // resolved by DNS, if at all
    _is_foreign("http://eom3k.");
    _is_foreign("http://espressif");       // what the router is told
    _is_foreign("http://localhost");
    _is_foreign("http://[fe80::1]");
}

void test_web_origin_malformed(void) {
    _plain();
    static const char* const bad[] = {
        "null", "", " ", "http:", "http://", "http://.", "http://..", "http://:80", "eom3k.local", "//eom3k.local",
        "http:/eom3k.local", "http://eom3k.local/", "http://eom3k.local/x", "http://eom3k.local?", "http://eom3k.local#",
        "http://x@eom3k.local", "http://eom3k.local@evil.example", "http://eom3k.local:", "http://eom3k.local:x",
        "http://eom3k.local:80x", "http://eom3k.local:-80", "http://eom3k.local:+80", "http://eom3k.local:000080",
        "http://eom3k.local:65616", // 80 in 16 bits
        "http://eom3k.local:80:80", "http://eom3k.local..", "http://eom3k.local ", " http://eom3k.local",
        "http://eom3k.local http://evil.example", "http://evil.example, http://eom3k.local", "http://.local",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) _is_foreign(bad[i]);
}

void test_web_origin_no_header(void) {
    _plain();
    TEST_ASSERT_EQUAL_INT(WEB_ORIGIN_NONE, web_origin_check(NULL, &self));
}

void test_web_origin_names_we_do_not_have(void) {
    // mDNS off, no address yet.
    self = (web_origin_self_t){ false, 80, "", "" };
    _is_foreign("http://");
    _is_foreign("http://.local");
    _is_foreign("http://eom3k.local");
    self = (web_origin_self_t){ false, 80, NULL, NULL };
    _is_foreign("http://192.168.1.20");
    // Any client can set the Host Name: it must not let a site in.
    self = (web_origin_self_t){ false, 80, "192.168.1.20", "evil.example" };
    _is_foreign("http://evil.example");
    _is_foreign("http://evil.example.local");
    _is_own("http://192.168.1.20");
}

void test_web_origin_who_may_update(void) {
    _plain();
    TEST_ASSERT_TRUE(web_origin_may_update("http://eom3k.local", "192.168.1.7", &self));
    TEST_ASSERT_TRUE(web_origin_may_update(NULL, "192.168.1.7", &self));
    TEST_ASSERT_TRUE(web_origin_may_update(NULL, "192.168.1.2", &self));
    TEST_ASSERT_FALSE(web_origin_may_update("http://evil.example", "192.168.1.7", &self));
    TEST_ASSERT_FALSE(web_origin_may_update("null", "192.168.1.7", &self));
    // A plugin on the device that connects to the device, whatever Origin it writes.
    static const char* const itself[] = { "192.168.1.20", "127.0.0.1", "127.1.2.3", "", NULL };
    for (size_t i = 0; i < 5; i++) {
        TEST_ASSERT_FALSE(web_origin_may_update(NULL, itself[i], &self));
        TEST_ASSERT_FALSE(web_origin_may_update("http://eom3k.local", itself[i], &self));
    }
}
