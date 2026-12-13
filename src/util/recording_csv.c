#include "util/recording_csv.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>

#if ULONG_MAX == 0xFFFFFFFFUL
// On the device (32-bit long): the writer's ring is sized in rows of this size.
_Static_assert(sizeof(recording_sample_t) == 32, "recording_sample_t must stay 32 bytes");
#endif

const char RECORDING_CSV_HEADER[] =
    "millis,pressure,avg_pressure,arousal,motor_speed,sensitivity_threshold,"
    "detect_state,detect_mode_used,baseline,sustained_ms,peak_count,last_interval_ms,"
    "events\n";

// Indexed by marker bit.
static const char* const MARKER_NAMES[] = {
    "edge",  "orgasm", "denial", "permit", "mode_manual", "mode_auto", "mode_plugin", "mark1",
    "mark2", "mark3",  "mark4",  "mark5",  "mark6",       "mark7",     "mark8",       "mark9",
    "calibration", "series", "user_stop", "sensor_fault",
};

#define USER_MARK_FIRST_BIT 7

uint16_t recording_csv_user_mark(int id) {
    if (id < REC_USER_MARK_MIN || id > REC_USER_MARK_MAX) return 0;
    return (uint16_t)(1u << (USER_MARK_FIRST_BIT + id - REC_USER_MARK_MIN));
}

uint32_t recording_csv_carried_markers(uint32_t markers) {
    return markers & ~(uint32_t)REC_MARK_SENSOR_FAULT;
}

int recording_csv_write_readings(FILE* file, const recording_sample_t* sample) {
    return fprintf(
        file, "%d,%d,%d,%d,%d,%c,%ld,%ld,%d,%d",
        sample->avg_pressure, sample->arousal, sample->motor_speed,
        sample->sensitivity_threshold, sample->detect_state, sample->detect_mode,
        sample->baseline, sample->sustained_ms, sample->peak_count, sample->last_interval_ms
    );
}

static int write_markers(FILE* file, uint32_t markers) {
    const char* sep = "";
    for (size_t i = 0; i < sizeof(MARKER_NAMES) / sizeof(MARKER_NAMES[0]); ++i) {
        if (!(markers & (1u << i))) continue;
        if (fprintf(file, "%s%s", sep, MARKER_NAMES[i]) < 0) return -1;
        sep = "|";
    }
    return 0;
}

int recording_csv_write_row_with(FILE* file, const recording_sample_t* sample, const char* extra) {
    if (fprintf(file, "%lu,%u,", sample->elapsed_ms, (unsigned)sample->pressure) < 0 ||
        recording_csv_write_readings(file, sample) < 0 || fputc(',', file) == EOF ||
        write_markers(file, sample->markers) < 0)
        return -1;
    if (extra != NULL && extra[0] != '\0' &&
        fprintf(file, "%s%s", sample->markers != 0 ? "|" : "", extra) < 0)
        return -1;
    return fputc('\n', file) == EOF ? -1 : 0;
}

int recording_csv_write_row(FILE* file, const recording_sample_t* sample) {
    return recording_csv_write_row_with(file, sample, NULL);
}

void recording_csv_start_event(char* out, size_t size, const char* version) {
    static const char NAME[] = "recording_start=";
    size_t n = 0;
    for (const char* c = NAME; *c && n + 1 < size; c++) out[n++] = *c;
    for (const char* c = version != NULL ? version : ""; *c && n + 1 < size; c++) {
        char ch = *c;
        bool keep = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                    ch == '.' || ch == '+' || ch == '-' || ch == '_';
        out[n++] = keep ? ch : '_';
    }
    out[n] = '\0';
}

unsigned long recording_csv_elapsed_ms(unsigned long* start_ms, unsigned long tick_ms) {
    // In 32 bits, as on the device, so the wrap is the same in the native tests.
    if ((int32_t)((uint32_t)tick_ms - (uint32_t)*start_ms) < 0) *start_ms = tick_ms;
    return (uint32_t)((uint32_t)tick_ms - (uint32_t)*start_ms);
}
