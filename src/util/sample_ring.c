#include "util/sample_ring.h"
#include <string.h>

#define ROW_WORDS (sizeof(recording_sample_t) / sizeof(uint32_t))
_Static_assert(sizeof(recording_sample_t) % sizeof(uint32_t) == 0, "a row is not whole words");

// volatile: the compiler must neither split these accesses nor make a memcpy() of them.
static void store_row(volatile uint32_t* to, const recording_sample_t* row) {
    uint32_t words[ROW_WORDS];
    memcpy(words, row, sizeof(words));
    for (size_t i = 0; i < ROW_WORDS; i++) to[i] = words[i];
}

static void load_row(recording_sample_t* row, const volatile uint32_t* from) {
    uint32_t words[ROW_WORDS];
    for (size_t i = 0; i < ROW_WORDS; i++) words[i] = from[i];
    memcpy(row, words, sizeof(words));
}

bool sample_ring_init(sample_ring_t* ring, void* rows, uint32_t capacity) {
    if (capacity == 0 || (capacity & (capacity - 1)) != 0) return false;
    ring->words = (volatile uint32_t*)rows;
    ring->mask = capacity - 1;
    ring->head = ring->tail = ring->dropped = 0;
    ring->pulses = (recording_pulse_t){ 0 };
    return true;
}

bool sample_ring_push(sample_ring_t* ring, const recording_sample_t* row) {
    uint32_t head = ring->head; // only this side writes it
    uint32_t tail = __atomic_load_n(&ring->tail, __ATOMIC_ACQUIRE);
    if (head - tail > ring->mask) {
        __atomic_store_n(&ring->dropped, ring->dropped + 1, __ATOMIC_RELAXED);
        return false;
    }
    store_row(ring->words + (head & ring->mask) * ROW_WORDS, row);
    // The row is written before the consumer can see the new head.
    __atomic_store_n(&ring->head, head + 1, __ATOMIC_RELEASE);
    return true;
}

bool sample_ring_pop(sample_ring_t* ring, recording_sample_t* row) {
    uint32_t tail = ring->tail; // only this side writes it
    uint32_t head = __atomic_load_n(&ring->head, __ATOMIC_ACQUIRE);
    if (head == tail) return false;
    load_row(row, ring->words + (tail & ring->mask) * ROW_WORDS);
    // The row is read before the producer may write over it.
    __atomic_store_n(&ring->tail, tail + 1, __ATOMIC_RELEASE);
    return true;
}

uint32_t sample_ring_pushed(const sample_ring_t* ring) {
    return ring->head;
}

uint32_t sample_ring_waiting(const sample_ring_t* ring) {
    return __atomic_load_n(&ring->head, __ATOMIC_ACQUIRE) - ring->tail;
}

uint32_t sample_ring_dropped(const sample_ring_t* ring) {
    return __atomic_load_n(&ring->dropped, __ATOMIC_RELAXED);
}

uint32_t sample_ring_write_csv_first(
    sample_ring_t* ring, FILE* file, bool* ok, const char** first_event,
    recording_settings_t* settings
) {
    recording_sample_t row;
    uint32_t taken = 0;
    for (uint32_t number = ring->tail; sample_ring_pop(ring, &row); number++) {
        ++taken;
        char extra[REC_NAMES_MAX + 1] = "";
        _Static_assert(sizeof(extra) >= REC_START_EVENT_SIZE + 64, "no room for a setting");
        if (first_event != NULL && *first_event != NULL) {
            snprintf(extra, sizeof(extra), "%s", *first_event);
            *first_event = NULL;
        } else {
            // Pulses that run at the start of a recording: in its second row.
            recording_csv_pulse_event(&ring->pulses, &row, extra);
        }
        if (settings != NULL) {
            recording_settings_names(settings, number, extra, strlen(extra), sizeof(extra));
        }
        if (*ok && recording_csv_write_row_with(file, &row, extra) < 0) *ok = false;
    }
    return taken;
}

uint32_t sample_ring_write_csv(sample_ring_t* ring, FILE* file, bool* ok) {
    return sample_ring_write_csv_first(ring, file, ok, NULL, NULL);
}
