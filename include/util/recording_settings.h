#ifndef __util__recording_settings_h
#define __util__recording_settings_h

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * The settings in a recording (doc/Configuration.md, "Automatic recordings"): names in the `events`
 * column, so that a replay needs nothing but the CSV.
 *
 *   settings=<n>           on the first row: how many settings the list has
 *   set:<key>=<value>      n of them, over as many of the first rows as they need, each of which has at
 *                          least one: the values at the recording's start. Any later one is a change,
 *                          on the row of the control step from which it counts.
 *   plugin:<name>=<version> each loaded plugin, after the list
 *
 * The control task compares the settings at the start of each control step and puts what changed into
 * a small ring (single producer, single consumer, as util/sample_ring.h); the recording's writer task
 * makes the text. No device dependencies: test/test_native/test_recording_settings.c.
 */

/**
 * The list: every setting the control code reads (tools/replay/test_replay.py fails if one is
 * missing), and what is needed to read a recording. Whole numbers and on/off only: a text setting
 * (a network's name, a password, an address) does not compile here (REC_SETTING_SIZE).
 */
#define RECORDING_SETTINGS(X)                                                                      \
    X(sensitivity_threshold)                                                                       \
    X(vibration_mode)                                                                              \
    X(motor_max_speed)                                                                             \
    X(motor_min_speed)                                                                             \
    X(motor_ramp_time_s)                                                                           \
    X(cooldown_delay_ms)                                                                           \
    X(cooldown_random_ms)                                                                          \
    X(arousal_holdoff_ms)                                                                          \
    X(pressure_smoothing)                                                                          \
    X(use_average_values)                                                                          \
    X(update_frequency_hz)                                                                         \
    X(sensor_sensitivity)                                                                          \
    X(arousal_decay_rate)                                                                          \
    X(arousal_decay_mode)                                                                          \
    X(arousal_peak_min_amplitude)                                                                  \
    X(arousal_drift_follow_s)                                                                      \
    X(arousal_early_stop)                                                                          \
    X(arousal_limit_floor_percent)                                                                 \
    X(inflation_target_percent)                                                                    \
    X(cal_enabled)                                                                                 \
    X(cal_ref_clench)                                                                              \
    X(cal_clench)                                                                                  \
    X(cal_rest)                                                                                    \
    X(cal_noise)                                                                                   \
    X(od_mode)                                                                                     \
    X(od_detection_armed)                                                                          \
    X(od_arousal_gate_percent)                                                                     \
    X(od_sustained_threshold)                                                                      \
    X(od_sustained_fallback_ms)                                                                    \
    X(od_sustained_dropout_ms)                                                                     \
    X(od_peak_min_amplitude)                                                                       \
    X(od_rhythmic_min_peaks)                                                                       \
    X(od_rhythmic_interval_min_ms)                                                                 \
    X(od_rhythmic_interval_max_ms)                                                                 \
    X(od_rhythmic_interval_variance_ms)                                                            \
    X(od_rhythmic_timeout_ms)                                                                      \
    X(od_relax_gate)                                                                               \
    X(od_relax_gate_counts)                                                                        \
    X(od_episode_tracking)                                                                         \
    X(od_recovery_ms)                                                                              \
    X(od_auto_rezero_ms)                                                                           \
    X(od_auto_rezero_before_orgasm)                                                                \
    X(od_clench_arousal_boost)                                                                     \
    X(od_clench_arousal_boost_amount)                                                              \
    X(od_series_min_rise)                                                                          \
    X(od_series_max_width_ms)                                                                      \
    X(od_series_context_gate)

#define REC_SETTING_ONE(field) +1
enum { REC_SETTINGS_COUNT = 0 RECORDING_SETTINGS(REC_SETTING_ONE) };

// A field's size, for the three types a setting here may have. A text (an array of char or a pointer
// to one) is none of them: the compiler stops with an error.
#define REC_SETTING_SIZE(field) _Generic(((config_t*)0)->field, bool: 1, uint8_t: 1, int: 4)

// Changes waiting for the writer: room for the whole list at the start and a change at each of the
// next steps. More than the largest list, a power of two.
#define REC_CHANGES 64

/**
 * The memory of one recording: 47 * 4 + 64 * 8 = 700 bytes. Read and written only as whole 32-bit
 * words, so it may lie in instruction RAM (data_logger.c puts it there, behind the rows).
 */
typedef struct {
    volatile uint32_t said[REC_SETTINGS_COUNT]; // the value of each put into the ring last
    volatile uint32_t changes[REC_CHANGES][2];  // the row and the setting (row << 8 | index), the value
} recording_settings_store_t;

/** Plugin number `index`: its name and version ("" if it has none). False if there is none. */
typedef bool (*recording_plugin_at_t)(
    size_t index, char* name, size_t name_size, char* version, size_t version_size
);

typedef struct {
    recording_settings_store_t* store;
    uint32_t head; // written by the producer only
    uint32_t tail; // written by the consumer only
    // The consumer's only.
    bool begun;        // settings=<n> is written
    uint8_t listed;    // settings of the first list written
    size_t plugins;    // plugins written
    recording_plugin_at_t plugin_at; // NULL once all are written
} recording_settings_t;

/**
 * Producer, before the consumer runs: a recording begins with the values `cfg` has now. `plugin_at`
 * (may be NULL) is called by the consumer.
 */
void recording_settings_start(
    recording_settings_t* settings, recording_settings_store_t* store, const config_t* cfg,
    recording_plugin_at_t plugin_at
);

/**
 * Producer, at the start of a control step, before it reads a setting: notes what changed since the
 * last call. `row`: the number of the row this step will push (rows pushed so far). A full ring takes
 * no more: what is left is noted at a later step, with the value it has then.
 *
 * One load and one comparison for each setting; no lock, no allocation, no waiting.
 */
void recording_settings_step(recording_settings_t* settings, const config_t* cfg, uint32_t row);

// Most characters recording_settings_names() makes of a row's text, what it held before included, so
// that a row's events stay under about 200 bytes.
#define REC_NAMES_MAX 180

/**
 * Consumer, for row number `row` (from 0, one after the other): adds the names that go on it to
 * `text`, which holds `len` characters, joined with "|". What does not fit goes on the next rows.
 * Returns the new length. `size` is at least REC_NAMES_MAX + 1.
 */
size_t recording_settings_names(
    recording_settings_t* settings, uint32_t row, char* text, size_t len, size_t size
);

/** The config.json key of setting `index`; NULL past the end. */
const char* recording_settings_key(size_t index);

#ifdef __cplusplus
}
#endif

#endif
