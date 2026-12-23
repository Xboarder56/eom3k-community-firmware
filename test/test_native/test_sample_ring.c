/**
 * The ring that takes recording rows from the control task to the writer task
 * (src/util/sample_ring.c), and the writer's CSV output.
 */
#include "../../src/util/sample_ring.c"

#include <pthread.h>
#include <string.h>
#include <unity.h>

#define CAP 8

static recording_sample_t rows[CAP];
static sample_ring_t ring;

static recording_sample_t row(unsigned long ms, uint16_t markers) {
    recording_sample_t r;
    memset(&r, 0, sizeof(r));
    r.elapsed_ms = ms;
    r.markers = markers;
    r.detect_mode = 'S';
    return r;
}

void test_ring_capacity_must_be_a_power_of_two(void) {
    TEST_ASSERT_FALSE(sample_ring_init(&ring, rows, 0));
    TEST_ASSERT_FALSE(sample_ring_init(&ring, rows, 6));
    TEST_ASSERT_TRUE(sample_ring_init(&ring, rows, CAP));
}

void test_ring_keeps_order_and_drops_only_when_full(void) {
    sample_ring_init(&ring, rows, CAP);
    recording_sample_t out;
    TEST_ASSERT_FALSE(sample_ring_pop(&ring, &out));
    for (unsigned long i = 0; i < CAP; i++) {
        recording_sample_t r = row(i, 0);
        TEST_ASSERT_TRUE(sample_ring_push(&ring, &r));
    }
    recording_sample_t extra = row(99, 0);
    TEST_ASSERT_FALSE(sample_ring_push(&ring, &extra));
    TEST_ASSERT_EQUAL_UINT32(1, sample_ring_dropped(&ring));
    for (unsigned long i = 0; i < CAP; i++) {
        TEST_ASSERT_EQUAL_UINT32(CAP - i, sample_ring_waiting(&ring)); // a dropped row does not wait
        TEST_ASSERT_TRUE(sample_ring_pop(&ring, &out));
        TEST_ASSERT_EQUAL_UINT32(i, out.elapsed_ms);
    }
    TEST_ASSERT_EQUAL_UINT32(0, sample_ring_waiting(&ring));
    TEST_ASSERT_FALSE(sample_ring_pop(&ring, &out));
    // Room again after the consumer has taken rows.
    TEST_ASSERT_TRUE(sample_ring_push(&ring, &extra));
    TEST_ASSERT_EQUAL_UINT32(1, sample_ring_dropped(&ring));
}

void test_ring_indices_wrap(void) {
    sample_ring_init(&ring, rows, CAP);
    ring.head = ring.tail = UINT32_MAX - 2; // the counters wrap within the next pushes
    recording_sample_t out;
    for (unsigned long i = 0; i < 3 * CAP; i++) {
        recording_sample_t r = row(i, 0);
        TEST_ASSERT_TRUE(sample_ring_push(&ring, &r));
        TEST_ASSERT_TRUE(sample_ring_pop(&ring, &out));
        TEST_ASSERT_EQUAL_UINT32(i, out.elapsed_ms);
    }
    for (unsigned long i = 0; i < CAP; i++) {
        recording_sample_t r = row(i, 0);
        TEST_ASSERT_TRUE(sample_ring_push(&ring, &r));
    }
    recording_sample_t r = row(0, 0);
    TEST_ASSERT_FALSE(sample_ring_push(&ring, &r)); // full across the wrap
    TEST_ASSERT_EQUAL_UINT32(CAP, sample_ring_waiting(&ring));
    TEST_ASSERT_EQUAL_UINT32(1, sample_ring_dropped(&ring));
}

// What the writer task does with the rows: the same CSV rows, in order, as writing them directly.
void test_ring_write_csv_matches_direct_rows(void) {
    sample_ring_init(&ring, rows, CAP);
    char got[1024], want[1024];
    FILE* direct = fmemopen(want, sizeof(want), "w");
    FILE* via = fmemopen(got, sizeof(got), "w");
    TEST_ASSERT_NOT_NULL(direct);
    TEST_ASSERT_NOT_NULL(via);
    uint16_t marks[] = { 0, REC_MARK_EDGE, 0, recording_csv_user_mark(3) | REC_MARK_DENIAL, 0 };
    for (unsigned long i = 0; i < 5; i++) {
        recording_sample_t r = row(30 * i, marks[i]);
        r.pressure = (uint16_t)(1000 + i);
        recording_csv_write_row(direct, &r);
        TEST_ASSERT_TRUE(sample_ring_push(&ring, &r));
    }
    bool ok = true;
    TEST_ASSERT_EQUAL_UINT32(5, sample_ring_write_csv(&ring, via, &ok));
    TEST_ASSERT_TRUE(ok);
    fclose(direct);
    fclose(via);
    TEST_ASSERT_EQUAL_STRING(want, got);
    TEST_ASSERT_NOT_NULL(strstr(got, "mark3"));
}

// After a write error the rows are still taken (the producer never sees a full ring), not written.
void test_ring_write_csv_after_an_error_takes_rows_but_writes_none(void) {
    sample_ring_init(&ring, rows, CAP);
    char got[256] = { 0 };
    FILE* via = fmemopen(got, sizeof(got), "w");
    for (unsigned long i = 0; i < CAP; i++) {
        recording_sample_t r = row(i, 0);
        sample_ring_push(&ring, &r);
    }
    bool ok = false;
    TEST_ASSERT_EQUAL_UINT32(CAP, sample_ring_write_csv(&ring, via, &ok));
    TEST_ASSERT_FALSE(ok);
    fclose(via);
    TEST_ASSERT_EQUAL_STRING("", got);
    recording_sample_t r = row(0, 0);
    TEST_ASSERT_TRUE(sample_ring_push(&ring, &r));
    TEST_ASSERT_EQUAL_UINT32(0, sample_ring_dropped(&ring));
}

// One producer and one consumer thread on the host: every row arrives once, in order, or is
// counted as dropped. (Host memory ordering, not the ESP32's: the device has its own check.)
#define STRESS_ROWS 200000UL
static recording_sample_t stress_rows[64];
static sample_ring_t stress_ring;
static volatile int producer_done;

static void* producer(void* arg) {
    (void)arg;
    for (unsigned long i = 1; i <= STRESS_ROWS; i++) {
        recording_sample_t r = row(i, (uint16_t)i);
        r.baseline = (long)i * 3;
        sample_ring_push(&stress_ring, &r);
    }
    __atomic_store_n(&producer_done, 1, __ATOMIC_RELEASE);
    return NULL;
}

void test_ring_two_threads_lose_nothing_uncounted(void) {
    sample_ring_init(&stress_ring, stress_rows, 64);
    producer_done = 0;
    pthread_t thread;
    TEST_ASSERT_EQUAL(0, pthread_create(&thread, NULL, producer, NULL));
    unsigned long last = 0, received = 0, torn = 0, out_of_order = 0;
    recording_sample_t r;
    for (;;) {
        if (sample_ring_pop(&stress_ring, &r)) {
            received++;
            if (r.elapsed_ms <= last) out_of_order++;
            if (r.baseline != (long)r.elapsed_ms * 3 || r.markers != (uint16_t)r.elapsed_ms) torn++;
            last = r.elapsed_ms;
        } else if (__atomic_load_n(&producer_done, __ATOMIC_ACQUIRE)) {
            if (!sample_ring_pop(&stress_ring, &r)) break;
            received++;
            if (r.elapsed_ms <= last) out_of_order++;
            last = r.elapsed_ms;
        }
    }
    pthread_join(thread, NULL);
    TEST_ASSERT_EQUAL_UINT32(0, out_of_order);
    TEST_ASSERT_EQUAL_UINT32(0, torn);
    TEST_ASSERT_EQUAL_UINT32(STRESS_ROWS, received + sample_ring_dropped(&stress_ring));
}

// The first row written gets the recording_start event; later rows and later calls do not.
void test_ring_write_csv_first_tags_only_the_first_row(void) {
    sample_ring_init(&ring, rows, CAP);
    char got[512] = { 0 };
    FILE* via = fmemopen(got, sizeof(got), "w");
    TEST_ASSERT_NOT_NULL(via);
    const char* first = "recording_start=9.9.9";
    bool ok = true;
    // Nothing in the ring: the event waits for the first row.
    TEST_ASSERT_EQUAL_UINT32(0, sample_ring_write_csv_first(&ring, via, &ok, &first, NULL));
    TEST_ASSERT_NOT_NULL(first);
    recording_sample_t r = row(0, REC_MARK_MODE_MANUAL);
    sample_ring_push(&ring, &r);
    r = row(30, 0);
    sample_ring_push(&ring, &r);
    TEST_ASSERT_EQUAL_UINT32(2, sample_ring_write_csv_first(&ring, via, &ok, &first, NULL));
    TEST_ASSERT_NULL(first);
    r = row(60, REC_MARK_EDGE);
    sample_ring_push(&ring, &r);
    TEST_ASSERT_EQUAL_UINT32(1, sample_ring_write_csv_first(&ring, via, &ok, &first, NULL));
    TEST_ASSERT_TRUE(ok);
    fclose(via);
    const char* tag = strstr(got, "mode_manual|recording_start=9.9.9\n");
    TEST_ASSERT_NOT_NULL(tag);
    TEST_ASSERT_NULL(strstr(tag + strlen("mode_manual|recording_start"), "recording_start"));
    TEST_ASSERT_NOT_NULL(strstr(got, ",edge\n"));
}

// The motor's pulses are said on the row they began at, after its other names, and ended the same way.
void test_ring_write_csv_says_the_pulses(void) {
    sample_ring_init(&ring, rows, CAP);
    char got[512] = { 0 };
    FILE* via = fmemopen(got, sizeof(got), "w");
    TEST_ASSERT_NOT_NULL(via);
    const char* first = "recording_start=9.9.9";
    bool ok = true;
    static const struct {
        unsigned long ms;
        uint32_t markers;
        unsigned bpm;
    } in[] = {
        { 0, REC_MARK_MODE_AUTO, 60 },
        { 30, REC_MARK_EDGE, 60 },
        { 60, 0, 60 },
        { 90, REC_MARK_USER_STOP, 0 },
    };
    for (size_t i = 0; i < sizeof(in) / sizeof(in[0]); i++) {
        recording_sample_t r = row(in[i].ms, 0);
        r.markers = in[i].markers;
        r.pulse = recording_csv_pulse(in[i].bpm, 50);
        sample_ring_push(&ring, &r);
    }
    TEST_ASSERT_EQUAL_UINT32(4, sample_ring_write_csv_first(&ring, via, &ok, &first, NULL));
    fclose(via);
    TEST_ASSERT_NOT_NULL(strstr(got, ",mode_auto|recording_start=9.9.9\n30,"));
    TEST_ASSERT_NOT_NULL(strstr(got, ",edge|pulse=60/50\n60,"));
    TEST_ASSERT_NOT_NULL(strstr(got, ",user_stop|pulse=0\n"));
    TEST_ASSERT_NULL(strstr(strstr(got, "pulse=60/50") + 1, "pulse=60"));
}
