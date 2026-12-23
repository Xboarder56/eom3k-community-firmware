#ifndef __util__recording_csv_h
#define __util__recording_csv_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/**
 * The row format of SD-card recordings (and of the classic serial stream), kept apart from
 * data_logger.c so that it has no device dependencies and is covered by the native tests
 * (test/test_native/test_recording_csv.c).
 */

// Markers for the `events` column, one bit each. A row writes the names of its set bits joined
// with "|", lowest bit first.
enum {
    REC_MARK_EDGE = 1 << 0,
    REC_MARK_ORGASM = 1 << 1,
    REC_MARK_DENIAL = 1 << 2,
    REC_MARK_PERMIT = 1 << 3,
    REC_MARK_MODE_MANUAL = 1 << 4,
    REC_MARK_MODE_AUTO = 1 << 5,
    REC_MARK_MODE_PLUGIN = 1 << 6,
    // Bits 7 to 15: user marks 1 to 9 ("mark1" to "mark9"), see recording_csv_user_mark().
    // A pressure calibration was applied (Calibrate Limit with Limit Scaling on).
    REC_MARK_CALIBRATION = 1 << 16,
    // With REC_MARK_ORGASM: the report came from Series mode (od_mode 3, experimental). The row's
    // detect_mode_used stays R, as for a report by rhythm.
    REC_MARK_SERIES = 1 << 17,
    // A user stopped a running session: the device's STOP button or a client (EVT_USER_STOP).
    REC_MARK_USER_STOP = 1 << 18,
    // The pressure sensor gave no reading at this step (2.1.3): pressure and avg_pressure hold
    // the last good reading, and the control code left the step's reading out.
    REC_MARK_SENSOR_FAULT = 1 << 19,
};

#define REC_USER_MARK_MIN 1
#define REC_USER_MARK_MAX 9

// One control step. 32 bytes on the device, as before user marks were added (markers is 32 bits
// since the calibration marker; the order keeps the size).
typedef struct {
    unsigned long elapsed_ms;
    long baseline;
    long sustained_ms;
    uint16_t sensitivity_threshold; // at most 65535, as arousal
    uint16_t pulse;                 // recording_csv_pulse(): motor_speed is that of their time on
    uint32_t markers;
    uint16_t pressure;
    uint16_t avg_pressure;
    uint16_t arousal;
    uint16_t last_interval_ms;
    uint8_t motor_speed;
    uint8_t detect_state;
    uint8_t peak_count;
    char detect_mode;
} recording_sample_t;

// First line of a recording, with its line terminator.
extern const char RECORDING_CSV_HEADER[];

/** Marker bit of user mark `id`, or 0 if id is not REC_USER_MARK_MIN..REC_USER_MARK_MAX. */
uint16_t recording_csv_user_mark(int id);

/**
 * The markers of a row the ring had no room for, to carry onto the next row: its events and
 * marks, without REC_MARK_SENSOR_FAULT, which describes that row's own reading.
 */
uint32_t recording_csv_carried_markers(uint32_t markers);

/**
 * The columns from avg_pressure to last_interval_ms: the classic serial protocol line. Writes no
 * line terminator. Returns a negative value on a write error.
 */
int recording_csv_write_readings(FILE* file, const recording_sample_t* sample);

/** A full recording row with its line terminator. Returns 0, or -1 on a write error. */
int recording_csv_write_row(FILE* file, const recording_sample_t* sample);

/**
 * The same row with more in the events column, `extra`, after the marker names (nothing if NULL or
 * ""): one name, or several joined with "|" (recording_start, pulse, the settings).
 */
int recording_csv_write_row_with(FILE* file, const recording_sample_t* sample, const char* extra);

/** The pulses of the motor output (set_motor_pulse) in one word: 0 for none. */
uint16_t recording_csv_pulse(unsigned bpm, unsigned duty);

// Pulses are said again after a change at most this often: a plugin may change them at every beat.
#define REC_PULSE_EVERY_MS 1000
// Room for recording_csv_pulse_event's text, its terminator included.
#define REC_PULSE_EVENT_SIZE 16

/** What a recording has said of the pulses so far. All zero at its start. */
typedef struct {
    uint16_t said;
    unsigned long said_ms;
} recording_pulse_t;

/**
 * The event of a row whose pulses are not those said last: "pulse=100/50" (beats a minute, percent
 * on), or "pulse=0" once they have ended. The beginning and the end are said at once, a change at
 * most every REC_PULSE_EVERY_MS. @return false if there is nothing to say.
 */
bool recording_csv_pulse_event(recording_pulse_t* state, const recording_sample_t* row, char* out);

/** Characters that could break the events column (all but letters, digits and . + - _) become "_". */
void recording_csv_clean(char* text);

// Room for recording_csv_start_event's text, its terminator included.
#define REC_START_EVENT_SIZE 64

/**
 * The event of a recording's first row: "recording_start=" and the firmware version, cleaned
 * (recording_csv_clean); a version longer than the room left is cut. `size` is at least 1; REC_START_EVENT_SIZE always has room.
 */
void recording_csv_start_event(char* out, size_t size, const char* version);

/**
 * The millis column of a row whose control step ran at tick_ms, in a recording that started at
 * *start_ms. A step can be older than the start: a recording started on request is opened at the
 * top of a step whose time was taken before. The start then moves back to that step, so the first
 * row reads 0 instead of wrapping below zero, and later rows count from it. Wrap-safe.
 */
unsigned long recording_csv_elapsed_ms(unsigned long* start_ms, unsigned long tick_ms);

#ifdef __cplusplus
}
#endif

#endif
