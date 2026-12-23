/**
 * The packer for recordings (src/util/deflate.c). What it makes is unpacked here by a reader of its
 * own, written from RFC 1951 for the one kind of block it makes. (Against zlib too, by hand, when it
 * was written: 60,000 made-up inputs and 12 recordings.)
 */
#include "../../src/util/deflate.c"

#include <stdio.h>
#include <stdlib.h>
#include <unity.h>

typedef struct {
    const uint8_t* in;
    size_t len, bit;
} reader_t;

static unsigned rd_bits(reader_t* r, unsigned n) {
    unsigned v = 0;
    for (unsigned i = 0; i < n; i++, r->bit++) {
        TEST_ASSERT_TRUE_MESSAGE(r->bit / 8 < r->len, "reads past the end");
        v |= (unsigned)(r->in[r->bit / 8] >> (r->bit % 8) & 1) << i;
    }
    return v;
}

static unsigned rd_code(reader_t* r, unsigned v, unsigned n) {
    while (n--) v = v << 1 | rd_bits(r, 1);
    return v;
}

static unsigned rd_symbol(reader_t* r) {
    unsigned v = rd_code(r, 0, 7);
    if (v < 24) return 256 + v;
    v = rd_code(r, v, 1);
    if (v < 0xC0) return v - 0x30;
    if (v < 0xC8) return 280 + v - 0xC0;
    return 144 + rd_code(r, v, 1) - 0x190;
}

static size_t unpack(const uint8_t* in, size_t len, uint8_t* out, size_t room) {
    static const uint16_t base[29] = { 3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t more[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t far[30] = { 1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
                                      33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
                                      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    reader_t r = { in, len, 0 };
    size_t at = 0;
    TEST_ASSERT_EQUAL(1, rd_bits(&r, 1));
    TEST_ASSERT_EQUAL(1, rd_bits(&r, 2));
    for (;;) {
        unsigned s = rd_symbol(&r);
        if (s == 256) break;
        if (s < 256) {
            TEST_ASSERT_TRUE(at < room);
            out[at++] = (uint8_t)s;
            continue;
        }
        TEST_ASSERT_TRUE(s <= 285);
        size_t n = base[s - 257] + rd_bits(&r, more[s - 257]);
        unsigned d = rd_code(&r, 0, 5);
        TEST_ASSERT_TRUE(d < 30);
        size_t back = far[d] + rd_bits(&r, d < 4 ? 0 : d / 2 - 1);
        TEST_ASSERT_TRUE(back <= at && at + n <= room);
        for (; n > 0; n--, at++) out[at] = out[at - back];
    }
    TEST_ASSERT_EQUAL((r.bit + 7) / 8, len); // nothing after the end
    return at;
}

static uint8_t df_in[32768], df_out[40000], df_back[32768];
static uint16_t df_table[DEFLATE_TABLE];

static size_t round_trip(size_t len) {
    memset(df_table, 0xA5, sizeof(df_table)); // whatever was in it
    size_t packed = deflate_pack(df_in, len, df_out, sizeof(df_out), df_table);
    TEST_ASSERT_TRUE(packed > 0);
    TEST_ASSERT_EQUAL(len, unpack(df_out, packed, df_back, sizeof(df_back)));
    TEST_ASSERT_EQUAL(0, memcmp(df_in, df_back, len));
    return packed;
}

void test_deflate_unpacks_to_what_was_packed(void) {
    round_trip(0);
    for (int i = 0; i < 256; i++) df_in[i] = (uint8_t)i; // every byte once
    round_trip(256);
    srand(7);
    for (int t = 0; t < 1500; t++) {
        size_t len = t < 100 ? (size_t)t : t % 100 == 0 ? sizeof(df_in) : (size_t)(rand() % 3000);
        int kinds = 1 + rand() % 256;
        for (size_t i = 0; i < len;) {
            if (i > 0 && rand() % 4 != 0) { // something from before, near or far, short or long
                size_t back = rand() % 8 == 0 ? 1 : 1 + (size_t)rand() % i;
                for (int n = 1 + rand() % 400; n > 0 && i < len; n--, i++) df_in[i] = df_in[i - back];
            } else {
                df_in[i++] = (uint8_t)(rand() % kinds);
            }
        }
        round_trip(len);
    }
}

void test_deflate_packs_a_recording_to_less_than_half(void) {
    size_t len = 0;
    srand(3);
    for (int row = 0; len + 80 < 4096; row++) {
        len += (size_t)sprintf(
            (char*)df_in + len, "%d,%d,%d,%d,0,285,0,S,3223,0,0,0,\n", row * 29, 3200 + rand() % 9,
            3202 + rand() % 3, 60 + rand() % 5
        );
    }
    TEST_ASSERT_LESS_THAN(len / 2, round_trip(len));
}

void test_deflate_says_when_it_does_not_fit_and_writes_nothing_past_the_room(void) {
    for (int i = 0; i < 3000; i++) df_in[i] = (uint8_t)(i * i >> 3);
    size_t packed = round_trip(3000);
    for (size_t room = 0; room <= packed; room += room + 8 < packed ? 7 : 1) {
        memset(df_out, 0x5A, sizeof(df_out));
        TEST_ASSERT_EQUAL(room < packed ? 0 : packed, deflate_pack(df_in, 3000, df_out, room, df_table));
        for (size_t i = room; i < packed + 8; i++) TEST_ASSERT_EQUAL_UINT8(0x5A, df_out[i]);
    }
}
