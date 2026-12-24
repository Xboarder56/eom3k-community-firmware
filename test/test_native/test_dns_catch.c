/**
 * The name answers of WiFi Setup's own network (src/util/dns_catch.c): every name is the device.
 */
#include "../../src/util/dns_catch.c"

#include <stdlib.h>
#include <unity.h>

static const uint8_t DEVICE[4] = { 192, 168, 71, 1 };

// A question for `name` ("captive.apple.com") of `type`, as a phone sends it. Returns its length.
static size_t dns_question(uint8_t* q, const char* name, unsigned type) {
    const uint8_t head[12] = {
        0xab, 0xcd, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0
    }; // recursion desired
    memcpy(q, head, 12);
    size_t n = 12;
    while (*name != '\0') {
        const char* dot = strchr(name, '.');
        size_t label = dot != NULL ? (size_t)(dot - name) : strlen(name);
        q[n++] = (uint8_t)label;
        memcpy(q + n, name, label);
        n += label;
        name += label + (dot != NULL ? 1 : 0);
    }
    q[n++] = 0;
    q[n++] = (uint8_t)(type >> 8);
    q[n++] = (uint8_t)type;
    q[n++] = 0;
    q[n++] = 1;
    return n;
}

void test_dns_catch_every_name_is_the_device(void) {
    uint8_t q[128], a[128];
    const char* names[] = {
        "captive.apple.com", "connectivitycheck.gstatic.com", "www.google.com", "x", "eom3k.local"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        size_t n = dns_question(q, names[i], 1);
        size_t len = dns_catch_answer(q, n, DEVICE, a, sizeof(a));
        TEST_ASSERT_EQUAL(n + 16, len);
        TEST_ASSERT_EQUAL_HEX8(0xab, a[0]); // the question's number
        TEST_ASSERT_EQUAL_HEX8(0xcd, a[1]);
        TEST_ASSERT_EQUAL_HEX8(0x85, a[2]); // an answer, authoritative, recursion desired as asked
        TEST_ASSERT_EQUAL_HEX8(0x80, a[3]); // no error
        const uint8_t counts[8] = { 0, 1, 0, 1, 0, 0, 0, 0 };
        TEST_ASSERT_EQUAL_HEX8_ARRAY(counts, a + 4, 8);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(q + 12, a + 12, n - 12); // the question again
        const uint8_t record[16] = { 0xc0,          12, 0, 1,   0,   1,  0, 0, 0,
                                     DNS_CATCH_TTL, 0,  4, 192, 168, 71, 1 };
        TEST_ASSERT_EQUAL_HEX8_ARRAY(record, a + n, 16);
    }
}

void test_dns_catch_other_questions_get_no_record_and_no_wait(void) {
    uint8_t q[128], a[128];
    const unsigned types[] = { 28 /* IPv6 */,
                               65 /* HTTPS */,
                               16 /* TXT */,
                               12 /* PTR */,
                               255 /* any */ };
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        size_t n = dns_question(q, "captive.apple.com", types[i]);
        size_t len = dns_catch_answer(q, n, DEVICE, a, sizeof(a));
        TEST_ASSERT_EQUAL(n, len); // the question, and nothing after it
        TEST_ASSERT_EQUAL_HEX8(0x80, a[3]);
        const uint8_t counts[8] = { 0, 1, 0, 0, 0, 0, 0, 0 };
        TEST_ASSERT_EQUAL_HEX8_ARRAY(counts, a + 4, 8);
    }
    // An address, but not of the internet class.
    size_t n = dns_question(q, "captive.apple.com", 1);
    q[n - 1] = 3;
    TEST_ASSERT_EQUAL(n, dns_catch_answer(q, n, DEVICE, a, sizeof(a)));
}

void test_dns_catch_extras_of_the_question_are_left_out(void) {
    uint8_t q[128], a[128];
    size_t n = dns_question(q, "captive.apple.com", 1);
    // One additional record (the size a phone accepts), as phones send it.
    q[11] = 1;
    const uint8_t opt[11] = { 0, 0, 41, 0x10, 0, 0, 0, 0, 0, 0, 0 };
    memcpy(q + n, opt, sizeof(opt));
    size_t len = dns_catch_answer(q, n + sizeof(opt), DEVICE, a, sizeof(a));
    TEST_ASSERT_EQUAL(n + 16, len);
    TEST_ASSERT_EQUAL(0, a[10]);
    TEST_ASSERT_EQUAL(0, a[11]);
}

void test_dns_catch_what_is_not_a_question_gets_no_answer(void) {
    uint8_t q[400], a[400];
    size_t n = dns_question(q, "captive.apple.com", 1);
    TEST_ASSERT_EQUAL(0, dns_catch_answer(NULL, n, DEVICE, a, sizeof(a)));
    // Cut short anywhere: none.
    for (size_t cut = 0; cut < n; cut++) {
        uint8_t* exact = malloc(cut + 1);
        memcpy(exact, q, cut);
        TEST_ASSERT_EQUAL(0, dns_catch_answer(exact, cut, DEVICE, a, sizeof(a)));
        free(exact);
    }
    // An answer (somebody else's, or our own sent back).
    q[2] |= 0x80;
    TEST_ASSERT_EQUAL(0, dns_catch_answer(q, n, DEVICE, a, sizeof(a)));
    q[2] &= 0x7f;
    // A pointer where a name should be, and a label that is too long.
    q[12] = 0xc0;
    TEST_ASSERT_EQUAL(0, dns_catch_answer(q, n, DEVICE, a, sizeof(a)));
    q[12] = 64;
    TEST_ASSERT_EQUAL(0, dns_catch_answer(q, n, DEVICE, a, sizeof(a)));
    // A name longer than a name may be.
    memset(q + 12, 0, sizeof(q) - 12);
    size_t at = 12;
    for (int i = 0; i < 5; i++) {
        q[at++] = 60;
        memset(q + at, 'a', 60);
        at += 60;
    }
    q[at++] = 0;
    q[at + 1] = 1;
    q[at + 3] = 1;
    TEST_ASSERT_EQUAL(0, dns_catch_answer(q, at + 4, DEVICE, a, sizeof(a)));
    // No room for the answer.
    n = dns_question(q, "captive.apple.com", 1);
    TEST_ASSERT_EQUAL(0, dns_catch_answer(q, n, DEVICE, a, n + 15));
    TEST_ASSERT_EQUAL(n + 16, dns_catch_answer(q, n, DEVICE, a, n + 16));
    TEST_ASSERT_EQUAL(0, dns_catch_answer(q, n, DEVICE, NULL, 0));
}

void test_dns_catch_says_so_when_it_cannot_answer(void) {
    uint8_t q[128], a[128];
    size_t n = dns_question(q, "captive.apple.com", 1);
    // Two questions in one: a format error, the head only.
    q[5] = 2;
    TEST_ASSERT_EQUAL(12, dns_catch_answer(q, n, DEVICE, a, sizeof(a)));
    TEST_ASSERT_EQUAL_HEX8(0x81, a[3]);
    TEST_ASSERT_EQUAL(0, a[5]);
    TEST_ASSERT_EQUAL(0, a[7]);
    q[5] = 0;
    TEST_ASSERT_EQUAL(12, dns_catch_answer(q, 12, DEVICE, a, sizeof(a)));
    TEST_ASSERT_EQUAL_HEX8(0x81, a[3]);
    // Not a look-up (a status request): not implemented.
    q[5] = 1;
    q[2] = 0x10;
    TEST_ASSERT_EQUAL(12, dns_catch_answer(q, n, DEVICE, a, sizeof(a)));
    TEST_ASSERT_EQUAL_HEX8(0x94, a[2]); // an answer to that kind of request
    TEST_ASSERT_EQUAL_HEX8(0x84, a[3]);
}

void test_dns_catch_stands_up_to_anything(void) {
    uint8_t a[64];
    srandom(53);
    for (int round = 0; round < 20000; round++) {
        size_t n = (size_t)(random() % 80);
        uint8_t* q = malloc(n + 1);
        for (size_t i = 0; i < n; i++)
            q[i] = (uint8_t)random();
        if (round % 2 == 0 && n >= 12) {
            q[2] &= 0x07; // a question, a look-up
            q[4] = 0;
            q[5] = 1;
        }
        size_t room = (size_t)(random() % sizeof(a));
        size_t len = dns_catch_answer(q, n, DEVICE, a, room);
        TEST_ASSERT_TRUE(len <= room);
        TEST_ASSERT_TRUE(len == 0 || len >= 12);
        free(q);
    }
}
