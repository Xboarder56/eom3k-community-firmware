#include "util/sample_ring.h"

bool sample_ring_init(sample_ring_t* ring, recording_sample_t* rows, uint32_t capacity) {
    if (capacity == 0 || (capacity & (capacity - 1)) != 0) return false;
    ring->rows = rows;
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
    ring->rows[head & ring->mask] = *row;
    // The row is written before the consumer can see the new head.
    __atomic_store_n(&ring->head, head + 1, __ATOMIC_RELEASE);
    return true;
}

bool sample_ring_pop(sample_ring_t* ring, recording_sample_t* row) {
    uint32_t tail = ring->tail; // only this side writes it
    uint32_t head = __atomic_load_n(&ring->head, __ATOMIC_ACQUIRE);
    if (head == tail) return false;
    *row = ring->rows[tail & ring->mask];
    // The row is read before the producer may write over it.
    __atomic_store_n(&ring->tail, tail + 1, __ATOMIC_RELEASE);
    return true;
}

uint32_t sample_ring_dropped(const sample_ring_t* ring) {
    return __atomic_load_n(&ring->dropped, __ATOMIC_RELAXED);
}

uint32_t
sample_ring_write_csv_first(sample_ring_t* ring, FILE* file, bool* ok, const char** first_event) {
    recording_sample_t row;
    uint32_t taken = 0;
    while (sample_ring_pop(ring, &row)) {
        ++taken;
        const char* extra = NULL;
        if (first_event != NULL) {
            extra = *first_event;
            *first_event = NULL;
        }
        // Pulses that run at the start of a recording: in its second row.
        char pulse[REC_PULSE_EVENT_SIZE];
        if (extra == NULL && recording_csv_pulse_event(&ring->pulses, &row, pulse)) extra = pulse;
        if (*ok && recording_csv_write_row_with(file, &row, extra) < 0) *ok = false;
    }
    return taken;
}

uint32_t sample_ring_write_csv(sample_ring_t* ring, FILE* file, bool* ok) {
    return sample_ring_write_csv_first(ring, file, ok, NULL);
}
