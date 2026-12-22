/**
 * Whose page opened a WebSocket (src/util/web_origin.c): firmware updates are for the device's own.
 */
#include "../../src/util/web_origin.c"

#include <stdio.h>
#include <unity.h>

static web_origin_self_t self;

/** The device as it is, asked with this Host and X-Forwarded-Host. */
static void _asked(const char* host, const char* forwarded_host) {
    self = (web_origin_self_t){ host, forwarded_host, false, 80, "192.168.1.20", "eom3k" };
}
static void _is(web_origin_t want, const char* origin) {
    char what[400];
    snprintf(
        what, sizeof(what), "%s at Host %s, X-Forwarded-Host %s", origin, self.host ? self.host : "-",
        self.forwarded_host ? self.forwarded_host : "-"
    );
    TEST_ASSERT_EQUAL_INT_MESSAGE(want, web_origin_check(origin, &self), what);
}
#define OWN(origin) _is(WEB_ORIGIN_OWN, origin)
#define FOREIGN(origin) _is(WEB_ORIGIN_FOREIGN, origin)

void test_web_origin_host_of_the_request(void) {
    // Whatever the name is: a bare one, a router's, somebody's DynDNS.
    static const char* const names[] = { "192.168.1.20", "eom3k.local", "eom3k", "eom3k.lan", "home.example.org" };
    char origin[64];
    for (size_t i = 0; i < 5; i++) {
        _asked(names[i], NULL);
        snprintf(origin, sizeof(origin), "http://%s", names[i]);
        OWN(origin);
        FOREIGN("http://evil.example");
    }
    // Letter case and a dot at the end, on either side.
    _asked("EOM3K.Lan", NULL);
    OWN("HTTP://eom3k.lan");
    OWN("http://eom3k.lan.");
    _asked("eom3k.lan.:80", NULL);
    OWN("http://EOM3K.lan");
}

void test_web_origin_ports(void) {
    // Host with the default port and without.
    _asked("eom3k.lan", NULL);
    OWN("http://eom3k.lan:80");
    FOREIGN("http://eom3k.lan:8080");
    _asked("eom3k.lan:80", NULL);
    OWN("http://eom3k.lan");
    OWN("http://eom3k.lan:80");
    FOREIGN("http://eom3k.lan:81");
    // A port forward: another port outside than the server's 80.
    _asked("home.example.org:8123", NULL);
    OWN("http://home.example.org:8123");
    FOREIGN("http://home.example.org");
    FOREIGN("http://home.example.org:80");
    FOREIGN("http://home.example.org:8124");
}

void test_web_origin_behind_a_proxy(void) {
    // https at the proxy, http to the device. Host passed on, with and without a port.
    _asked("eom.example.org", NULL);
    OWN("https://eom.example.org");
    OWN("https://eom.example.org:443");
    FOREIGN("https://evil.example");
    _asked("eom.example.org:443", NULL);
    OWN("https://eom.example.org");
    _asked("eom.example.org:8443", NULL);
    OWN("https://eom.example.org:8443");
    FOREIGN("https://eom.example.org");
    // Host replaced, the first one in X-Forwarded-Host.
    _asked("192.168.1.20", "eom.example.org");
    OWN("https://eom.example.org");
    FOREIGN("https://evil.example");
    _asked("192.168.1.20", "eom.example.org:8443");
    OWN("https://eom.example.org:8443");
    _asked("192.168.1.20", "eom.example.org, inner.lan");
    OWN("https://eom.example.org");
    FOREIGN("http://inner.lan");
    _asked("192.168.1.20", " EOM.example.org ,inner.lan");
    OWN("https://eom.example.org");
    _asked("192.168.1.20", ", inner.lan");
    FOREIGN("http://inner.lan");
    // Host replaced and nothing said: cannot be told from another site.
    _asked("192.168.1.20", NULL);
    FOREIGN("https://eom.example.org");
    _asked("192.168.1.20", "");
    FOREIGN("https://eom.example.org");
}

void test_web_origin_ipv6(void) {
    _asked("[fe80::1]", NULL);
    OWN("http://[fe80::1]");
    OWN("http://[FE80::1]:80");
    FOREIGN("http://[fe80::2]");
    FOREIGN("http://fe80::1");
    _asked("[2001:db8::20]:8080", NULL);
    OWN("http://[2001:db8::20]:8080");
    FOREIGN("http://[2001:db8::20]");
    static const char* const bad[] = { "http://[", "http://[]", "http://[fe80::1", "http://[fe80::1]x", "http://[fe80::1]:", "http://[fe80::g]" };
    for (size_t i = 0; i < 6; i++) {
        _asked(bad[i] + 7, NULL);
        FOREIGN(bad[i]);
    }
}

void test_web_origin_own_address_whatever_host_says(void) {
    const char* const hosts[] = { NULL, "", "something.else", "a b", "a,b" };
    for (size_t i = 0; i < 5; i++) {
        _asked(hosts[i], NULL);
        OWN("http://192.168.1.20");
        OWN("http://eom3k.local");
        OWN("http://EOM3K.local.:80");
        FOREIGN("https://eom3k.local");
        FOREIGN("http://eom3k.local:8080");
        FOREIGN("http://eom3k");
        FOREIGN("http://192.168.1.2");
        FOREIGN("http://192.168.1.200");
        FOREIGN("http://evil-eom3k.local");
        FOREIGN("http://eom3k.local.evil.example");
        FOREIGN("http://.local");
    }
    _asked(NULL, NULL);
    self.https = true;
    self.port = 8443;
    OWN("https://eom3k.local:8443");
    FOREIGN("http://eom3k.local:8443");
    // mDNS off, no address yet, a Host Name that is no single label.
    self = (web_origin_self_t){ NULL, NULL, false, 80, "", "" };
    FOREIGN("http://.local");
    FOREIGN("http://eom3k.local");
    self = (web_origin_self_t){ NULL, NULL, false, 80, NULL, NULL };
    FOREIGN("http://192.168.1.20");
    self = (web_origin_self_t){ NULL, NULL, false, 80, "192.168.1.20", "evil.example" };
    FOREIGN("http://evil.example");
    FOREIGN("http://evil.example.local");
}

void test_web_origin_malformed(void) {
    static const char* const bad[] = {
        "null", "", " ", "http:", "http://", "http://.", "http://..", "http://:80", "eom3k.local", "//eom3k.local",
        "http:/eom3k.local", "http://eom3k.local/", "http://eom3k.local/x", "http://eom3k.local?", "http://eom3k.local#",
        "http://x@eom3k.local", "http://eom3k.local@evil.example", "http://eom3k.local:", "http://eom3k.local:x",
        "http://eom3k.local:80x", "http://eom3k.local:-80", "http://eom3k.local:+80", "http://eom3k.local:000080",
        "http://eom3k.local:65616", // 80 in 16 bits
        "http://eom3k.local:0", "http://eom3k.local:80:80", "http://eom3k.local..", "http://eom3k.local ",
        " http://eom3k.local", "http://eom3k.local http://evil.example", "http://evil.example, http://eom3k.local",
        "ws://eom3k.local", "file://eom3k.local", "file://",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        _asked("eom3k.local", NULL);
        FOREIGN(bad[i]);
        // Not even when the other headers say the same.
        _asked(bad[i], bad[i]);
        FOREIGN(bad[i]);
        const char* host = strstr(bad[i], "//");
        if (host == NULL || strchr(host, ',') != NULL) continue;
        _asked(host + 2, host + 2);
        if (strncmp(bad[i], "http://", 7) == 0) FOREIGN(bad[i]);
    }
}

void test_web_origin_no_header(void) {
    _asked("192.168.1.20", NULL);
    TEST_ASSERT_EQUAL_INT(WEB_ORIGIN_NONE, web_origin_check(NULL, &self));
}

void test_web_origin_who_may_update(void) {
    _asked("eom3k.lan", NULL);
    TEST_ASSERT_TRUE(web_origin_may_update("http://eom3k.lan", "192.168.1.7", &self));
    TEST_ASSERT_TRUE(web_origin_may_update(NULL, "192.168.1.7", &self));
    TEST_ASSERT_TRUE(web_origin_may_update(NULL, "192.168.1.2", &self));
    TEST_ASSERT_FALSE(web_origin_may_update("http://evil.example", "192.168.1.7", &self));
    TEST_ASSERT_FALSE(web_origin_may_update("null", "192.168.1.7", &self));
    // A plugin on the device that connects to the device, whatever it writes.
    static const char* const itself[] = { "192.168.1.20", "127.0.0.1", "127.1.2.3", "", NULL };
    for (size_t i = 0; i < 5; i++) {
        TEST_ASSERT_FALSE(web_origin_may_update(NULL, itself[i], &self));
        TEST_ASSERT_FALSE(web_origin_may_update("http://eom3k.lan", itself[i], &self));
    }
}
