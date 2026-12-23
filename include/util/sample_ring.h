#ifndef __util__sample_ring_h
#define __util__sample_ring_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/recording_csv.h"
#include "util/recording_settings.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/**
 * The rows of an SD-card recording on their way from the control task (the one producer) to the
 * recording's writer task (the one consumer). Single-producer, single-consumer, no lock: each side
 * writes only its own index, with release/acquire ordering so that a row is complete before the
 * other side sees it. Kept apart from data_logger.c so that it has no device dependencies and is
 * covered by the native tests (test/test_native/test_sample_ring.c).
 *
 * The rows are read and written only as whole 32-bit words, so they may lie in instruction RAM, which
 * takes no other access (data_logger.c puts them there).
 *
 * A full ring takes no new row: the row is dropped and counted, and the producer keeps its markers
 * for the next row (data_logger.c), so marks and events are never lost, only moved one row later.
 */
typedef struct {
    volatile uint32_t* words; // the rows, one after the other
    uint32_t mask;    // capacity - 1; the capacity is a power of two
    uint32_t head;    // rows pushed; written by the producer only
    uint32_t tail;    // rows taken; written by the consumer only
    uint32_t dropped; // rows the producer could not push; written by the producer only
    recording_pulse_t pulses; // what the file says of the motor's pulses; the consumer's only
} sample_ring_t;

/**
 * `rows`: room for `capacity` rows of type recording_sample_t, aligned to 4 bytes. `capacity` must be
 * a power of two. Returns false otherwise.
 */
bool sample_ring_init(sample_ring_t* ring, void* rows, uint32_t capacity);

/** Producer. False (and one more dropped row) if the ring is full. */
bool sample_ring_push(sample_ring_t* ring, const recording_sample_t* row);

/** Consumer. False if the ring is empty. */
bool sample_ring_pop(sample_ring_t* ring, recording_sample_t* row);

/**
 * Producer: rows pushed so far, which is the number of the next row that will be. A dropped row does
 * not count.
 */
uint32_t sample_ring_pushed(const sample_ring_t* ring);

/** Consumer: rows that wait in the ring. */
uint32_t sample_ring_waiting(const sample_ring_t* ring);

/** Rows dropped so far. Safe from any task. */
uint32_t sample_ring_dropped(const sample_ring_t* ring);

/**
 * Consumer: take every row in the ring and write it to `file` as CSV rows, in order. After a
 * write error (`*ok` false, or set false here) rows are still taken but no longer written, so the
 * producer never sees a full ring because of a broken card. Returns the number of rows taken.
 */
uint32_t sample_ring_write_csv(sample_ring_t* ring, FILE* file, bool* ok);

/**
 * A row that begins, changes or ends the motor's pulses says so (recording_csv_pulse_event).
 *
 * The same, and the first row it writes gets one more event name, *first_event (see
 * recording_csv_write_row_with); *first_event is then set to NULL. Nothing is added if it is NULL
 * or no row is taken. After a write error the name is dropped with the row.
 *
 * `settings` (may be NULL): the recording's settings, whose names go on the rows they belong to
 * (recording_settings_names).
 */
uint32_t sample_ring_write_csv_first(
    sample_ring_t* ring, FILE* file, bool* ok, const char** first_event,
    recording_settings_t* settings
);

#ifdef __cplusplus
}
#endif

#endif
