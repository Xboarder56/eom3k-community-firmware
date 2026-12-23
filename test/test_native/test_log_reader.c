/**
 * A recording read piece by piece from a file that stays open (src/util/log_reader.c), on the
 * computer's own disk.
 */
#include "../../src/util/log_reader.c"

#include <stdio.h>
#include <stdlib.h>
#include <unity.h>

static char one[90], two[90];

static void make(char* path, const char* name, size_t size, uint8_t seed) {
    const char* base = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    snprintf(path, 90, "%s/eom-%d-%s", strlen(base) < 60 ? base : "/tmp", (int)getpid(), name);
    FILE* f = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL(f);
    for (size_t i = 0; i < size; i++) fputc((int)((i * 7 + seed) & 0xFF), f);
    fclose(f);
}

static void check(const uint8_t* got, uint32_t offset, uint32_t len, uint8_t seed) {
    for (uint32_t i = 0; i < len; i++) TEST_ASSERT_EQUAL_UINT8((uint8_t)((offset + i) * 7 + seed), got[i]);
}

void test_log_reader_reads_a_file_in_order_and_closes_it_at_its_end(void) {
    static const uint32_t sizes[] = { 0, 1, 4095, 4096, 4097, 10000 };
    for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        make(one, "a.csv", sizes[k], 3);
        log_reader_t r = LOG_READER_INIT;
        uint8_t buf[4096];
        uint32_t offset = 0, pieces = 0;
        do {
            uint32_t len = sizeof(buf);
            TEST_ASSERT_EQUAL(LOG_READER_OK, log_reader_read(&r, one, offset, buf, &len, 0));
            TEST_ASSERT_EQUAL_UINT32(sizes[k], r.size);
            check(buf, offset, len, 3);
            offset += len;
            pieces++;
            TEST_ASSERT_EQUAL(offset < sizes[k], r.fd >= 0); // open until the last piece
        } while (offset < sizes[k]);
        TEST_ASSERT_EQUAL_UINT32(sizes[k] ? (sizes[k] + 4095) / 4096 : 1, pieces);
        unlink(one);
    }
}

void test_log_reader_gives_what_is_asked_for_whatever_came_before(void) {
    make(one, "a.csv", 9000, 3);
    make(two, "b.csv", 5000, 90);
    log_reader_t r = LOG_READER_INIT;
    uint8_t buf[2048];
    // Two clients in turn, a piece asked for again, a step back, one from the middle.
    const struct { const char* path; uint32_t offset, size; uint8_t seed; } asks[] = {
        { one, 0, 9000, 3 },    { two, 0, 5000, 90 },    { one, 2048, 9000, 3 }, { one, 2048, 9000, 3 },
        { one, 1, 9000, 3 },    { two, 4999, 5000, 90 }, { two, 5000, 5000, 90 }, { one, 8000, 9000, 3 },
        { one, 4096, 9000, 3 },
    };
    for (size_t i = 0; i < sizeof(asks) / sizeof(asks[0]); i++) {
        uint32_t len = sizeof(buf), left = asks[i].size - asks[i].offset;
        TEST_ASSERT_EQUAL(LOG_READER_OK, log_reader_read(&r, asks[i].path, asks[i].offset, buf, &len, 0));
        TEST_ASSERT_EQUAL_UINT32(left < sizeof(buf) ? left : sizeof(buf), len);
        TEST_ASSERT_EQUAL_UINT32(asks[i].size, r.size);
        check(buf, asks[i].offset, len, asks[i].seed);
    }
    log_reader_close(&r);
    unlink(one);
    unlink(two);
}

void test_log_reader_errors_leave_nothing_open(void) {
    make(one, "a.csv", 3000, 3);
    log_reader_t r = LOG_READER_INIT;
    uint8_t buf[2048];
    uint32_t len = sizeof(buf);
    TEST_ASSERT_EQUAL(LOG_READER_PAST_END, log_reader_read(&r, one, 3001, buf, &len, 0));
    TEST_ASSERT_EQUAL_UINT32(3000, r.size);
    TEST_ASSERT_EQUAL(-1, r.fd);

    // A read that fails (the card is out): said, closed, and the next request opens it anew.
    len = sizeof(buf);
    TEST_ASSERT_EQUAL(LOG_READER_OK, log_reader_read(&r, one, 0, buf, &len, 0));
    close(r.fd);
    len = sizeof(buf);
    TEST_ASSERT_EQUAL(LOG_READER_FAILED, log_reader_read(&r, one, 0, buf, &len, 0));
    TEST_ASSERT_EQUAL(-1, r.fd);
    len = sizeof(buf);
    TEST_ASSERT_EQUAL(LOG_READER_OK, log_reader_read(&r, one, 2048, buf, &len, 0));
    check(buf, 2048, len, 3);

    unlink(one);
    TEST_ASSERT_EQUAL(LOG_READER_NOT_FOUND, log_reader_read(&r, one, 0, buf, &len, 0));
    TEST_ASSERT_EQUAL(LOG_READER_NOT_FOUND, log_reader_read(&r, "/tmp", 0, buf, &len, 0)); // a folder
    TEST_ASSERT_EQUAL(-1, r.fd);
}

void test_log_reader_is_idle_two_seconds_after_the_last_piece(void) {
    make(one, "a.csv", 9000, 3);
    log_reader_t r = LOG_READER_INIT;
    uint8_t buf[2048];
    uint32_t len = sizeof(buf);
    TEST_ASSERT_FALSE(log_reader_idle(&r, 1000000));
    TEST_ASSERT_EQUAL(LOG_READER_OK, log_reader_read(&r, one, 0, buf, &len, 5000));
    TEST_ASSERT_FALSE(log_reader_idle(&r, 5000 + LOG_READER_IDLE_MS - 1));
    TEST_ASSERT_TRUE(log_reader_idle(&r, 5000 + LOG_READER_IDLE_MS));
    log_reader_close(&r);
    TEST_ASSERT_FALSE(log_reader_idle(&r, 1000000));
    unlink(one);
}
