#include "assets/config_help.h"
#include "config.h"
#include "esp_log.h"
#include "ui/menu.h"
#include "ui/toast.h"
#include "util/i18n.h"
#include "util/unit_str.h"
#include <stdio.h>

static const char* TAG = "orgasm_settings_menu";

void on_config_save(int value, int final, UI_INPUT_ARG_TYPE arg);

// ---- Detection Mode Select

void on_detect_mode_select(
    const ui_input_select_option_t* option, int final, UI_INPUT_ARG_TYPE arg
) {
    if (final) Config.od_mode = option->ival;
    on_config_save(option->ival, final, arg);
}

static const ui_input_select_option_t detect_modes[] = {
    { .label = "Auto", .ival = OD_MODE_AUTO, .value = NULL },
    { .label = "Rhythmic Only", .ival = OD_MODE_RHYTHMIC, .value = NULL },
    { .label = "Sustained Only", .ival = OD_MODE_SUSTAINED, .value = NULL },
    { .label = "Series (exp.)", .ival = OD_MODE_SERIES, .value = NULL },
};

static const ui_input_select_t DETECT_MODE_INPUT = {
    SelectInputValues(
        "Detection Mode",
        &Config.od_mode,
        &detect_modes,
        sizeof(detect_modes) / sizeof(detect_modes[0]),
        on_detect_mode_select
    ),
    .input.help = OD_MODE_HELP,
};

// ---- Auto Re-zero Select
//
// od_auto_rezero_ms as a choice of times instead of a number of milliseconds. The config file and
// the API accept any time from 30 s up, so the setting can hold a value that is not one of the
// choices (90000, say). Such a value gets a row of its own, "Keep 90 s", which is the row shown
// when the input opens, and saving that row writes nothing. The setting therefore only changes
// when one of the other rows is chosen.
//
// The input works on rezero_choice, not on the setting, so that the UI code never writes the
// value by itself; on_rezero_select() does, and only for a real choice.

#define REZERO_PRESETS 4
#define REZERO_KEEP (-1)

static char rezero_keep_label[24];
static int rezero_choice;

static const ui_input_select_option_t rezero_options[REZERO_PRESETS + 1] = {
    { .label = "Off", .ival = 0, .value = NULL },
    { .label = "1 min", .ival = 60000, .value = NULL },
    { .label = "2 min", .ival = 120000, .value = NULL },
    { .label = "5 min", .ival = 300000, .value = NULL },
    { .label = rezero_keep_label, .ival = REZERO_KEEP, .value = NULL },
};

static void on_rezero_select(
    const ui_input_select_option_t* option, int final, UI_INPUT_ARG_TYPE arg
) {
    if (!final || option->ival == REZERO_KEEP) return;

    int ms = option->ival;
    // The same lower limit as the config check, which runs when the file is loaded or a client
    // sets a value but not for a change made here.
    if (ms != 0 && ms < config_od_auto_rezero_min_ms(&Config)) {
        ms = config_od_auto_rezero_min_ms(&Config);
    }
    Config.od_auto_rezero_ms = ms;
    on_config_save(ms, final, arg);
}

static ui_input_select_t AUTO_REZERO_INPUT = {
    SelectInputValues(
        "Auto Re-zero", &rezero_choice, &rezero_options, REZERO_PRESETS, on_rezero_select
    ),
    .input.help = OD_AUTO_REZERO_MS_HELP,
};

// Bring the rows in line with the setting as it is now. Called each time the input is opened: a
// client can change the setting while this menu is on screen.
static void rezero_refresh(void) {
    int ms = Config.od_auto_rezero_ms;

    AUTO_REZERO_INPUT.option_count = REZERO_PRESETS;
    rezero_choice = ms;
    for (int i = 0; i < REZERO_PRESETS; i++) {
        if (rezero_options[i].ival == ms) return;
    }

    if (ms % 60000 == 0) {
        snprintf(rezero_keep_label, sizeof(rezero_keep_label), "Keep %d min", ms / 60000);
    } else if (ms % 1000 == 0) {
        snprintf(rezero_keep_label, sizeof(rezero_keep_label), "Keep %d s", ms / 1000);
    } else {
        // Tenths of a second, so that the longest label still fits the input (17 characters).
        snprintf(
            rezero_keep_label, sizeof(rezero_keep_label), "Keep %d.%d s", ms / 1000,
            (ms % 1000) / 100
        );
    }
    rezero_choice = REZERO_KEEP;
    AUTO_REZERO_INPUT.option_count = REZERO_PRESETS + 1;
}

static void
on_rezero_open(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    rezero_refresh();
    ui_menu_cb_open_input(m, item, arg);
}

// ---- Toggle Inputs

static const ui_input_toggle_t DETECTION_ARMED_INPUT = {
    ToggleInputValues("Detection Armed", &Config.od_detection_armed, on_config_save),
    .input.help = OD_DETECTION_ARMED_HELP,
};

// ---- Numeric Inputs

static const ui_input_numeric_t SUSTAINED_THRESHOLD_INPUT = {
    UnsignedInputValues("Sustained Threshold", &Config.od_sustained_threshold, "", on_config_save),
    .max = 2048,
    .step = 10,
    .input.help = OD_SUSTAINED_THRESHOLD_HELP,
};

static const ui_input_numeric_t SUSTAINED_FALLBACK_INPUT = {
    UnsignedInputValues(
        "Sustained Fallback", &Config.od_sustained_fallback_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .max = 30000,
    .step = 500,
    .input.help = OD_SUSTAINED_FALLBACK_MS_HELP,
};

static const ui_input_numeric_t SUSTAINED_DROPOUT_INPUT = {
    UnsignedInputValues(
        "Sustained Dropout", &Config.od_sustained_dropout_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .max = 5000,
    .step = 100,
    .input.help = OD_SUSTAINED_DROPOUT_MS_HELP,
};

static const ui_input_numeric_t PEAK_MIN_AMPLITUDE_INPUT = {
    UnsignedInputValues("Peak Min Amplitude", &Config.od_peak_min_amplitude, "", on_config_save),
    .max = 500,
    .step = 5,
    .input.help = OD_PEAK_MIN_AMPLITUDE_HELP,
};

static const ui_input_numeric_t RHYTHMIC_MIN_PEAKS_INPUT = {
    UnsignedInputValues("Rhythmic Min Peaks", &Config.od_rhythmic_min_peaks, "", on_config_save),
    .min = OD_RHYTHMIC_MIN_PEAKS_MIN,
    .max = OD_RHYTHMIC_MIN_PEAKS_MAX,
    .step = 1,
    .input.help = OD_RHYTHMIC_MIN_PEAKS_HELP,
};

// With Rhythm Interval Min above Max no interval fits, and neither the rhythm rule nor Series mode
// reports anything. A menu save writes Config directly, past the range check: keep Min at or below
// Max here, as the motor speeds are kept (edging_settings_menu.c), and say so when Min moved.
static void on_rhythm_interval_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    bool lowered =
        final && Config.od_rhythmic_interval_min_ms > Config.od_rhythmic_interval_max_ms;
    if (lowered) Config.od_rhythmic_interval_min_ms = Config.od_rhythmic_interval_max_ms;
    on_config_save(value, final, arg);
    if (lowered) ui_toast_append("%s", _("Interval Min lowered to Max."));
}

static const ui_input_numeric_t RHYTHMIC_INTERVAL_MIN_INPUT = {
    UnsignedInputValues(
        "Rhythm Interval Min",
        &Config.od_rhythmic_interval_min_ms,
        UNIT_MILLISECONDS,
        on_rhythm_interval_save
    ),
    .max = 2000,
    .step = 50,
    .input.help = OD_RHYTHMIC_INTERVAL_MIN_MS_HELP,
};

static const ui_input_numeric_t RHYTHMIC_INTERVAL_MAX_INPUT = {
    UnsignedInputValues(
        "Rhythm Interval Max",
        &Config.od_rhythmic_interval_max_ms,
        UNIT_MILLISECONDS,
        on_rhythm_interval_save
    ),
    .max = 3000,
    .step = 50,
    .input.help = OD_RHYTHMIC_INTERVAL_MAX_MS_HELP,
};

static const ui_input_numeric_t RHYTHMIC_VARIANCE_INPUT = {
    UnsignedInputValues(
        "Rhythm Variance",
        &Config.od_rhythmic_interval_variance_ms,
        UNIT_MILLISECONDS,
        on_config_save
    ),
    .max = 500,
    .step = 25,
    .input.help = OD_RHYTHMIC_INTERVAL_VARIANCE_MS_HELP,
};

static const ui_input_numeric_t RHYTHMIC_TIMEOUT_INPUT = {
    UnsignedInputValues(
        "Rhythm Timeout", &Config.od_rhythmic_timeout_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .max = 5000,
    .step = 100,
    .input.help = OD_RHYTHMIC_TIMEOUT_MS_HELP,
};

static const ui_input_toggle_t RELAX_GATE_INPUT = {
    ToggleInputValues("Relax Gate", &Config.od_relax_gate, on_config_save),
    .input.help = OD_RELAX_GATE_HELP,
};

static const ui_input_numeric_t RELAX_GATE_COUNTS_INPUT = {
    UnsignedInputValues("Relax Gate Level", &Config.od_relax_gate_counts, "", on_config_save),
    .max = 500,
    .step = 5,
    .input.help = OD_RELAX_GATE_COUNTS_HELP,
};

static const ui_input_toggle_t EPISODE_TRACKING_INPUT = {
    ToggleInputValues("Episode Tracking", &Config.od_episode_tracking, on_config_save),
    .input.help = OD_EPISODE_TRACKING_HELP,
};

// Series mode (experimental) only.
static const ui_input_numeric_t SERIES_MIN_RISE_INPUT = {
    UnsignedInputValues("Series Min Rise", &Config.od_series_min_rise, "", on_config_save),
    .max = 4095,
    .step = 10,
    .input.help = OD_SERIES_MIN_RISE_HELP,
};

static const ui_input_numeric_t SERIES_MAX_WIDTH_INPUT = {
    UnsignedInputValues(
        "Series Max Width", &Config.od_series_max_width_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .min = 200,
    .max = 2000,
    .step = 100,
    .input.help = OD_SERIES_MAX_WIDTH_MS_HELP,
};

static const ui_input_toggle_t SERIES_CONTEXT_GATE_INPUT = {
    ToggleInputValues("Series Gate", &Config.od_series_context_gate, on_config_save),
    .input.help = OD_SERIES_CONTEXT_GATE_HELP,
};

static const ui_input_numeric_t AROUSAL_GATE_INPUT = {
    UnsignedInputValues("Arousal Gate", &Config.od_arousal_gate_percent, "%", on_config_save),
    .max = 100,
    .step = 5,
    .input.help = OD_AROUSAL_GATE_PERCENT_HELP,
};

static const ui_input_numeric_t RECOVERY_MS_INPUT = {
    UnsignedInputValues("Recovery Time", &Config.od_recovery_ms, UNIT_MILLISECONDS, on_config_save),
    .max = 10000,
    .step = 500,
    .input.help = OD_RECOVERY_MS_HELP,
};

// ---- Menu
//
// The parts follow the Settings page (web/ui/src/js/settings_meta.js) and doc/UserGuide.md, "How
// orgasm detection works". The top level holds the switch, the mode and what wakes the detector;
// each rule, the extras and Series mode have a submenu. Arousal Decay Rate and the clench boost
// are in Edging Settings: they change when the motor stops.

static void on_rhythm_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&RHYTHMIC_MIN_PEAKS_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&PEAK_MIN_AMPLITUDE_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&RHYTHMIC_INTERVAL_MIN_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&RHYTHMIC_INTERVAL_MAX_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&RHYTHMIC_VARIANCE_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&RHYTHMIC_TIMEOUT_INPUT);
}

static void on_clench_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&SUSTAINED_FALLBACK_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&SUSTAINED_DROPOUT_INPUT);
}

// After a report, and the rules that are off by default and for testing.
static void on_extras_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&RECOVERY_MS_INPUT);
    ui_menu_item_t* rezero_item = ui_menu_add_input(m, (ui_input_t*)&AUTO_REZERO_INPUT);
    if (rezero_item != NULL) rezero_item->on_select = on_rezero_open;
    ui_menu_add_input(m, (ui_input_t*)&RELAX_GATE_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&RELAX_GATE_COUNTS_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&EPISODE_TRACKING_INPUT);
}

// Used by Detection Mode "Series (exp.)" only.
static void on_series_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&SERIES_MIN_RISE_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&SERIES_MAX_WIDTH_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&SERIES_CONTEXT_GATE_INPUT);
}

DYNAMIC_MENU(OD_RHYTHM_MENU, "Rhythm Rule", on_rhythm_open);
DYNAMIC_MENU(OD_CLENCH_MENU, "Long Clench Rule", on_clench_open);
DYNAMIC_MENU(OD_EXTRAS_MENU, "Extras", on_extras_open);
DYNAMIC_MENU(OD_SERIES_MENU, "Series (exp.)", on_series_open);

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&DETECTION_ARMED_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&DETECT_MODE_INPUT);
    // A clench wakes the detector
    ui_menu_add_input(m, (ui_input_t*)&SUSTAINED_THRESHOLD_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&AROUSAL_GATE_INPUT);
    ui_menu_add_menu(m, &OD_RHYTHM_MENU);
    ui_menu_add_menu(m, &OD_CLENCH_MENU);
    ui_menu_add_menu(m, &OD_EXTRAS_MENU);
    ui_menu_add_menu(m, &OD_SERIES_MENU);
}

/**
 * @brief You asked for better orgasm settings, you get better orgasm settings.
 *
 * This menu is a playground for testing new orgasm detection features, so a lot of different
 * experimental parameters were exposed. Consider it "Advanced".
 */
DYNAMIC_MENU(ORGASM_SETTINGS_MENU, "Orgasm Detection", on_open);
