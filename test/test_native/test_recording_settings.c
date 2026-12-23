/**
 * The settings in a recording (src/util/recording_settings.c): the list on the first rows, changes on
 * the row they count from, loaded plugins; and what a slow or stopped writer leaves of them.
 */
#include "../../src/util/recording_settings.c"
#include "util/sample_ring.h"

#include <pthread.h>
#include <stdlib.h>
#include <unity.h>

static config_t cfg;
static recording_settings_t rs;
static recording_settings_store_t store;

static void begin(recording_plugin_at_t plugin_at) {
    memset(&cfg, 0, sizeof(cfg));
    // Texts that must never be seen again.
    strcpy(cfg.wifi_ssid, "SECRETNET");
    strcpy(cfg.wifi_key, "SECRETKEY");
    strcpy(cfg.hostname, "SECRETHOST");
    cfg.sensitivity_threshold = 600;
    cfg.motor_max_speed = 255;
    cfg.od_series_context_gate = true;
    recording_settings_start(&rs, &store, &cfg, plugin_at);
}

// The names of row `row`.
static const char* names(uint32_t row) {
    static char text[REC_NAMES_MAX + 1];
    text[0] = '\0';
    size_t len = recording_settings_names(&rs, row, text, 0, sizeof(text));
    TEST_ASSERT_EQUAL_size_t(strlen(text), len);
    TEST_ASSERT_LESS_OR_EQUAL(REC_NAMES_MAX, len);
    return text;
}

static int count(const char* text, const char* what) {
    int n = 0;
    for (const char* at = text; (at = strstr(at, what)) != NULL; at += strlen(what)) n++;
    return n;
}

// Writes rows from `row` on until the list is whole; returns the next row.
static uint32_t write_list(uint32_t row) {
    for (int listed = 0; listed < REC_SETTINGS_COUNT; row++) {
        int here = count(names(row), "set:");
        TEST_ASSERT_GREATER_THAN(0, here); // no row without one until the list is whole
        listed += here;
    }
    return row;
}

void test_settings_list_is_on_the_first_rows(void) {
    begin(NULL);
    char all[4096] = "";
    char first[24];
    snprintf(first, sizeof(first), "settings=%d|", (int)REC_SETTINGS_COUNT);
    TEST_ASSERT_EQUAL_INT(0, strncmp(names(0), first, strlen(first)));
    begin(NULL);
    uint32_t row = 0;
    for (; row < 20; row++) {
        strcat(all, names(row));
        strcat(all, "|");
    }
    TEST_ASSERT_EQUAL_INT(1, count(all, "settings="));
    TEST_ASSERT_EQUAL_INT(REC_SETTINGS_COUNT, count(all, "set:"));
    for (size_t i = 0; recording_settings_key(i) != NULL; i++) {
        char one[64];
        snprintf(one, sizeof(one), "set:%s=", recording_settings_key(i));
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, count(all, one), one);
    }
    TEST_ASSERT_NOT_NULL(strstr(all, "|set:sensitivity_threshold=600|"));
    TEST_ASSERT_NOT_NULL(strstr(all, "|set:motor_max_speed=255|"));
    TEST_ASSERT_NOT_NULL(strstr(all, "|set:od_series_context_gate=1|"));
    TEST_ASSERT_NULL(strstr(all, "SECRET"));
    TEST_ASSERT_NULL(recording_settings_key(REC_SETTINGS_COUNT));
}

void test_settings_list_has_no_text_and_no_key_twice(void) {
    static const char* const TEXTS[] = { "wifi", "host", "name", "path", "url", "zone", "file" };
    for (size_t i = 0; i < REC_SETTINGS_COUNT; i++) {
        for (size_t k = 0; k < sizeof(TEXTS) / sizeof(TEXTS[0]); k++) {
            TEST_ASSERT_NULL_MESSAGE(strstr(recording_settings_key(i), TEXTS[k]), SETTINGS[i].key);
        }
        for (size_t k = 0; k < i; k++) {
            TEST_ASSERT_TRUE(strcmp(recording_settings_key(i), recording_settings_key(k)) != 0);
        }
    }
}

void test_settings_negative_and_largest_values(void) {
    begin(NULL);
    write_list(0);
    cfg.cooldown_delay_ms = INT32_MIN;
    cfg.cooldown_random_ms = INT32_MAX;
    recording_settings_step(&rs, &cfg, 40);
    TEST_ASSERT_EQUAL_STRING(
        "set:cooldown_delay_ms=-2147483648|set:cooldown_random_ms=2147483647", names(40)
    );
}

void test_settings_change_is_on_its_own_row(void) {
    begin(NULL);
    TEST_ASSERT_LESS_THAN(30, write_list(0));
    recording_settings_step(&rs, &cfg, 30);
    cfg.sensitivity_threshold = 580;
    recording_settings_step(&rs, &cfg, 31);
    recording_settings_step(&rs, &cfg, 32);
    cfg.sensitivity_threshold = 560;
    cfg.arousal_early_stop = true;
    recording_settings_step(&rs, &cfg, 33);
    // The writer comes to them later.
    TEST_ASSERT_EQUAL_STRING("", names(30));
    TEST_ASSERT_EQUAL_STRING("set:sensitivity_threshold=580", names(31));
    TEST_ASSERT_EQUAL_STRING("", names(32));
    TEST_ASSERT_EQUAL_STRING("set:sensitivity_threshold=560|set:arousal_early_stop=1", names(33));
    TEST_ASSERT_EQUAL_STRING("", names(34));
}

void test_settings_list_keeps_the_values_of_the_start(void) {
    begin(NULL);
    cfg.od_series_context_gate = false; // the last of the list, changed before the first row
    recording_settings_step(&rs, &cfg, 0);
    char all[4096] = "";
    for (uint32_t row = 0; row < 20; row++) strcat(strcat(all, names(row)), "|");
    const char* start = strstr(all, "set:od_series_context_gate=1|");
    const char* change = strstr(all, "set:od_series_context_gate=0|");
    TEST_ASSERT_NOT_NULL(start);
    TEST_ASSERT_NOT_NULL(change);
    TEST_ASSERT_TRUE(start < change);
    TEST_ASSERT_EQUAL_INT(REC_SETTINGS_COUNT + 1, count(all, "set:"));
}

// The writer stands still while a setting changes at every step: the ring fills, nothing else happens,
// and once it writes again the newest value is there, never before the step it counted from.
void test_settings_newest_value_gets_in_after_a_full_ring(void) {
    begin(NULL);
    uint32_t row = write_list(0);
    const uint32_t first = row;
    for (; row < first + 500; row++) {
        cfg.sensitivity_threshold = 1000 + (int)row;
        if (row == first + 300) cfg.motor_max_speed = 77;
        recording_settings_step(&rs, &cfg, row);
    }
    const int newest = cfg.sensitivity_threshold;
    int last = 0;
    bool motor = false;
    for (uint32_t written = first; written < first + 520; written++) {
        if (written >= row) recording_settings_step(&rs, &cfg, written);
        const char* text = names(written);
        const char* at = strstr(text, "set:sensitivity_threshold=");
        for (; at != NULL; at = strstr(at + 1, "set:sensitivity_threshold=")) {
            int value = atoi(at + strlen("set:sensitivity_threshold="));
            TEST_ASSERT_GREATER_THAN(last, value);
            TEST_ASSERT_LESS_OR_EQUAL((int)written, value - 1000); // not before it counted
            last = value;
        }
        if (strstr(text, "set:motor_max_speed=77")) motor = true;
    }
    TEST_ASSERT_EQUAL_INT(newest, last);
    TEST_ASSERT_TRUE(motor);
}

// A whole settings file merged at one step: more than one row holds. All of it gets in.
void test_settings_many_changes_at_once_take_several_rows(void) {
    begin(NULL);
    uint32_t row = write_list(0);
    memset(&cfg, 1, sizeof(cfg)); // every setting changed (on/off too, as a byte of 1)
    cfg.od_series_context_gate = false;
    recording_settings_step(&rs, &cfg, row);
    int got = 0;
    for (uint32_t k = 0; k < 20; k++) got += count(names(row + k), "set:");
    TEST_ASSERT_EQUAL_INT(REC_SETTINGS_COUNT, got);
}

void test_settings_fit_behind_what_the_row_says_already(void) {
    begin(NULL);
    char text[REC_NAMES_MAX + 1];
    // The longest recording_start (REC_START_EVENT_SIZE).
    memset(text, 'x', REC_START_EVENT_SIZE - 1);
    text[REC_START_EVENT_SIZE - 1] = '\0';
    size_t len = recording_settings_names(&rs, 0, text, strlen(text), sizeof(text));
    TEST_ASSERT_LESS_OR_EQUAL(REC_NAMES_MAX, len);
    TEST_ASSERT_EQUAL_STRING_LEN("xx|settings=", text + REC_START_EVENT_SIZE - 3, 12);
    TEST_ASSERT_GREATER_THAN(0, count(text, "|set:"));
    // Too small a buffer: left as it is.
    char small[8] = "edge";
    TEST_ASSERT_EQUAL_size_t(4, recording_settings_names(&rs, 1, small, 4, sizeof(small)));
    TEST_ASSERT_EQUAL_STRING("edge", small);
}

static bool two_plugins(size_t index, char* name, size_t name_size, char* version, size_t version_size) {
    if (index > 1) return false;
    snprintf(name, name_size, "%s", index ? "a|b,c \"d\"\n" : "smart-lock");
    snprintf(version, version_size, "%s", index ? "" : "0.2.0-rc.1+x");
    return true;
}

void test_settings_plugins_come_after_the_list(void) {
    begin(two_plugins);
    char all[4096] = "";
    for (uint32_t row = 0; row < 20; row++) strcat(strcat(all, names(row)), "|");
    TEST_ASSERT_NOT_NULL(strstr(all, "|plugin:smart-lock=0.2.0-rc.1+x|plugin:a_b_c__d__=|"));
    TEST_ASSERT_EQUAL_INT(2, count(all, "plugin:"));
    const char* last = NULL;
    for (const char* at = all; (at = strstr(at, "set:")) != NULL; at++) last = at;
    TEST_ASSERT_TRUE(last < strstr(all, "plugin:"));
}

// With the ring of rows: a dropped row passes its changes on to the next one that is pushed.
void test_settings_of_a_dropped_row_go_to_the_next(void) {
    static recording_sample_t rows[64];
    static sample_ring_t ring;
    recording_sample_t row = { .detect_mode = 'S' };
    begin(NULL);
    sample_ring_init(&ring, rows, 64);
    int step = 0;
    for (; step < 64; step++) {
        recording_settings_step(&rs, &cfg, sample_ring_pushed(&ring));
        row.elapsed_ms = (unsigned long)step;
        TEST_ASSERT_TRUE(sample_ring_push(&ring, &row));
    }
    cfg.sensitivity_threshold = 111;
    recording_settings_step(&rs, &cfg, sample_ring_pushed(&ring));
    row.elapsed_ms = 64;
    TEST_ASSERT_FALSE(sample_ring_push(&ring, &row)); // dropped

    static char got[8192];
    memset(got, 0, sizeof(got));
    FILE* file = fmemopen(got, sizeof(got), "w");
    bool ok = true;
    const char* first = "recording_start=9.9.9";
    TEST_ASSERT_EQUAL_UINT32(64, sample_ring_write_csv_first(&ring, file, &ok, &first, &rs));
    fflush(file);
    TEST_ASSERT_NOT_NULL(strstr(got, ",recording_start=9.9.9|settings="));
    TEST_ASSERT_NULL(strstr(got, "=111"));
    recording_settings_step(&rs, &cfg, sample_ring_pushed(&ring));
    row.elapsed_ms = 65;
    row.markers = REC_MARK_EDGE;
    TEST_ASSERT_TRUE(sample_ring_push(&ring, &row));
    TEST_ASSERT_EQUAL_UINT32(1, sample_ring_write_csv_first(&ring, file, &ok, &first, &rs));
    fclose(file);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_NOT_NULL(strstr(got, "\n65,0,0,0,0,0,0,S,0,0,0,0,edge|set:sensitivity_threshold=111\n"));
}

// A recording of two rows: a readable file whose settings=<n> says that the list is not whole.
void test_settings_of_a_very_short_recording(void) {
    begin(NULL);
    int got = count(names(0), "set:") + count(names(1), "set:");
    TEST_ASSERT_GREATER_THAN(0, got);
    TEST_ASSERT_LESS_THAN(REC_SETTINGS_COUNT, got);
}

// One task that changes and notes, one that writes: values arrive whole, in order, at or after their
// step. (The host's memory ordering, not the ESP32's.)
#define STRESS_STEPS 100000u
static volatile uint32_t stress_row;

static void* stress_producer(void* arg) {
    (void)arg;
    for (uint32_t row = 30; row < STRESS_STEPS; row++) {
        cfg.sensitivity_threshold = (int)row;
        cfg.cooldown_delay_ms = (int)row * 2;
        recording_settings_step(&rs, &cfg, row);
        __atomic_store_n(&stress_row, row, __ATOMIC_RELEASE);
    }
    return NULL;
}

void test_settings_two_threads(void) {
    begin(NULL);
    write_list(0);
    stress_row = 0;
    pthread_t thread;
    TEST_ASSERT_EQUAL(0, pthread_create(&thread, NULL, stress_producer, NULL));
    int wrong = 0, limit = 0, delay = 0;
    for (uint32_t row = 30; row < STRESS_STEPS + 60; row++) {
        while (row < STRESS_STEPS && __atomic_load_n(&stress_row, __ATOMIC_ACQUIRE) < row) {}
        if (row == STRESS_STEPS) {
            pthread_join(thread, NULL);
        }
        if (row >= STRESS_STEPS) recording_settings_step(&rs, &cfg, row);
        for (char* token = strtok((char*)names(row), "|"); token; token = strtok(NULL, "|")) {
            int value = atoi(strchr(token, '=') + 1);
            bool is_limit = !strncmp(token, "set:sensitivity_threshold=", 26);
            int* last = is_limit ? &limit : &delay;
            int step = is_limit ? value : value / 2;
            if (value <= *last || step > (int)row || (!is_limit && value % 2)) wrong++;
            *last = value;
        }
    }
    TEST_ASSERT_EQUAL_INT(0, wrong);
    TEST_ASSERT_EQUAL_INT((int)STRESS_STEPS - 1, limit);
    TEST_ASSERT_EQUAL_INT(2 * ((int)STRESS_STEPS - 1), delay);
}
