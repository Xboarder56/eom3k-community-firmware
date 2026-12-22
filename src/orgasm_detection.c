#include "orgasm_detection.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "orgasm_control.h"
#include "system/event_manager.h"
#include "util/arousal_limit.h"
#include "util/relax_gate.h"
#include <math.h>
#include <string.h>

static const char* TAG = "orgasm_detection";

// The settings in sensor counts, for this tick: scaled by the pressure calibration (Limit
// Scaling, orgasm_control_get_cal_scale_permille()) when it is on, else exactly as set.
// od_sustained_threshold, od_peak_min_amplitude and od_relax_gate_counts are the only od_*
// settings in counts; the others are times, a percentage of the (already scaled) limit, or
// arousal points.
static struct {
    int sustained_threshold;
    int peak_min_amplitude;
    int relax_gate_counts;
} od_counts;

// Same upper bound as CLAMP(od_relax_gate_counts, ...) in config_defs.c.
#define OD_RELAX_GATE_COUNTS_MAX 500

static void _scale_counts(void) {
    int permille = orgasm_control_get_cal_scale_permille();
    od_counts.sustained_threshold = arousal_scale_apply(Config.od_sustained_threshold, permille);
    od_counts.peak_min_amplitude = arousal_scale_apply(Config.od_peak_min_amplitude, permille);
    od_counts.relax_gate_counts = arousal_scale_apply(Config.od_relax_gate_counts, permille);
    // Held to the settings' own ranges (config_defs.c): od_relax_gate_counts at most 500. The
    // other two allow any count; arousal_scale_apply() keeps them at most 65535, far above any
    // reading. A setting of 0 stays 0; at x1 (or cal_enabled off) every value is exactly as set.
    if (od_counts.relax_gate_counts > OD_RELAX_GATE_COUNTS_MAX) {
        od_counts.relax_gate_counts = OD_RELAX_GATE_COUNTS_MAX;
    }
}

// How long the pressure must have been steady before a stale baseline is re-seeded. Contractions
// of one orgasm can pause; a pause shorter than this never ends the DETECTED state. If
// od_recovery_ms plus one second is longer, that applies instead.
#define OD_AUTO_REZERO_QUIET_MS 10000UL

// A gap between two readings longer than this starts the steady run again. It has to be shorter
// than a contraction, so that a blocked main loop cannot hide one, and longer than any ordinary
// control tick (about 30 ms at the default update_frequency_hz).
#define OD_STEADY_MAX_GAP_MS 150UL

// Ring buffer for peak timestamps and amplitudes
#define PEAK_RING_SIZE OD_RHYTHMIC_MIN_PEAKS_MAX

typedef struct {
    unsigned long timestamp_ms;
    uint16_t amplitude; // peak-to-trough excursion
} peak_record_t;

static struct {
    orgasm_detect_state_t state;

    // Baseline tracking (slow EMA, ~5 s time constant)
    float baseline;
    bool baseline_initialized;

    // Sustained phase timing
    unsigned long sustained_start_ms;
    unsigned long last_above_threshold_ms;

    // od_episode_tracking only (all unused with it off):
    // - lowest reading in IDLE, renewed at least every od_rhythmic_interval_max_ms, and when it
    //   was taken: the trough before the rise that starts SUSTAINED, so that its peak can count;
    // - the current rise is od_peak_min_amplitude above the trough since the last peak (set once
    //   per rise, cleared by the next peak);
    // - start of the time held under the threshold rule alone, for the sustained fallback.
    uint16_t idle_trough;
    unsigned long idle_trough_ms;
    bool rise_seen;
    unsigned long held_start_ms;
    unsigned long last_contraction_ms;
    // The setting as it was when this episode began (IDLE -> SUSTAINED). The episode runs under
    // it to its end: the timers above are only kept in an episode that began with it on, and
    // sustained_start_ms is the fallback's start only in one that began with it off, so a switch
    // part-way would read a stale time and could report an orgasm at once.
    bool episode;
    // The clench has lasted od_sustained_fallback_ms: no more Clench Boost for it (_boost_track()).
    bool boost_over;

    // Last time the detector was in a state that is not watched for a stale baseline, or the
    // pressure was back at the baseline.
    unsigned long last_near_baseline_ms;

    // Steady run: the lowest and highest reading since the pressure last moved by a contraction's
    // worth, when that run began, and the time of the latest reading.
    uint16_t steady_min;
    uint16_t steady_max;
    unsigned long steady_start_ms;
    unsigned long steady_last_ms;

    // Peak detection (simple 3-sample comparator)
    uint16_t prev_pressure[3]; // [oldest, mid, newest]
    uint8_t prev_count;        // how many samples we've collected
    uint16_t peak_trough;      // running local minimum for peak amplitude calc

    // Rhythmic peak ring buffer
    peak_record_t peaks[PEAK_RING_SIZE];
    uint8_t peak_write_idx;
    uint8_t peak_count; // total peaks detected in current episode
    // Lowest pressure above the baseline since the last counted peak (od_relax_gate).
    long relax_lowest;

    // Detection result
    bool last_was_rhythmic;
    // What the last detection was: "sustained", "rhythm" or "series"; NULL before any.
    const char* last_source;
    unsigned long detected_at_ms;

    // Last computed interval for logging
    uint16_t last_interval_ms;
} det;

// ---- Internal helpers

static unsigned long _now_ms(void) {
    return (unsigned long)(esp_timer_get_time() / 1000UL);
}

/**
 * @brief Update the slow EMA baseline tracker.
 *
 * Time constant is 250 control ticks of the releases up to 2.1.0 (written there as "5 seconds at
 * 50 Hz"), which is about 7 seconds (250 x OC_LEGACY_TICK_S). For a tick of tick_s seconds:
 *   alpha = 1 - exp(-(tick_s / OC_LEGACY_TICK_S) / 250)
 * 
 * Parts of this algorithm were derived from the Mercury chamber position tracking. Support will not
 * be provided to try and understand this, the full documentation is internal.
 */
static void _update_baseline(uint16_t pressure) {
    if (!det.baseline_initialized) {
        det.baseline = (float)pressure;
        det.baseline_initialized = true;
        return;
    }

    float tau_ticks = 5.0f * 50.0f;
    float alpha =
        1.0f - expf(-(orgasm_control_get_tick_seconds() / OC_LEGACY_TICK_S) / tau_ticks);

    // Only track baseline downward or during IDLE — don't chase sustained clenches upward.
    if (det.state == OD_STATE_IDLE) {
        det.baseline = det.baseline + alpha * ((float)pressure - det.baseline);
    } else {
        // During active detection, only let baseline drift downward (or very slowly up).
        if (pressure < det.baseline) {
            det.baseline = det.baseline + alpha * ((float)pressure - det.baseline);
        }
    }
}

/**
 * @brief Simple 3-sample peak detector. Returns true if prev_pressure[1] is a local maximum
 *        above the minimum amplitude threshold.
 */
static bool _detect_peak(uint16_t* out_amplitude) {
    if (det.prev_count < 3) return false;

    uint16_t a = det.prev_pressure[0];
    uint16_t b = det.prev_pressure[1]; // candidate peak
    uint16_t c = det.prev_pressure[2];

    if (b > a && b >= c) {
        // Local maximum found. Compute amplitude as peak - trough.
        uint16_t amplitude = (b > det.peak_trough) ? (b - det.peak_trough) : 0;

        if (amplitude >= (uint16_t)od_counts.peak_min_amplitude) {
            *out_amplitude = amplitude;
            det.peak_trough = c; // reset trough for next peak
            return true;
        }
    }

    // Track trough (running minimum since last peak)
    if (c < det.peak_trough) {
        det.peak_trough = c;
    }

    return false;
}

/**
 * @brief Record a detected peak into the ring buffer.
 */
static void _record_peak(unsigned long timestamp_ms, uint16_t amplitude) {
    det.peaks[det.peak_write_idx].timestamp_ms = timestamp_ms;
    det.peaks[det.peak_write_idx].amplitude = amplitude;
    det.peak_write_idx = (det.peak_write_idx + 1) % PEAK_RING_SIZE;
    det.peak_count++;
    relax_gate_reset(&det.relax_lowest);
}

/**
 * @brief A peak found by _detect_peak() that the relaxation rule (od_relax_gate) does not count:
 * the pressure has not come back near the baseline since the last counted peak.
 */
static bool _relax_skip(void) {
    return relax_gate_skip(
        Config.od_relax_gate, od_counts.relax_gate_counts, det.peak_count, det.relax_lowest
    );
}

/**
 * @brief Check if the last N peaks form a rhythmic pattern within the configured interval bounds.
 * @param min_consecutive  Minimum consecutive peaks that must be in rhythm.
 * @return true if rhythmic pattern detected.
 */
static bool _check_rhythmic(int min_consecutive) {
    if (det.peak_count < (uint8_t)min_consecutive) return false;

    // Walk backward through the ring buffer checking intervals.
    int consecutive = 0;
    float sum_interval = 0;
    float sum_sq_interval = 0;

    int count = det.peak_count < PEAK_RING_SIZE ? det.peak_count : PEAK_RING_SIZE;
    if (count < min_consecutive) return false;

    for (int i = 0; i < count - 1; i++) {
        int idx_newer = (det.peak_write_idx - 1 - i + PEAK_RING_SIZE) % PEAK_RING_SIZE;
        int idx_older = (det.peak_write_idx - 2 - i + PEAK_RING_SIZE) % PEAK_RING_SIZE;

        unsigned long newer = det.peaks[idx_newer].timestamp_ms;
        unsigned long older = det.peaks[idx_older].timestamp_ms;

        if (newer <= older) break; // corrupted or wrapped data

        unsigned long interval = newer - older;
        det.last_interval_ms = (uint16_t)(interval > 0xFFFF ? 0xFFFF : interval);

        if (interval < (unsigned long)Config.od_rhythmic_interval_min_ms ||
            interval > (unsigned long)Config.od_rhythmic_interval_max_ms) {
            break; // out of expected cadence range
        }

        consecutive++;
        sum_interval += (float)interval;
        sum_sq_interval += (float)interval * (float)interval;
    }

    if (consecutive < min_consecutive - 1) return false; // need N peaks = N-1 intervals

    // Check interval variance
    float n = (float)consecutive;
    float mean = sum_interval / n;
    float variance = (sum_sq_interval / n) - (mean * mean);
    float std_dev = sqrtf(variance > 0 ? variance : 0);

    return std_dev <= (float)Config.od_rhythmic_interval_variance_ms;
}

/**
 * @brief Reset detection state to IDLE.
 */
// Set only while the detector dispatches EVT_ORGASM_START, so that a handler (the recording, the
// WebSocket event) can tell which rule reported; see orgasm_detection_get_report_source().
static const char* volatile report_source;

// A detection by `source`: noted, and reported (EVT_ORGASM_START) if detection is armed.
static void _detected(const char* source, uint16_t arousal) {
    det.last_source = source;
    if (!Config.od_detection_armed) return;
    report_source = source;
    event_manager_dispatch(EVT_ORGASM_START, NULL, arousal);
    report_source = NULL;
}

static void _reset_to_idle(void) {
    det.state = OD_STATE_IDLE;
    det.episode = false;
    det.boost_over = false;
    det.idle_trough = 0xFFFF;
    det.rise_seen = false;
    det.peak_count = 0;
    det.peak_write_idx = 0;
    det.peak_trough = 0xFFFF;
    det.last_interval_ms = 0;
    det.sustained_start_ms = 0;
    det.last_above_threshold_ms = 0;
    memset(det.peaks, 0, sizeof(det.peaks));
    relax_gate_reset(&det.relax_lowest);
}

/**
 * @brief od_episode_tracking, IDLE: follow the lowest reading of the last
 *        od_rhythmic_interval_max_ms or so (renewed from the current reading once it is older).
 *        It is the trough of the rise that starts SUSTAINED (seen in a replayed recording).
 */
static void _track_idle_trough(uint16_t pressure, unsigned long now) {
    unsigned long max_age = Config.od_rhythmic_interval_max_ms > 0
                                ? (unsigned long)Config.od_rhythmic_interval_max_ms
                                : 0;
    if (det.idle_trough == 0xFFFF || pressure <= det.idle_trough ||
        now - det.idle_trough_ms > max_age) {
        det.idle_trough = pressure;
        det.idle_trough_ms = now;
    }
}

/**
 * @brief od_episode_tracking, SUSTAINED and RHYTHMIC: true once per contraction, when its rise
 *        first reaches od_peak_min_amplitude above the trough since the last peak. Measured from
 *        that trough, not from the baseline, so a baseline that a slow rise has pushed up does
 *        not hide it (seen in a replayed recording).
 */
static bool _rise_started(uint16_t pressure) {
    if (det.rise_seen || det.peak_trough == 0xFFFF || pressure <= det.peak_trough) return false;
    if ((int)pressure - (int)det.peak_trough < od_counts.peak_min_amplitude) return false;
    det.rise_seen = true;
    return true;
}

/**
 * @brief How long the clench has lasted, as the sustained fallback counts it.
 */
static unsigned long _held_ms(bool episode, unsigned long now) {
    return now - (episode ? det.held_start_ms : det.sustained_start_ms);
}

/**
 * @brief SUSTAINED and RHYTHMIC: Clench Boost ends once the clench has lasted
 *        od_sustained_fallback_ms, until the next one. Where the sustained fallback may report
 *        (AUTO, SUSTAINED) it ends the state, and the boost with it, at that time; the other modes
 *        would stay in the state for as long as the pressure is up. After a lasting rise of the
 *        resting pressure that is for good, and the boost kept the motor off all that time.
 */
static void _boost_track(bool episode, unsigned long now) {
    if (_held_ms(episode, now) >= (unsigned long)Config.od_sustained_fallback_ms) {
        det.boost_over = true;
    }
}

// ---- Series mode (od_mode OD_MODE_SERIES, experimental)
//
// A detector of its own, beside the state machine below, that looks for a series of short
// contractions and nothing else. It needs no baseline, so a resting pressure that a slow rise or a
// held clench has moved does not hide the contractions. Per control step, pressure only:
//   pulse   a rise of at least A above the lowest reading of the last SERIES_FLOOR_MS that falls
//           back to half its height while it is at most od_series_max_width_ms wide at half
//           height. A rise that stays up longer than twice that is a hold: its level becomes the
//           floor, so a contraction made on top of a held clench still counts.
//   relaxed the low point before a pulse is at most R above the low point before the one before
//           (the pressure came back down between them).
//   series  od_rhythmic_min_peaks relaxed pulses in a row, each od_rhythmic_interval_min_ms to
//           od_rhythmic_interval_max_ms after the one before. One report per series.
// A is od_series_min_rise, or od_peak_min_amplitude when that is 0; R is od_relax_gate_counts.
// Both are scaled by Limit Scaling like the other counts. Widths and times are measured on the
// readings' own times, so a gap in the readings (a blocked main loop) inside a rise makes it at
// least as wide as the gap: a gap longer than the width limit turns the rise into a non-pulse.
//
// The values are not fitted to anyone's recordings: the interval bounds, the pulse count and the
// relaxation level are the existing rhythmic settings, and the width is from published
// measurements (a contraction of about 0.8 s, Shafik 1998). Like the rhythmic path it is held
// back by half of od_arousal_gate_percent, and optionally by od_series_context_gate.
//
// In series mode the rest of the detector still runs (its states drive Clench Arousal Boost and
// the edge_start event), but its own two orgasm reports, the sustained fallback and the rhythmic
// confirmation, are left out: only a series reports. The report itself is the only output; the
// motor is never touched here.

// The floor is the lowest reading of SERIES_FLOOR_BUCKETS x SERIES_BUCKET_MS (2.5 s).
#define SERIES_FLOOR_BUCKETS 10
#define SERIES_BUCKET_MS 250UL
// Readings kept to measure a pulse's width: 2.7 s at the default rate (about 35 a second), more
// than twice the largest width allowed. A pulse wider than the ring is never counted.
#define SERIES_RING 96
// od_series_context_gate: the motor on in automatic mode or under a plugin within this time.
#define SERIES_CONTEXT_MS 15000UL

static struct {
    bool active; // set up for the current run of series mode
    uint16_t floor_bucket[SERIES_FLOOR_BUCKETS];
    int bucket_idx;
    unsigned long bucket_ms;
    unsigned long ring_ms[SERIES_RING];
    uint16_t ring_p[SERIES_RING];
    int ring_idx;
    bool high; // in a rise of at least A
    bool have_prev, reported;
    unsigned long rise_ms, peak_ms, prev_peak_ms, last_motor_ms;
    uint16_t peak, trough, prev_trough;
    int count;
} series;

static void _series_refloor(uint16_t pressure, unsigned long now) {
    for (int i = 0; i < SERIES_FLOOR_BUCKETS; i++) series.floor_bucket[i] = pressure;
    series.bucket_ms = now;
    series.high = false;
}

static void _series_start(uint16_t pressure, unsigned long now) {
    memset(&series, 0, sizeof(series));
    for (int i = 0; i < SERIES_RING; i++) {
        series.ring_ms[i] = now;
        series.ring_p[i] = pressure;
    }
    _series_refloor(pressure, now);
    series.active = true;
}

/**
 * @brief One control step of series mode.
 * @return true when a series is complete at this step and its report is due.
 */
static bool _series_tick(uint16_t pressure, uint16_t arousal, unsigned long now) {
    if (!series.active) _series_start(pressure, now);

    int a = Config.od_series_min_rise > 0
                ? arousal_scale_apply(Config.od_series_min_rise, orgasm_control_get_cal_scale_permille())
                : od_counts.peak_min_amplitude;
    int r = od_counts.relax_gate_counts;
    unsigned long width_max = (unsigned long)Config.od_series_max_width_ms;
    bool fire = false;

    series.ring_idx = (series.ring_idx + 1) % SERIES_RING;
    series.ring_ms[series.ring_idx] = now;
    series.ring_p[series.ring_idx] = pressure;
    // The motor on in automatic mode or under a plugin's control; manual mode does not count.
    orgasm_output_mode_t out_mode = orgasm_control_get_output_mode();
    if ((out_mode == OC_AUTOMAITC_CONTROL || out_mode == OC_PLUGIN_CONTROL) &&
        orgasm_control_get_motor_speed() > 0) {
        series.last_motor_ms = now;
    }

    if (!series.high) {
        while (now - series.bucket_ms >= SERIES_BUCKET_MS) {
            series.bucket_idx = (series.bucket_idx + 1) % SERIES_FLOOR_BUCKETS;
            series.floor_bucket[series.bucket_idx] = pressure;
            series.bucket_ms += SERIES_BUCKET_MS;
        }
        if (pressure < series.floor_bucket[series.bucket_idx]) {
            series.floor_bucket[series.bucket_idx] = pressure;
        }
        uint16_t trough = series.floor_bucket[0];
        for (int i = 1; i < SERIES_FLOOR_BUCKETS; i++) {
            if (series.floor_bucket[i] < trough) trough = series.floor_bucket[i];
        }
        // A of 0 or less (both settings 0) counts nothing.
        if (a > 0 && (int)pressure - (int)trough >= a) {
            series.high = true;
            series.rise_ms = now;
            series.peak = pressure;
            series.peak_ms = now;
            series.trough = trough;
        }
    } else {
        if (pressure > series.peak) {
            series.peak = pressure;
            series.peak_ms = now;
        }
        // Half height, in half counts to stay in whole numbers: 2 x pressure <= trough + peak.
        long half2 = (long)series.trough + (long)series.peak;
        if (2L * (long)pressure <= half2) {
            // Back down to half height: the width is the time since the pressure last rose
            // through half height, found in the ring.
            unsigned long width_start = now;
            bool found = false;
            int k = series.ring_idx;
            for (int j = 0; j < SERIES_RING - 1; j++) {
                k = (k - 1 + SERIES_RING) % SERIES_RING;
                if (series.ring_ms[k] <= series.peak_ms && 2L * (long)series.ring_p[k] <= half2) {
                    found = true;
                    break;
                }
                width_start = series.ring_ms[k];
            }
            unsigned long width = now - width_start;
            _series_refloor(pressure, now);
            if (found && width <= width_max) {
                unsigned long interval = series.peak_ms - series.prev_peak_ms;
                bool in_rhythm = series.have_prev &&
                                 interval >= (unsigned long)Config.od_rhythmic_interval_min_ms &&
                                 interval <= (unsigned long)Config.od_rhythmic_interval_max_ms;
                bool relaxed =
                    series.have_prev && ((int)series.trough - (int)series.prev_trough) <= r;
                if (in_rhythm && relaxed) {
                    series.count++;
                } else {
                    series.count = 1;
                    series.reported = false;
                }
                series.prev_peak_ms = series.peak_ms;
                series.prev_trough = series.trough;
                series.have_prev = true;
                if (series.count >= Config.od_rhythmic_min_peaks && !series.reported) {
                    bool gate = true;
                    if (Config.od_arousal_gate_percent > 0) {
                        // Halved, as on the rhythmic path.
                        int gate_level = (orgasm_control_get_detector_gate_base() *
                                          Config.od_arousal_gate_percent) /
                                         200;
                        gate = arousal >= (uint16_t)gate_level;
                    }
                    if (Config.od_series_context_gate) {
                        gate = gate && series.last_motor_ms != 0 &&
                               (now - series.last_motor_ms) <= SERIES_CONTEXT_MS;
                    }
                    if (gate) {
                        fire = true;
                        series.reported = true;
                    }
                }
            }
        } else if (now - series.rise_ms > 2UL * width_max) {
            // A hold: its level is the floor for what follows.
            _series_refloor(pressure, now);
        }
    }
    // No pulse for longer than the longest interval: the series has ended.
    if (series.have_prev && !series.high &&
        now - series.prev_peak_ms > (unsigned long)Config.od_rhythmic_interval_max_ms) {
        series.count = 0;
        series.reported = false;
    }
    return fire;
}

// ---- Public API

void orgasm_detection_init(void) {
    memset(&det, 0, sizeof(det));
    det.peak_trough = 0xFFFF;
    det.idle_trough = 0xFFFF;
    det.steady_min = 0xFFFF;
    det.baseline_initialized = false;
    relax_gate_reset(&det.relax_lowest);
    series.active = false;
    ESP_LOGI(TAG, "Orgasm detection initialized (mode=%d)", Config.od_mode);
}

void orgasm_detection_tick(uint16_t pressure, uint16_t arousal) {
    unsigned long now = _now_ms();
    _scale_counts();

    // Always update baseline
    _update_baseline(pressure);

    // Shift pressure history
    det.prev_pressure[0] = det.prev_pressure[1];
    det.prev_pressure[1] = det.prev_pressure[2];
    det.prev_pressure[2] = pressure;
    if (det.prev_count < 3) det.prev_count++;

    // Follow the steady run. "Steady" means the pressure has moved by less than one contraction
    // (od_peak_min_amplitude), and never by more than half of od_sustained_threshold whatever that
    // setting is. The run starts again when the pressure leaves that band, and after a gap in the
    // readings (a blocked main loop), because a contraction in the gap would not have been seen.
    int steady_limit = od_counts.peak_min_amplitude;
    if (steady_limit > od_counts.sustained_threshold / 2) {
        steady_limit = od_counts.sustained_threshold / 2;
    }
    // A gap is a pause in the readings of more than OD_STEADY_MAX_GAP_MS. Where
    // update_frequency_hz is set so low that ordinary readings are further apart than that, it is
    // a pause of more than one and a half update periods.
    unsigned long max_gap_ms = OD_STEADY_MAX_GAP_MS;
    int update_hz = Config.update_frequency_hz;
    if (update_hz > 0 && 1500UL / (unsigned long)update_hz > max_gap_ms) {
        max_gap_ms = 1500UL / (unsigned long)update_hz;
    }
    if (pressure < det.steady_min) det.steady_min = pressure;
    if (pressure > det.steady_max) det.steady_max = pressure;
    if ((int)det.steady_max - (int)det.steady_min >= steady_limit ||
        (now - det.steady_last_ms) > max_gap_ms) {
        det.steady_min = pressure;
        det.steady_max = pressure;
        det.steady_start_ms = now;
    }
    det.steady_last_ms = now;

    // Pressure relative to baseline
    long pressure_above_baseline = (long)pressure - (long)det.baseline;

    // Arousal gate: check if arousal is high enough to arm detection
    bool arousal_gate_met = true;
    if (Config.od_arousal_gate_percent > 0) {
        int gate_level =
            (orgasm_control_get_detector_gate_base() * Config.od_arousal_gate_percent) / 100;
        arousal_gate_met = (arousal >= (uint16_t)gate_level);
    }

    orgasm_detect_mode_t mode = (orgasm_detect_mode_t)Config.od_mode;

    // Stale baseline release.
    //
    // Outside IDLE the baseline only follows the pressure downward, and the only way out of
    // DETECTED is for the pressure to come back near that baseline. When the resting pressure
    // itself has moved up (the plug was inflated or re-seated, the user changed posture), that
    // never happens and the detector reports nothing more for the rest of the session. A muscle
    // contraction relaxes again; a new resting level does not. So when the detector has been in
    // DETECTED with the pressure away from the baseline for od_auto_rezero_ms, and the pressure is
    // steady, take the current resting level as the new baseline and return to IDLE. Nothing
    // changes before that time has passed, and nothing changes before an orgasm has been
    // reported. od_auto_rezero_ms 0 (the default) switches this off.
    //
    // The pressure must be steady because an orgasm can last longer than od_auto_rezero_ms. A
    // baseline set between two contractions would make each further contraction look like the
    // start of a new event, and a second orgasm would be reported. While the pressure still
    // swings, the timer keeps running and the re-seed follows once the pressure has been steady
    // for OD_AUTO_REZERO_QUIET_MS. Contractions that resume after a longer pause than that are
    // reported as a new event (extra edge starts, and a second orgasm start if they form a regular
    // series again); no fixed time can rule that out, which is why this is off unless
    // od_auto_rezero_ms is set.
    //
    // With od_auto_rezero_before_orgasm the same release also applies to SUSTAINED and RHYTHMIC. That
    // stops a stale SUSTAINED state from reporting an orgasm the next time arousal reaches the
    // gate, but a stale SUSTAINED state also keeps listening for rhythmic contractions without
    // the dropout rule, so a few detections that depend on that are lost.
    //
    // The new baseline is the lowest reading of the steady run, not the latest reading.
    bool near_baseline = (pressure_above_baseline < od_counts.sustained_threshold / 2);
    // The timer restarts only well inside the recovery range. If it restarted anywhere in that
    // range, a resting level at the edge of it would restart the timer on every noisy reading
    // without ever staying inside for od_recovery_ms, and the detector would stay stuck.
    bool timer_restart = (pressure_above_baseline < od_counts.sustained_threshold / 4);
    bool watched = Config.od_auto_rezero_before_orgasm ? (det.state != OD_STATE_IDLE)
                                                   : (det.state == OD_STATE_DETECTED);
    int rezero_ms = Config.od_auto_rezero_ms;
    if (!watched || timer_restart) {
        det.last_near_baseline_ms = now;
    } else if (rezero_ms > 0 &&
               (now - det.last_near_baseline_ms) > (unsigned long)rezero_ms) {
        // Never shorter than the normal recovery plus a second: where the normal recovery rule
        // applies, it decides first.
        unsigned long quiet_ms = OD_AUTO_REZERO_QUIET_MS;
        if (Config.od_recovery_ms > 0 &&
            (unsigned long)Config.od_recovery_ms + 1000UL > quiet_ms) {
            quiet_ms = (unsigned long)Config.od_recovery_ms + 1000UL;
        }
        if ((now - det.steady_start_ms) >= quiet_ms) {
            det.baseline = (float)det.steady_min;
            ESP_LOGI(
                TAG, "Detector stuck for %d ms, re-zeroed at %.0f", rezero_ms, det.baseline
            );
            _reset_to_idle();
            det.last_near_baseline_ms = now;
            return;
        }
    }

    // Fixed for an episode at its start (see det.episode); a change applies from the next IDLE.
    bool episode = det.state == OD_STATE_IDLE ? Config.od_episode_tracking : det.episode;

    // Series mode: a complete series is reported (unless already in DETECTED) and ends this step.
    if (mode != OD_MODE_SERIES) {
        series.active = false;
    } else if (_series_tick(pressure, arousal, now) && det.state != OD_STATE_DETECTED) {
        det.state = OD_STATE_DETECTED;
        det.last_was_rhythmic = true;
        det.detected_at_ms = now;
        ESP_LOGI(TAG, "-> DETECTED (contraction series, %d)", series.count);
        _detected("series", arousal);
        return;
    }

    switch (det.state) {
    case OD_STATE_IDLE: {
        if (episode) _track_idle_trough(pressure, now);
        if (pressure_above_baseline >= od_counts.sustained_threshold && arousal_gate_met) {
            det.state = OD_STATE_SUSTAINED;
            det.sustained_start_ms = now;
            det.last_above_threshold_ms = now;
            det.peak_count = 0;
            det.peak_write_idx = 0;
            det.peak_trough = pressure; // init trough to current value
            det.episode = episode;
            det.boost_over = false;
            if (episode) {
                // The trough before this rise, so that the peak that started SUSTAINED counts.
                if (det.idle_trough < pressure) det.peak_trough = det.idle_trough;
                det.rise_seen = false;
                det.held_start_ms = now;
                det.last_contraction_ms = now;
            }
            det.last_interval_ms = 0;
            memset(det.peaks, 0, sizeof(det.peaks));
            relax_gate_reset(&det.relax_lowest);
            ESP_LOGD(TAG, "IDLE -> SUSTAINED (pressure=%d, baseline=%.0f)", pressure, det.baseline);
            if (Config.od_detection_armed) {
                event_manager_dispatch(EVT_EDGE_START, NULL, arousal);
            }
        }
        break;
    }

    case OD_STATE_SUSTAINED: {
        // Check for dropout: pressure fell below threshold for too long
        if (pressure_above_baseline >= od_counts.sustained_threshold) {
            det.last_above_threshold_ms = now;
            if (episode) det.last_contraction_ms = now;
        } else if (episode) {
            // Episode tracking: a new contraction also keeps the episode going. The time held
            // under the threshold rule alone starts again once that rule would have ended it,
            // so that the sustained fallback below still needs a held clench.
            if (_rise_started(pressure)) det.last_contraction_ms = now;
            if ((now - det.last_above_threshold_ms) >
                (unsigned long)Config.od_sustained_dropout_ms) {
                det.held_start_ms = now;
            }
            if ((now - det.last_contraction_ms) > (unsigned long)Config.od_sustained_dropout_ms) {
                ESP_LOGD(TAG, "SUSTAINED -> IDLE (dropout, no contraction)");
                _reset_to_idle();
                break;
            }
        } else if ((now - det.last_above_threshold_ms) > (unsigned long)Config.od_sustained_dropout_ms) {
            ESP_LOGD(TAG, "SUSTAINED -> IDLE (dropout)");
            _reset_to_idle();
            break;
        }

        _boost_track(episode, now);

        // Detect peaks for rhythmic analysis
        relax_gate_track(&det.relax_lowest, pressure_above_baseline);
        uint16_t peak_amplitude = 0;
        bool peak = _detect_peak(&peak_amplitude);
        if (peak && episode) {
            det.last_contraction_ms = now;
            det.rise_seen = false;
        }
        if (peak && !_relax_skip()) {
            _record_peak(now, peak_amplitude);
            ESP_LOGD(TAG, "Peak #%d detected (amplitude=%d)", det.peak_count, peak_amplitude);

            // Check for rhythmic pattern
            if (mode != OD_MODE_SUSTAINED) {
                if (_check_rhythmic(3)) {
                    det.state = OD_STATE_RHYTHMIC;
                    ESP_LOGD(TAG, "SUSTAINED -> RHYTHMIC");
                    break;
                }
            }
        }

        // Sustained-only fallback (AUTO or SUSTAINED mode; series mode reports only a series)
        if (mode != OD_MODE_RHYTHMIC && mode != OD_MODE_SERIES) {
            unsigned long sustained_ms = _held_ms(episode, now);
            if (sustained_ms >= (unsigned long)Config.od_sustained_fallback_ms) {
                // Check arousal gate is still met
                if (arousal_gate_met) {
                    det.state = OD_STATE_DETECTED;
                    det.last_was_rhythmic = false;
                    det.detected_at_ms = now;
                    ESP_LOGI(
                        TAG, "SUSTAINED -> DETECTED (sustained fallback, %lu ms)", sustained_ms
                    );
                    _detected("sustained", arousal);
                }
            }
        }

        // Clench arousal boost: applied by the caller (orgasm_control), which asks
        // orgasm_detection_boost_active() each tick.
        break;
    }

    case OD_STATE_RHYTHMIC: {
        _boost_track(episode, now);

        // Continue detecting peaks
        relax_gate_track(&det.relax_lowest, pressure_above_baseline);
        if (episode && _rise_started(pressure)) det.last_contraction_ms = now;
        uint16_t peak_amplitude = 0;
        bool peak = _detect_peak(&peak_amplitude);
        if (peak && episode) {
            det.last_contraction_ms = now;
            det.rise_seen = false;
        }
        if (peak && !_relax_skip()) {
            _record_peak(now, peak_amplitude);
            ESP_LOGD(TAG, "Rhythmic peak #%d (amplitude=%d)", det.peak_count, peak_amplitude);
        }

        // Check if we've lost rhythmic pattern
        if (det.peak_count > 0) {
            int last_peak_idx = (det.peak_write_idx - 1 + PEAK_RING_SIZE) % PEAK_RING_SIZE;
            unsigned long since_last_peak = now - det.peaks[last_peak_idx].timestamp_ms;

            if (since_last_peak > (unsigned long)Config.od_rhythmic_timeout_ms) {
                // Lost rhythmic pattern — fall back to SUSTAINED, not IDLE
                det.state = OD_STATE_SUSTAINED;
                // Episode tracking: the fallback's held time starts here.
                if (episode) det.held_start_ms = now;
                ESP_LOGD(TAG, "RHYTHMIC -> SUSTAINED (timeout %lu ms)", since_last_peak);
                break;
            }
        }

        // Check for confirmed rhythmic orgasm (series mode reports only a series)
        if (mode != OD_MODE_SERIES && det.peak_count >= (uint8_t)Config.od_rhythmic_min_peaks) {
            if (_check_rhythmic(Config.od_rhythmic_min_peaks)) {
                // Halved arousal gate for rhythmic detection — we're more confident
                bool rhythmic_gate_met = true;
                if (Config.od_arousal_gate_percent > 0) {
                    int gate_level =
                        (orgasm_control_get_detector_gate_base() * Config.od_arousal_gate_percent) /
                        200;
                    rhythmic_gate_met = (arousal >= (uint16_t)gate_level);
                }

                if (rhythmic_gate_met) {
                    det.state = OD_STATE_DETECTED;
                    det.last_was_rhythmic = true;
                    det.detected_at_ms = now;
                    ESP_LOGI(
                        TAG,
                        "RHYTHMIC -> DETECTED (%d peaks, last_interval=%d ms)",
                        det.peak_count,
                        det.last_interval_ms
                    );
                    _detected("rhythm", arousal);
                }
            }
        }
        break;
    }

    case OD_STATE_DETECTED: {
        // Wait for pressure to return to baseline range for recovery_ms

        if (near_baseline) {
            if ((now - det.detected_at_ms) >= (unsigned long)Config.od_recovery_ms) {
                ESP_LOGD(TAG, "DETECTED -> IDLE (recovered)");
                _reset_to_idle();
            }
        } else {
            // Pressure still elevated — reset recovery timer
            det.detected_at_ms = now;
        }
        break;
    }

    default: _reset_to_idle(); break;
    }
}

orgasm_detect_state_t orgasm_detection_get_state(void) {
    return det.state;
}

bool orgasm_detection_boost_active(void) {
    if (det.state != OD_STATE_SUSTAINED && det.state != OD_STATE_RHYTHMIC) return false;
    // Only where the sustained fallback does not end the state by itself (_boost_track()).
    if (Config.od_mode != OD_MODE_RHYTHMIC && Config.od_mode != OD_MODE_SERIES) return true;
    return !det.boost_over;
}

const char* orgasm_detection_get_state_str(void) {
    switch (det.state) {
    case OD_STATE_IDLE: return "IDLE";
    case OD_STATE_SUSTAINED: return "SUSTAINED";
    case OD_STATE_RHYTHMIC: return "RHYTHMIC";
    case OD_STATE_DETECTED: return "DETECTED";
    default: return "UNKNOWN";
    }
}

uint8_t orgasm_detection_get_peak_count(void) {
    return det.peak_count;
}

long orgasm_detection_get_sustained_ms(void) {
    if (det.state == OD_STATE_IDLE || det.sustained_start_ms == 0) return 0;
    return (long)(_now_ms() - det.sustained_start_ms);
}

long orgasm_detection_get_baseline(void) {
    return (long)det.baseline;
}

uint16_t orgasm_detection_get_last_interval_ms(void) {
    return det.last_interval_ms;
}

const char* orgasm_detection_get_last_source(void) {
    return det.last_source != NULL ? det.last_source : "";
}

const char* orgasm_detection_get_report_source(void) {
    return report_source;
}

bool orgasm_detection_last_was_rhythmic(void) {
    return det.last_was_rhythmic;
}
