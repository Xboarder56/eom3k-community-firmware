/*
 * Replay host: runs the firmware's control code over an SD-card recording, on a computer.
 *
 * Nothing of the control algorithm is written here. src/orgasm_control.c, orgasm_detection.c,
 * the vibration modes, the limit arithmetic, the settings list (src/config.c) and the recording
 * format (src/util/recording_csv.c) are the firmware's own files, compiled as they are. This file
 * is what they get from the device: the clock, the pressure reading, the motor output and the
 * event sink. It is driven by replay.py, which checks the files a user gives it; run that, not
 * this.
 *
 *   replay-host info                       what this build knows: columns, event names, settings
 *   replay-host replay [--opt=..] [key=value ..]   recording rows on stdin, replayed rows on stdout
 *   replay-host record [--opt=..] [key=value ..]   a pressure trace in, a recording out (test data)
 */
#include "config.h"
#include "data_logger.h"
#include "esp_timer.h"
#include "orgasm_control.h"
#include "orgasm_detection.h"
#include "replay.h"
#include "system/event_manager.h"
#include "system/motor_output.h"
#include "ui/control_lock.h"
#include "update_mode.h"
#include "util/arousal_limit.h"
#include "util/pressure_fault.h"
#include "util/recording_csv.h"
#include "util/recording_settings.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- what the control code gets from the device ----

const char* EVT_ALL = "*";
EVENTS(EVENT_DEFINE);

static int64_t now_us;        // the device clock
static uint16_t pressure_in;  // the reading the next control step takes
static uint8_t motor_out;     // the motor, as the control code last wrote it
static uint32_t step_markers; // REC_MARK_* of the events of the step under way
static int last_mode = -1;    // for the mode markers, as in src/data_logger.c
static long steps;            // control steps run

int64_t esp_timer_get_time(void) {
    return now_us;
}
uint16_t eom_hal_get_pressure_reading(void) {
    return pressure_in;
}
void eom_hal_set_motor_speed(uint8_t speed) {
    motor_out = speed;
}
// The timer of a plugin's pulses (system/motor_output.c): a replay has no plugins, so none is made.
esp_err_t esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* out_handle) {
    return ESP_FAIL;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t timeout_us) {
    return ESP_FAIL;
}
esp_err_t esp_timer_stop(esp_timer_handle_t timer) {
    return ESP_FAIL;
}
esp_err_t esp_timer_delete(esp_timer_handle_t timer) {
    return ESP_FAIL;
}
void eom_hal_set_encoder_rgb(uint8_t r, uint8_t g, uint8_t b) {}
// The knob light (ui/knob_light.c, 2.1.1-dev.17): the control code sets it through this.
void knob_light_set(uint8_t r, uint8_t g, uint8_t b) {}
void ui_redraw_all(void) {}
bool update_mode_active(void) {
    return false;
}
bool control_lock_is_locked(void) {
    return false;
}
void config_enqueue_save(long save_at_ms) {}
void data_logger_start_recording(void) {}
void data_logger_stop_recording(void) {}
bool data_logger_is_recording(void) {
    return false;
}

static uint32_t mode_marker(int mode) {
    switch (mode) {
    case OC_MANUAL_CONTROL: return REC_MARK_MODE_MANUAL;
    case OC_AUTOMAITC_CONTROL: return REC_MARK_MODE_AUTO;
    case OC_PLUGIN_CONTROL: return REC_MARK_MODE_PLUGIN;
    default: return 0;
    }
}

void accessory_driver_alive(uint8_t speed, uint32_t now_ms) {}
void accessory_driver_release(void) {}

// The events a recording marks, as src/data_logger.c maps them.
void event_manager_dispatch(const char* event, EVENT_HANDLER_ARG_TYPE ptr, int arg) {
    if (event == EVT_EDGE_START) {
        step_markers |= REC_MARK_EDGE;
    } else if (event == EVT_ORGASM_START) {
        step_markers |= REC_MARK_ORGASM;
        const char* source = orgasm_detection_get_report_source();
        if (source != NULL && !strcmp(source, "series")) step_markers |= REC_MARK_SERIES;
    } else if (event == EVT_ORGASM_DENIAL) {
        step_markers |= REC_MARK_DENIAL;
    } else if (event == EVT_ORGASM_PERMIT) {
        step_markers |= REC_MARK_PERMIT;
    } else if (event == EVT_MODE_SET) {
        if (arg != last_mode) step_markers |= mode_marker(arg);
        last_mode = arg;
    }
}

// The reading a row's control step took: the HAL's fault value for a row marked sensor_fault (its
// pressure columns hold the last good reading, which the device did not use), else its pressure.
static uint16_t row_reading(uint32_t markers, int pressure) {
    return (markers & REC_MARK_SENSOR_FAULT) ? EOM_HAL_PRESSURE_FAULT : (uint16_t)pressure;
}

static void (*on_step_begins)(void);
static void (*on_step)(unsigned long tick_ms);

// Called by the control code at the start of every control step, before it reads a setting.
void data_logger_step_begins(void) {
    if (on_step_begins) on_step_begins();
}

// Called by the control code at the end of every control step.
void data_logger_tick(unsigned long tick_ms) {
    steps++;
    if (on_step) on_step(tick_ms);
}

// The random part of a cooldown. A replay gives the value (see run_replay); a recording made
// here draws it.
static long jitter_fixed_ms = -1;
static uint32_t rng_state = 2463534242u;
static bool rng_on;

static uint32_t rng_next(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

long replay_random(void) {
    if (rng_on) return (long)(rng_next() & 0x7fffffff);
    if (jitter_fixed_ms >= 0) return jitter_fixed_ms;
    return Config.cooldown_random_ms / 2;
}

// Surge's random times: a sequence of its own, so that the cooldowns above do not depend on
// whether Surge is selected, and the same in every replay of a recording.
static uint32_t wave_rng_state = 88172645u;

long replay_wave_random(void) {
    wave_rng_state ^= wave_rng_state << 13;
    wave_rng_state ^= wave_rng_state >> 17;
    wave_rng_state ^= wave_rng_state << 5;
    return (long)(wave_rng_state & 0x7fffffff);
}

static void die(const char* format, ...) {
    va_list args;
    va_start(args, format);
    fprintf(stderr, "replay-host: ");
    vfprintf(stderr, format, args);
    fprintf(stderr, "\n");
    va_end(args);
    exit(2);
}

static size_t row_count; // of the recording read

// ---- event names, taken from the firmware's own writer ----

#define MARKER_BITS 32
static char marker_names[MARKER_BITS][24];

static void load_marker_names(void) {
    for (int bit = 0; bit < MARKER_BITS; bit++) {
        char* text = NULL;
        size_t size = 0;
        FILE* mem = open_memstream(&text, &size);
        if (!mem) die("out of memory");
        recording_sample_t sample = { .detect_mode = 'S', .markers = 1u << bit };
        recording_csv_write_row(mem, &sample);
        fclose(mem);
        char* name = strrchr(text, ',');
        name = name ? name + 1 : text;
        name[strcspn(name, "\r\n")] = '\0';
        snprintf(marker_names[bit], sizeof(marker_names[bit]), "%s", name);
        free(text);
    }
}

// Events this build does not know (a recording from a newer firmware): left out, counted, and
// reported once at the end of reading (replay.py also leaves them out and says so in its notes).
static long unknown_events;
static long unknown_first_row;
static char unknown_first[24];

// The settings changed during the recording: "set:<key>=<value>" on the row a change counts from.
// (replay.py takes the values at the start out of the rows and gives them as key=value.)
typedef struct {
    size_t row;
    char* key;
    char* value;
} recorded_change_t;

static recorded_change_t* recorded_changes;
static size_t recorded_change_count;

static bool split_pair(char* text, char** key, char** value);

static void add_recorded_change(const char* pair, size_t row) {
    static size_t capacity;
    if (recorded_change_count == capacity) {
        capacity = capacity ? capacity * 2 : 64;
        recorded_changes = realloc(recorded_changes, capacity * sizeof(recorded_change_t));
    }
    size_t size = strlen(pair) + 1;
    char* copy = malloc(size);
    if (!recorded_changes || !copy) die("out of memory");
    memcpy(copy, pair, size);
    recorded_change_t* change = &recorded_changes[recorded_change_count];
    change->row = row;
    if (!split_pair(copy, &change->key, &change->value)) die("bad setting \"%s\"", pair);
    recorded_change_count++;
}

#define SETTING_PREFIX "set:"

static uint32_t parse_markers(char* text, long line) {
    uint32_t markers = 0;
    for (char* token = strtok(text, "|"); token; token = strtok(NULL, "|")) {
        if (!strncmp(token, SETTING_PREFIX, strlen(SETTING_PREFIX))) {
            add_recorded_change(token + strlen(SETTING_PREFIX), row_count - 1);
            continue;
        }
        int bit = 0;
        while (bit < MARKER_BITS && strcmp(marker_names[bit], token)) bit++;
        if (bit == MARKER_BITS) {
            if (unknown_events++ == 0) {
                unknown_first_row = line;
                snprintf(unknown_first, sizeof(unknown_first), "%s", token);
            }
            continue;
        }
        markers |= 1u << bit;
    }
    return markers;
}

static void print_markers(FILE* out, uint32_t markers) {
    const char* sep = "";
    for (int bit = 0; bit < MARKER_BITS; bit++) {
        if (!(markers & (1u << bit)) || !marker_names[bit][0]) continue;
        fprintf(out, "%s%s", sep, marker_names[bit]);
        sep = "|";
    }
}

// ---- settings ----

static void set_config(const char* key, const char* value) {
    const char* error = replay_config_set(key, value);
    if (error) die("setting %s=%s: %s", key, value, error);
}

// "key=value" (a setting) into its two parts. The text is changed.
static bool split_pair(char* text, char** key, char** value) {
    char* eq = strchr(text, '=');
    if (!eq) return false;
    *eq = '\0';
    *key = text;
    *value = eq + 1;
    return true;
}

static int cmd_info(void) {
    char header[256];
    snprintf(header, sizeof(header), "%s", RECORDING_CSV_HEADER);
    header[strcspn(header, "\r\n")] = '\0';
    printf("header %s\n", header);
    for (int bit = 0; bit < MARKER_BITS; bit++) {
        if (marker_names[bit][0]) printf("marker %d %s\n", bit, marker_names[bit]);
    }
    printf("enum od_mode auto %d\n", OD_MODE_AUTO);
    printf("enum od_mode rhythmic %d\n", OD_MODE_RHYTHMIC);
    printf("enum od_mode sustained %d\n", OD_MODE_SUSTAINED);
    printf("enum od_mode series %d\n", OD_MODE_SERIES);
    printf("enum vibration_mode ramp_stop %d\n", RampStop);
    printf("enum vibration_mode depletion %d\n", Depletion);
    printf("enum vibration_mode enhancement %d\n", Enhancement);
    printf("enum vibration_mode pattern %d\n", Pattern);
    printf("enum vibration_mode tide %d\n", Tide);
    printf("enum vibration_mode staircase %d\n", Staircase);
    printf("enum vibration_mode heartbeat %d\n", Heartbeat);
    printf("enum vibration_mode surge %d\n", Surge);
    printf("state %d idle\n", OD_STATE_IDLE);
    printf("state %d sustained\n", OD_STATE_SUSTAINED);
    printf("state %d rhythmic\n", OD_STATE_RHYTHMIC);
    printf("state %d detected\n", OD_STATE_DETECTED);
    for (size_t i = 0; recording_settings_key(i); i++) printf("recorded %s\n", recording_settings_key(i));
    replay_config_defaults();
    replay_config_list(stdout);
    return 0;
}

// ---- replay ----

typedef struct {
    long ms;
    int pressure, avg, arousal, motor, threshold, state, peak_count, last_interval;
    long baseline, sustained_ms;
    char mode_used;
    uint32_t markers;
} row_t;

static row_t* rows;

static void read_rows(FILE* in) {
    size_t capacity = 1 << 15;
    rows = malloc(capacity * sizeof(row_t));
    char line[2048];
    long number = 0;
    while (fgets(line, sizeof(line), in)) {
        number++;
        line[strcspn(line, "\r\n")] = '\0';
        if (number == 1 || !line[0]) continue; // the header
        char* field[13];
        int count = 0;
        char* rest = line;
        while (count < 13 && rest) {
            field[count++] = rest;
            rest = strchr(rest, ',');
            if (rest) *rest++ = '\0';
        }
        if (count != 13 || rest) die("row %ld: expected 13 columns", number);
        if (row_count == capacity) {
            capacity *= 2;
            rows = realloc(rows, capacity * sizeof(row_t));
        }
        if (!rows) die("out of memory");
        row_t* row = &rows[row_count++];
        row->ms = atol(field[0]);
        row->pressure = atoi(field[1]);
        row->avg = atoi(field[2]);
        row->arousal = atoi(field[3]);
        row->motor = atoi(field[4]);
        row->threshold = atoi(field[5]);
        row->state = atoi(field[6]);
        row->mode_used = field[7][0];
        row->baseline = atol(field[8]);
        row->sustained_ms = atol(field[9]);
        row->peak_count = atoi(field[10]);
        row->last_interval = atoi(field[11]);
        row->markers = parse_markers(field[12], number);
    }
    if (row_count < 2) die("the recording has fewer than two rows");
    if (unknown_events) {
        fprintf(stderr,
                "replay-host: warning: %ld unknown event(s) left out, the first \"%s\" on row %ld "
                "(a recording from a newer firmware?)\n",
                unknown_events, unknown_first, unknown_first_row);
    }
}

#define MODE_MARKERS (REC_MARK_MODE_MANUAL | REC_MARK_MODE_AUTO | REC_MARK_MODE_PLUGIN)
#define EVENT_MARKERS \
    (REC_MARK_EDGE | REC_MARK_ORGASM | REC_MARK_DENIAL | REC_MARK_PERMIT | REC_MARK_SERIES)
// A cooldown that follows the recording waits until the recording's motor restarts.
#define JITTER_HOLD_MS 86400000UL

static int marker_mode(uint32_t markers) {
    if (markers & REC_MARK_MODE_AUTO) return OC_AUTOMAITC_CONTROL;
    if (markers & REC_MARK_MODE_PLUGIN) return OC_PLUGIN_CONTROL;
    if (markers & REC_MARK_MODE_MANUAL) return OC_MANUAL_CONTROL;
    return -1;
}

static void enter_mode(int mode, const row_t* row) {
    if (mode == OC_MANUAL_CONTROL) replay_set_motor(row->motor); // the user's speed
    orgasm_control_set_output_mode((orgasm_output_mode_t)mode);
}

// The row at which the recording's motor came back on after the stop at `from`: where a cooldown
// that follows the recording ends. With motor_min_speed 0 the motor reads 0 for the first steps
// of the ramp, so the restart is that many rows before the first reading above 0.
static size_t recorded_restart_row(size_t from) {
    size_t at = from + 1;
    while (at < row_count && rows[at].motor == 0 && !(rows[at].markers & MODE_MARKERS)) at++;
    if (at >= row_count || rows[at].motor == 0) return row_count;
    if (Config.motor_min_speed == 0 && Config.motor_max_speed > 0 && Config.motor_ramp_time_s > 0) {
        double per_step = (double)Config.motor_max_speed /
                          ((double)Config.motor_ramp_time_s * OC_LEGACY_TICKS_PER_SETTING_SECOND);
        size_t back = per_step > 0 ? (size_t)(1.0 / per_step) : 0;
        at = at > from + 1 + back ? at - back : from + 1;
    }
    return at;
}

// --follow-limit: the limit in use at a step is the recorded one. A recording cannot tell a
// changed Arousal Limit from a plugin's session offset; the replay takes it as a changed limit
// (the knob, the menu, a client), so the saved limit becomes the one that gives the recorded
// limit in force. The detector's arousal gates then follow it, as they follow a changed limit on
// the device (they leave out an offset that raises the limit). With Limit Scaling on, a saved
// value may not scale to the recorded limit exactly: the saved value is then rounded up, so the
// few counts left over go into the offset as a lowering one, which the gates count (the gates and
// the limit in use are both exact). Only when Limit Floor holds that back (at or near 100 %) is it
// rounded down instead, with a raising remainder: the limit in use is still exact, the gates are
// a count or two low. Config is set up afresh for every run (replay_config_defaults), so the
// value does not outlive the run.
static void follow_recorded_limit(int recorded) {
    int permille = orgasm_control_get_cal_scale_permille();
    int floor_percent = Config.arousal_limit_floor_percent;
    int saved = arousal_scale_saved_for(recorded, permille, Config.sensitivity_threshold);
    int pick = -1, pick_offset = 0;
    if (saved >= 1 && arousal_scale_apply(saved, permille) == recorded) {
        pick = saved;
    } else {
        // The neighbours of the rounded value: first one just above (a lowering remainder, which
        // the gates count), then one just below (a raising remainder).
        for (int s = saved - 3; s <= saved + 3 && pick < 0; s++) {
            if (s < 1) continue;
            int in_force = arousal_scale_apply(s, permille);
            int offset = recorded - in_force;
            if (offset <= 0 && arousal_limit_effective(in_force, offset, floor_percent) == recorded) {
                pick = s;
                pick_offset = offset;
            }
        }
        for (int s = saved + 3; s >= saved - 3 && pick < 0; s--) {
            if (s < 1) continue;
            int in_force = arousal_scale_apply(s, permille);
            int offset = recorded - in_force;
            if (offset > 0 && arousal_limit_effective(in_force, offset, floor_percent) == recorded) {
                pick = s;
                pick_offset = offset;
            }
        }
    }
    if (pick >= 1) Config.sensitivity_threshold = pick;
    // No saved value fits (a recorded limit under 10): all of it in the offset, as before.
    if (pick < 1) pick_offset = recorded - orgasm_control_get_arousal_threshold_in_force();
    if (pick_offset != orgasm_control_get_threshold_offset()) {
        orgasm_control_set_threshold_offset(NULL, NULL, pick_offset);
    }
}

typedef struct {
    long ms;
    char* key;
    char* value;
} timed_change_t;

static int cmd_replay(int argc, char** argv) {
    const char* card = "-";
    double dev0_ms = 600000;      // the device's clock at the first row: any value well above 0
    bool seed_card = true;        // start from the state the first row shows
    bool follow_jitter = true;    // cooldowns that the recording also has end where it ended them
    bool follow_limit = false;    // the limit of every step is the recording's
    int force_mode = -1;
    int pre_steps = -1;           // automatic mode began this many steps before the first row
    int seed_state = -1;
    double seed_baseline = -1, seed_arousal = -1;
    long seed_sustained_ms = -1, seed_near_ago_ms = 0;
    timed_change_t changes[64];
    int change_count = 0, change_next = 0;
    size_t recorded_next = 0;
    const char* keep[128]; // settings that stay as given, whatever the recording changed them to
    int keep_count = 0;

    replay_config_defaults();
    for (int i = 0; i < argc; i++) {
        char* key;
        char* value;
        if (!split_pair(argv[i], &key, &value)) die("bad argument %s", argv[i]);
        if (strncmp(key, "--", 2)) {
            set_config(key, value);
        } else if (!strcmp(key, "--card")) {
            card = value;
        } else if (!strcmp(key, "--dev0-ms")) {
            dev0_ms = atof(value);
        } else if (!strcmp(key, "--seed")) {
            seed_card = strcmp(value, "none") != 0;
        } else if (!strcmp(key, "--jitter")) {
            follow_jitter = !strcmp(value, "card");
            if (!follow_jitter) jitter_fixed_ms = atol(value);
        } else if (!strcmp(key, "--jitter-other")) {
            // With --jitter=card: the random part of the cooldowns the recording does not have.
            jitter_fixed_ms = atol(value);
        } else if (!strcmp(key, "--follow-limit")) {
            follow_limit = atoi(value) != 0;
        } else if (!strcmp(key, "--force-mode")) {
            force_mode = !strcmp(value, "auto") ? OC_AUTOMAITC_CONTROL : OC_MANUAL_CONTROL;
        } else if (!strcmp(key, "--pre-steps")) {
            pre_steps = atoi(value);
        } else if (!strcmp(key, "--seed-state")) {
            seed_state = atoi(value);
        } else if (!strcmp(key, "--seed-baseline")) {
            seed_baseline = atof(value);
        } else if (!strcmp(key, "--seed-arousal")) {
            seed_arousal = atof(value);
        } else if (!strcmp(key, "--seed-sustained-ms")) {
            seed_sustained_ms = atol(value);
        } else if (!strcmp(key, "--seed-near-ago-ms")) {
            seed_near_ago_ms = atol(value);
        } else if (!strcmp(key, "--keep")) {
            if (keep_count == 128) die("too many --keep");
            keep[keep_count++] = value;
        } else if (!strcmp(key, "--at")) {
            // --at=<ms>:<key>=<value>: a setting that was changed during the recording.
            if (change_count == 64) die("too many --at changes");
            char* colon = strchr(value, ':');
            timed_change_t* change = &changes[change_count++];
            if (!colon || !split_pair(colon + 1, &change->key, &change->value))
                die("bad --at, expected <ms>:<key>=<value>");
            change->ms = atol(value);
        } else {
            die("unknown option %s", key);
        }
    }

    FILE* in = strcmp(card, "-") ? fopen(card, "r") : stdin;
    if (!in) die("cannot open %s", card);
    read_rows(in);
    if (in != stdin) fclose(in);

    const row_t* first = &rows[0];
    long first_dt_ms = rows[1].ms - rows[0].ms;
    if (first_dt_ms < 10) first_dt_ms = 10;
    if (first_dt_ms > 100) first_dt_ms = 100;
    int mode = force_mode >= 0 ? force_mode : marker_mode(first->markers);
    if (mode < 0) die("the first row does not name the mode");
    if (pre_steps < 0) pre_steps = mode == OC_AUTOMAITC_CONTROL ? 1 : 0;

    int64_t row0_us = (int64_t)((dev0_ms + (double)first->ms) * 1000.0);
    now_us = row0_us - (int64_t)pre_steps * first_dt_ms * 1000;
    orgasm_control_init();
    replay_set_last_step_us(now_us - first_dt_ms * 1000);

    // The detector as the first row shows it. What a row does not show (the peaks so far, how
    // long the pressure has been away from rest) is unknown until the recording shows the
    // detector at rest: from that row on ("#sync") the replay has its whole state.
    bool synced = false;
    if (seed_card) {
        unsigned long now_ms = (unsigned long)(now_us / 1000);
        int state = seed_state >= 0 ? seed_state : first->state;
        double baseline = seed_baseline >= 0 ? seed_baseline : (double)first->baseline + 0.5;
        if (first->baseline < 0 && seed_baseline < 0) baseline = first->pressure;
        long sustained = seed_sustained_ms >= 0 ? seed_sustained_ms : first->sustained_ms;
        replay_detection_seed(
            state, baseline, state != OD_STATE_IDLE ? now_ms - (unsigned long)sustained : 0,
            now_ms - (unsigned long)seed_near_ago_ms, first->mode_used == 'R',
            (uint16_t)first->pressure, now_ms
        );
        synced = state == OD_STATE_IDLE || seed_state >= 0;
        if (synced) printf("#sync 0\n");
    } else {
        synced = true;
        printf("#sync 0\n");
    }

    // The mode at the first row, entered `pre_steps` steps before it (an automatic recording
    // opens one step after the change to automatic).
    if (mode != OC_MANUAL_CONTROL) {
        enter_mode(mode, first);
    } else {
        replay_set_motor(first->motor);
        last_mode = OC_MANUAL_CONTROL;
    }
    if (seed_card) replay_set_arousal(seed_arousal >= 0 ? seed_arousal : first->arousal);
    for (int k = 0; k < pre_steps; k++) {
        pressure_in = (uint16_t)first->pressure; // seeding: never the fault value
        replay_force_due();
        orgasm_control_tick();
        now_us += first_dt_ms * 1000;
    }
    step_markers = 0;

    bool following = false;       // the cooldown under way ends where the recording's did
    bool cooldown_seeded = false; // ... and it began before the first row
    size_t restart_row = 0;
    // The mode was changed to manual in a cooldown that followed the recording.
    bool paused_following = false;
    int64_t previous_us = now_us;

    printf("%s", RECORDING_CSV_HEADER);
    for (size_t i = 0; i < row_count; i++) {
        const row_t* row = &rows[i];
        now_us = (int64_t)((dev0_ms + (double)row->ms) * 1000.0);
        unsigned long now_ms = (unsigned long)(now_us / 1000);

        for (; recorded_next < recorded_change_count && recorded_changes[recorded_next].row <= i;
             recorded_next++) {
            const recorded_change_t* change = &recorded_changes[recorded_next];
            int k = 0;
            while (k < keep_count && strcmp(keep[k], change->key)) k++;
            if (k == keep_count) set_config(change->key, change->value);
        }
        while (change_next < change_count && row->ms >= changes[change_next].ms) {
            set_config(changes[change_next].key, changes[change_next].value);
            change_next++;
        }
        int row_mode = marker_mode(row->markers);
        if (i > 0 && force_mode < 0 && row_mode >= 0 && row_mode != mode) {
            bool pause = replay_ctl_state() == REPLAY_CTL_COOLDOWN;
            if (row_mode != OC_AUTOMAITC_CONTROL) {
                paused_following = row_mode == OC_MANUAL_CONTROL && pause && following;
                following = false;
            } else if (paused_following && pause) {
                // Back in automatic mode: the rest of that pause also ends where the recording's
                // did. At once if its motor came on with the change of mode: the pause was over,
                // or the firmware is one that dropped the rest of it (1.3.0 to 2.1.2).
                size_t restart = row->motor > 0 ? i : recorded_restart_row(i);
                following = restart > i + 1;
                restart_row = restart;
                if (!following) replay_end_cooldown();
            }
            mode = row_mode;
            enter_mode(mode, row);
        }
        if (mode == OC_MANUAL_CONTROL) replay_set_motor(row->motor);
        if (mode == OC_PLUGIN_CONTROL) replay_set_motor_speed(row->motor); // the plugin's speed
        if (follow_limit) follow_recorded_limit(row->threshold);
        bool cooling = mode == OC_AUTOMAITC_CONTROL && replay_ctl_state() == REPLAY_CTL_COOLDOWN;
        if (cooling && following) {
            replay_set_cooldown_jitter(i >= restart_row ? 0 : JITTER_HOLD_MS);
        }
        unsigned long cooldown_start = replay_cooldown_start_ms();

        pressure_in = row_reading(row->markers, row->pressure);
        long before = steps;
        step_markers = 0;
        replay_force_due();
        orgasm_control_tick();
        if (steps == before) die("row %zu: the control step did not run", i + 2);
        uint32_t events = step_markers & EVENT_MARKERS;
        int motor = mode == OC_MANUAL_CONTROL ? row->motor : motor_out;

        if (cooling && following && i == restart_row && !cooldown_seeded) {
            // The recording's motor restarts at this row. The random part this cooldown must
            // have had on the device for that: above `low`, at most `high` (below 0: the
            // cooldown was shorter than cooldown_delay_ms allows). Not for a cooldown that was
            // under way at the first row: when it began is not known.
            long delay = Config.cooldown_delay_ms;
            long high = (long)(now_ms - cooldown_start) - delay;
            long low = (long)((unsigned long)(previous_us / 1000) - cooldown_start) - delay;
            printf("#jitter %zu %ld %ld %ld\n", i, row->ms, low, high);
        }
        if (cooling && replay_ctl_state() != REPLAY_CTL_COOLDOWN) {
            following = false;
            cooldown_seeded = false;
        }
        if (events & REC_MARK_DENIAL) {
            cooldown_seeded = false;
            // "The recording stopped here too": its denial event, or (a recording in an older
            // format has no events) its motor going from on to off at this row.
            bool recorded = (row->markers & REC_MARK_DENIAL) ||
                            (i > 0 && row->motor == 0 && rows[i - 1].motor > 0);
            following = follow_jitter && recorded;
            if (following) restart_row = recorded_restart_row(i);
        }

        if (i == 0 && seed_card) {
            // After the first step: what the first row shows of the device's state.
            if (seed_arousal < 0) replay_set_arousal(first->arousal);
            if (seed_baseline < 0 && first->baseline >= 0) {
                replay_detection_set_baseline((double)first->baseline + 0.5);
            }
            replay_fill_average((uint16_t)first->avg);
            if (mode == OC_AUTOMAITC_CONTROL && force_mode < 0) {
                if (first->motor == 0 && Config.motor_min_speed > 0) {
                    // Stopped at the first row: in a cooldown, which ends where the recording's
                    // motor restarts.
                    replay_seed_cooldown(now_ms);
                    following = follow_jitter;
                    cooldown_seeded = true;
                    restart_row = recorded_restart_row(0);
                    motor = 0;
                } else if (first->motor > motor + 1) {
                    // Further up the ramp than a session that has just begun.
                    replay_seed_running();
                    replay_set_motor_speed(first->motor + 0.5);
                    motor = first->motor;
                }
            }
        }
        if (!synced && row->state == OD_STATE_IDLE) {
            replay_detection_rest((double)row->baseline + 0.5, now_ms);
            synced = true;
            printf("#sync %zu\n", i);
        }

        printf(
            "%ld,%u,%u,%u,%d,%d,%d,%c,%ld,%ld,%u,%u,", row->ms,
            (unsigned)orgasm_control_get_last_pressure(),
            (unsigned)orgasm_control_get_average_pressure(), (unsigned)orgasm_control_get_arousal(),
            motor, orgasm_control_get_effective_threshold(), (int)orgasm_detection_get_state(),
            orgasm_detection_last_was_rhythmic() ? 'R' : 'S', orgasm_detection_get_baseline(),
            orgasm_detection_get_sustained_ms(), (unsigned)orgasm_detection_get_peak_count(),
            (unsigned)orgasm_detection_get_last_interval_ms()
        );
        print_markers(stdout, events);
        printf(",%d,%u\n", mode == OC_AUTOMAITC_CONTROL ? replay_ctl_state() : -1, replay_trough());
        previous_us = now_us;
    }
    return 0;
}

// ---- record: a recording of a pressure trace, for the tool's own tests ----
//
// Plays the part of the device's main loop over a trace of one pressure value per millisecond:
// control steps about 28.8 ms apart at microsecond times, now and then a stall as an SD-card save
// gives, the random part of each cooldown drawn here, and rows written by the firmware's own
// recording_csv_write_row(). What a replay of the file does not know, it must work out, as with a
// real recording. The pressure does not react to the motor. The settings are in it as the device
// writes them (util/recording_settings.h), but no recording_start: the file is the same for every
// version of the firmware that records the same.

static struct {
    FILE* file;
    bool open;
    unsigned long start_ms;
    uint32_t pending;
    uint32_t rows;
    recording_settings_t settings;
    recording_settings_store_t settings_store;
} recording;

static void record_step_begins(void) {
    if (recording.open) recording_settings_step(&recording.settings, &Config, recording.rows);
}

static void record_step(unsigned long tick_ms) {
    if (!recording.open) return;
    recording_sample_t sample = {
        .avg_pressure = orgasm_control_get_average_pressure(),
        .arousal = orgasm_control_get_arousal(),
        .motor_speed = motor_output_speed(),
        .sensitivity_threshold = orgasm_control_get_effective_threshold(),
        .detect_state = orgasm_detection_get_state(),
        .detect_mode = orgasm_detection_last_was_rhythmic() ? 'R' : 'S',
        .baseline = orgasm_detection_get_baseline(),
        .sustained_ms = orgasm_detection_get_sustained_ms(),
        .peak_count = orgasm_detection_get_peak_count(),
        .last_interval_ms = orgasm_detection_get_last_interval_ms(),
    };
    sample.elapsed_ms = recording_csv_elapsed_ms(&recording.start_ms, tick_ms);
    sample.pressure = orgasm_control_get_last_pressure();
    sample.markers = recording.pending | step_markers;
    // As src/data_logger.c marks it: the step's reading was the HAL's fault value.
    if (orgasm_control_sample_faulted()) sample.markers |= REC_MARK_SENSOR_FAULT;
    recording.pending = 0;
    char names[REC_NAMES_MAX + 1] = "";
    recording_settings_names(&recording.settings, recording.rows++, names, 0, sizeof(names));
    recording_csv_write_row_with(recording.file, &sample, names);
}

typedef struct {
    long ms;
    char* what;
} action_t;

static int cmd_record(int argc, char** argv) {
    const char* trace_path = NULL;
    const char* out_path = NULL;
    action_t actions[128];
    int action_count = 0, action_next = 0;
    bool stalls = true;

    replay_config_defaults();
    rng_on = true;
    for (int i = 0; i < argc; i++) {
        char* key;
        char* value;
        if (!split_pair(argv[i], &key, &value)) die("bad argument %s", argv[i]);
        if (strncmp(key, "--", 2)) {
            set_config(key, value);
        } else if (!strcmp(key, "--trace")) {
            trace_path = value;
        } else if (!strcmp(key, "--out")) {
            out_path = value;
        } else if (!strcmp(key, "--seed")) {
            rng_state = (uint32_t)strtoul(value, NULL, 0) | 1u;
        } else if (!strcmp(key, "--stalls")) {
            stalls = atoi(value) != 0;
        } else if (!strcmp(key, "--do")) {
            // --do=<ms>:<action>, in time order: auto, manual, plugin,
            // plugin-auto, client-stop, record, stop, mark,
            // motor:<speed>, set:<key>:<value>
            if (action_count == 128) die("too many actions");
            char* colon = strchr(value, ':');
            if (!colon) die("bad --do, expected <ms>:<action>");
            actions[action_count].ms = atol(value);
            actions[action_count++].what = colon + 1;
        } else {
            die("unknown option %s", key);
        }
    }
    if (!trace_path || !out_path) die("record needs --trace and --out");

    FILE* in = fopen(trace_path, "r");
    if (!in) die("cannot open %s", trace_path);
    size_t capacity = 1 << 18, length = 0;
    uint16_t* trace = malloc(capacity * sizeof(uint16_t));
    char number[32];
    while (fgets(number, sizeof(number), in)) { // one value a line; "fault": no reading
        int value = atoi(number);
        if (length == capacity) trace = realloc(trace, (capacity *= 2) * sizeof(uint16_t));
        if (!trace) die("out of memory");
        trace[length++] = !strncmp(number, "fault", 5)
                              ? EOM_HAL_PRESSURE_FAULT
                              : (uint16_t)(value < 0 ? 0 : value > 4095 ? 4095 : value);
    }
    fclose(in);
    if (length < 1000) die("the trace is shorter than a second");
    recording.file = fopen(out_path, "w");
    if (!recording.file) die("cannot write %s", out_path);

    const int64_t boot_us = 5000000; // the trace begins five seconds after power-on
    now_us = boot_us;
    on_step_begins = record_step_begins;
    on_step = record_step;
    orgasm_control_init();
    last_mode = OC_MANUAL_CONTROL;
    int64_t next_stall_us = boot_us + 15000000;
    for (;;) {
        // One pass of the main loop: 28.8 ms and a little, like the device.
        now_us += 28500 + (int64_t)(rng_next() % 600);
        if (stalls && now_us >= next_stall_us) {
            now_us += 180000 + (int64_t)(rng_next() % 40000);
            next_stall_us += 15000000;
        }
        long ms = (long)((now_us - boot_us) / 1000);
        if ((size_t)ms >= length) break;
        step_markers = 0;
        while (action_next < action_count && ms >= actions[action_next].ms) {
            char* what = actions[action_next++].what;
            if (!strcmp(what, "auto")) {
                orgasm_control_user_input(STOP_INPUT_SET_MODE, OC_AUTOMAITC_CONTROL);
                orgasm_control_set_output_mode(OC_AUTOMAITC_CONTROL);
            } else if (!strcmp(what, "plugin-auto")) { // a plugin's start_automatic_control
                orgasm_control_start_automatic_control();
            } else if (!strcmp(what, "client-stop")) { // the WebSocket's stop
                orgasm_control_stop();
            } else if (!strcmp(what, "plugin")) {
                orgasm_control_set_output_mode(OC_PLUGIN_CONTROL);
            } else if (!strcmp(what, "manual")) {
                orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
            } else if (!strcmp(what, "record")) {
                // As the device opens a recording: the first row names the mode, and events from
                // before it are dropped.
                fputs(RECORDING_CSV_HEADER, recording.file);
                recording.open = true;
                recording.start_ms = (unsigned long)(now_us / 1000);
                recording.pending = mode_marker(orgasm_control_get_output_mode());
                recording.rows = 0;
                recording_settings_start(
                    &recording.settings, &recording.settings_store, &Config, NULL
                );
                step_markers = 0;
            } else if (!strcmp(what, "stop")) {
                recording.open = false;
            } else if (!strcmp(what, "mark")) {
                recording.pending |= recording_csv_user_mark(1);
            } else if (!strncmp(what, "motor:", 6)) {
                orgasm_control_set_motor_speed((uint8_t)atoi(what + 6));
            } else if (!strncmp(what, "set:", 4)) {
                char* colon = strchr(what + 4, ':');
                if (!colon) die("bad action %s", what);
                *colon = '\0';
                set_config(what + 4, colon + 1);
            } else {
                die("unknown action %s", what);
            }
        }
        pressure_in = trace[ms];
        orgasm_control_tick();
    }
    if (fclose(recording.file) != 0) die("writing %s failed", out_path);
    return 0;
}

int main(int argc, char** argv) {
    load_marker_names();
    if (argc >= 2 && !strcmp(argv[1], "info")) return cmd_info();
    if (argc >= 2 && !strcmp(argv[1], "replay")) return cmd_replay(argc - 2, argv + 2);
    if (argc >= 2 && !strcmp(argv[1], "record")) return cmd_record(argc - 2, argv + 2);
    fprintf(stderr, "usage: replay-host info | replay ... | record ... (run replay.py instead)\n");
    return 2;
}
