#include "assets/config_help.h"
#include "calibration.h"
#include "config.h"
#include "esp_log.h"
#include "menus/index.h"
#include "orgasm_control.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/arousal_limit.h"
#include "util/i18n.h"
#include "util/inflation.h"
#include "util/motor_speed_range.h"
#include "util/pressure_fault.h"
#include "util/unit_str.h"
#include <math.h>
#include <stdio.h>

static const char* TAG = "eding_settings_menu";

// Submenus of Edging Settings, defined at the end of this file.
extern const ui_menu_t EDGING_MOTOR_MENU;
extern const ui_menu_t EDGING_STOP_MENU;
extern const ui_menu_t EDGING_SENSOR_MENU;

void on_config_save(int value, int final, UI_INPUT_ARG_TYPE arg);

void on_vibrate_select(const ui_input_select_option_t* option, int final, UI_INPUT_ARG_TYPE arg) {
    vibration_mode_t mode = (vibration_mode_t)option->ival;
    if (final) Config.vibration_mode = mode;
    on_config_save(mode, final, arg);
}

static const ui_input_select_option_t vibration_modes[] = {
    {
        .label = "Depletion",
        .ival = Depletion,
        .value = NULL,
    },
    {
        .label = "Enhancement",
        .ival = Enhancement,
        .value = NULL,
    },
    {
        .label = "Ramp / Stop",
        .ival = RampStop,
        .value = NULL,
    },
    {
        .label = "Pattern",
        .ival = Pattern,
        .value = NULL,
    },
    {
        .label = "Tide",
        .ival = Tide,
        .value = NULL,
    },
    {
        .label = "Staircase",
        .ival = Staircase,
        .value = NULL,
    },
    {
        .label = "Heartbeat",
        .ival = Heartbeat,
        .value = NULL,
    },
    {
        .label = "Surge",
        .ival = Surge,
        .value = NULL,
    },
};

static const ui_input_select_t VIBRATION_MODE_INPUT = {
    SelectInputValues(
        "Vibration Mode",
        &Config.vibration_mode,
        &vibration_modes,
        sizeof(vibration_modes) / sizeof(vibration_modes[0]),
        on_vibrate_select
    ),
    .input.help = VIBRATION_MODE_HELP,
};

// A menu save writes Config directly, past the range check that configSet, `config set`, plugins
// and config.json go through: keep Motor Min Speed at or below Motor Max Speed here as well
// (util/motor_speed_range.h), and say so when the minimum moved, below on_config_save's own
// message ("Saved!" or the no-SD-card warning), which must stay visible.
static void on_motor_speed_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    bool lowered = final && motor_speed_range_fix(&Config.motor_min_speed, Config.motor_max_speed);
    on_config_save(value, final, arg);
    if (lowered) ui_toast_append("%s", _("Min Speed lowered to Max Speed."));
}

static const ui_input_byte_t MOTOR_MAX_SPEED_INPUT = {
    ByteInputValues("Motor Max Speed", &Config.motor_max_speed, UNIT_PERCENT, on_motor_speed_save),
    .input.help = MOTOR_MAX_SPEED_HELP
};

static const ui_input_numeric_t MOTOR_RAMP_TIME_INPUT = {
    UnsignedInputValues("Motor Ramp Time", &Config.motor_ramp_time_s, UNIT_SECONDS, on_config_save),
    .max = 255,
    .step = 5,
    .input.help = MOTOR_RAMP_TIME_S_HELP
};

static const ui_input_byte_t MOTOR_MIN_SPEED_INPUT = {
    ByteInputValues("Motor Min Speed", &Config.motor_min_speed, UNIT_PERCENT, on_motor_speed_save),
    .input.help = MOTOR_MIN_SPEED_HELP
};

static const ui_input_numeric_t COOLDOWN_DELAY_INPUT = {
    UnsignedInputValues(
        "Cooldown Delay", &Config.cooldown_delay_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .max = 60000,
    .step = 100,
    .input.help = COOLDOWN_DELAY_MS_HELP
};

static const ui_input_numeric_t COOLDOWN_RANDOM_INPUT = {
    UnsignedInputValues(
        "Cooldown Jitter", &Config.cooldown_random_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .max = 60000,
    .step = 100,
    .input.help = COOLDOWN_RANDOM_MS_HELP
};

static const ui_input_numeric_t AROUSAL_HOLDOFF_INPUT = {
    UnsignedInputValues(
        "Arousal Hold-Off", &Config.arousal_holdoff_ms, UNIT_MILLISECONDS, on_config_save
    ),
    .max = AROUSAL_HOLDOFF_MS_MAX,
    .step = 100,
    .input.help = AROUSAL_HOLDOFF_MS_HELP
};

static const ui_input_numeric_t AROUSAL_LIMIT_INPUT = {
    UnsignedInputValues("Arousal Limit", &Config.sensitivity_threshold, "", on_config_save),
    .max = OC_AROUSAL_LIMIT_MENU_MAX,
    .input.help = SENSITIVITY_THRESHOLD_HELP
};

static const ui_input_toggle_t AROUSAL_EARLY_STOP_INPUT = {
    ToggleInputValues("Early Stop", &Config.arousal_early_stop, on_config_save),
    .input.help = AROUSAL_EARLY_STOP_HELP,
};

// How far a plugin's session offset may lower the limit (util/arousal_limit.h). 0 is off.
static const ui_input_numeric_t AROUSAL_LIMIT_FLOOR_INPUT = {
    UnsignedInputValues(
        "Limit Floor", &Config.arousal_limit_floor_percent, UNIT_PERCENT, on_config_save
    ),
    .max = AROUSAL_LIMIT_FLOOR_PERCENT_MAX,
    .step = 5,
    .input.help = AROUSAL_LIMIT_FLOOR_PERCENT_HELP
};

// Arousal Decay Rate and the clench boost are arousal settings: they change when the motor stops.
// (The boost reads the orgasm detector's state; everything else about the detector is in Orgasm
// Detection.)
static const ui_input_numeric_t AROUSAL_DECAY_RATE_INPUT = {
    UnsignedInputValues("Arousal Decay Rate", &Config.arousal_decay_rate, "%", on_config_save),
    .max = 99,
    .step = 5,
    .input.help = AROUSAL_DECAY_RATE_HELP,
};

static const ui_input_toggle_t CLENCH_BOOST_INPUT = {
    ToggleInputValues("Clench Boost", &Config.od_clench_arousal_boost, on_config_save),
    .input.help = OD_CLENCH_AROUSAL_BOOST_HELP,
};

static const ui_input_numeric_t CLENCH_BOOST_AMOUNT_INPUT = {
    UnsignedInputValues("Boost Amount", &Config.od_clench_arousal_boost_amount, "", on_config_save),
    .max = 50,
    .step = 1,
    .input.help = OD_CLENCH_AROUSAL_BOOST_AMOUNT_HELP,
};

// Pressure calibration (calibration.h): with it on, Calibrate Limit's APPLY scales the limit.
static const ui_input_toggle_t CAL_ENABLED_INPUT = {
    ToggleInputValues("Limit Scaling", &Config.cal_enabled, on_config_save),
    .input.help = CAL_ENABLED_HELP,
};

// ---- Inflation Target Select
//
// inflation_target_percent as a choice: Off, or 50 % to 95 % in steps of 5. The config file and the
// API accept any value from 50 to 95 (78, say); such a value gets a row of its own, "Keep 78%",
// shown when the input opens, and saving that row writes nothing (as Auto Re-zero in Orgasm
// Detection). The input works on inflation_choice, never on the setting itself.

#define INFLATION_PRESETS 11
#define INFLATION_KEEP (-1)

static char inflation_keep_label[16];
static int inflation_choice;

static const ui_input_select_option_t inflation_options[INFLATION_PRESETS + 1] = {
    { .label = "Off", .ival = 0, .value = NULL },  { .label = "50%", .ival = 50, .value = NULL },
    { .label = "55%", .ival = 55, .value = NULL },  { .label = "60%", .ival = 60, .value = NULL },
    { .label = "65%", .ival = 65, .value = NULL },  { .label = "70%", .ival = 70, .value = NULL },
    { .label = "75%", .ival = 75, .value = NULL },  { .label = "80%", .ival = 80, .value = NULL },
    { .label = "85%", .ival = 85, .value = NULL },  { .label = "90%", .ival = 90, .value = NULL },
    { .label = "95%", .ival = 95, .value = NULL },  { .label = inflation_keep_label, .ival = INFLATION_KEEP, .value = NULL },
};

static void on_inflation_select(
    const ui_input_select_option_t* option, int final, UI_INPUT_ARG_TYPE arg
) {
    if (!final || option->ival == INFLATION_KEEP) return;
    Config.inflation_target_percent = option->ival;
    on_config_save(option->ival, final, arg);
}

static ui_input_select_t INFLATION_TARGET_INPUT = {
    SelectInputValues(
        "Inflation Target", &inflation_choice, &inflation_options, INFLATION_PRESETS,
        on_inflation_select
    ),
    .input.help = INFLATION_TARGET_PERCENT_HELP,
};

// Bring the rows in line with the setting as it is now; a client can change it meanwhile.
static void inflation_refresh(void) {
    int target = Config.inflation_target_percent;
    INFLATION_TARGET_INPUT.option_count = INFLATION_PRESETS;
    inflation_choice = target;
    for (int i = 0; i < INFLATION_PRESETS; i++) {
        if (inflation_options[i].ival == target) return;
    }
    snprintf(inflation_keep_label, sizeof(inflation_keep_label), "Keep %d%%", target);
    inflation_choice = INFLATION_KEEP;
    INFLATION_TARGET_INPUT.option_count = INFLATION_PRESETS + 1;
}

static void
on_inflation_open(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    inflation_refresh();
    ui_menu_cb_open_input(m, item, arg);
}

// Make the last calibration the reference: the scale is 1 from here on.
static void
on_cal_reference(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    if (calibration_set_reference()) {
        ui_toast(_("Reference clench: %d.\nScale x1.00."), Config.cal_ref_clench);
    } else {
        ui_toast("%s", _("Calibrate first."));
    }
}

// "Calibrate Limit" measures the resting pressure and the size of a squeeze and suggests an
// Arousal Limit (pages/calibrate.c). It needs manual mode and the motor off. The item is always
// listed, and says what is missing when it cannot start: the mode can change while this menu is
// open, and in manual mode the motor may be running, so the check has to be made here anyway.
static void on_calibrate(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    switch (calibration_blocked()) {
    case CALIBRATE_FAIL_NONE:
        ui_open_page(&PAGE_CALIBRATE, NULL);
        ui_close_all_menu();
        break;
    case CALIBRATE_FAIL_NOT_MANUAL: ui_toast("%s", _("Switch to manual first.")); break;
    case CALIBRATE_FAIL_MOTOR_ON: ui_toast("%s", _("Turn the motor off first.")); break;
    case CALIBRATE_FAIL_LOCKED: ui_toast("%s", _("Unlock the controls first.")); break;
    case CALIBRATE_FAIL_INSTALLING: ui_toast("%s", _("A plugin is being installed.")); break;
    default: ui_toast("%s", _("Cannot calibrate now.")); break;
    }
}

static size_t row_of(const ui_menu_t* m, const void* item_arg) {
    const ui_menu_item_t* item;
    for (size_t row = 0; (item = ui_menu_get_nth_item(m, row)) != NULL; row++) {
        if (item->arg == item_arg) return row;
    }
    return 0;
}

// The calibration page closed every menu when it opened. Put Main Menu > Edging Settings back,
// with the cursor on "Arousal Limit" (after APPLY, to look at the new value) or on "Calibrate
// Limit", so that BACK leads where it would have led.
void edging_settings_menu_return(bool on_arousal_limit) {
    ui_open_menu(&MAIN_MENU, NULL);
    ui_menu_set_idx(row_of(&MAIN_MENU, &EDGING_SETTINGS_MENU));
    ui_open_menu(&EDGING_SETTINGS_MENU, NULL);
    ui_menu_set_idx(row_of(
        &EDGING_SETTINGS_MENU,
        on_arousal_limit ? (const void*)&AROUSAL_LIMIT_INPUT : (const void*)&PAGE_CALIBRATE
    ));
}

static int get_sensor_reading(int sens, int final, UI_INPUT_ARG_TYPE arg) {
    // Written every time (on opening, a turn, SAVE and closing), not only when it differs from the
    // value written here last: a settings change from a client or a plugin writes the saved one too.
    eom_hal_set_sensor_sensitivity((uint8_t)sens);

    // A sensor fault (util/pressure_fault.h) is no pressure: the chart keeps the last reading.
    static uint16_t last_reading = 0;
    uint16_t reading = eom_hal_get_pressure_reading();
    if (pressure_fault_is_fault(reading)) {
        reading = last_reading;
    } else {
        last_reading = reading;
    }
    return floor(255.0f * ((float)reading / EOM_HAL_PRESSURE_MAX));
}

// TODO: This no longer shows a secondary chart, but it could.
static const ui_input_byte_t SENSOR_SENSITIVITY_INPUT = {
    ByteInputValues("Sensor Sensitivity", &Config.sensor_sensitivity, "%", on_config_save),
    .input.help = SENSOR_SENSITIVITY_HELP,
    .chart_getter = get_sensor_reading
};

// The rows most often changed. The same inputs (so the same settings) fill the first screen of
// Edging Settings and lead the Edging Menu on the left button (edging_mode_menu.c). Arousal Limit
// and Cooldown Delay are always added; `rows` says which of the others.
void edging_settings_add_session_rows(const ui_menu_t* m, unsigned rows) {
    ui_menu_add_input(m, (ui_input_t*)&AROUSAL_LIMIT_INPUT);
    if (rows & EDGING_ROW_MOTOR_MAX_SPEED) {
        ui_menu_add_input(m, (ui_input_t*)&MOTOR_MAX_SPEED_INPUT);
    }
    if (rows & EDGING_ROW_CALIBRATE_LIMIT) {
        // The page pointer only marks the row for edging_settings_menu_return().
        ui_menu_add_item(m, _("Calibrate Limit"), on_calibrate, (void*)&PAGE_CALIBRATE);
    }
    ui_menu_add_input(m, (ui_input_t*)&COOLDOWN_DELAY_INPUT);
}

// Edging Settings: the four rows most often changed fill the first screen, then Vibration Mode
// and Inflation Target (changed often too: the web page's quick and Basic settings). Under them,
// three submenus hold the rest by what it is for: the motor and its timing, how arousal builds
// toward the stop, and what is set once (scaling and the sensor).
// Calibrate Limit is only here (it returns here: edging_settings_menu_return()).
static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    edging_settings_add_session_rows(m, EDGING_ROW_MOTOR_MAX_SPEED | EDGING_ROW_CALIBRATE_LIMIT);
    ui_menu_add_input(m, (ui_input_t*)&VIBRATION_MODE_INPUT);
    ui_menu_item_t* inflation_item = ui_menu_add_input(m, (ui_input_t*)&INFLATION_TARGET_INPUT);
    if (inflation_item != NULL) inflation_item->on_select = on_inflation_open;
    ui_menu_add_menu(m, &EDGING_MOTOR_MENU);
    ui_menu_add_menu(m, &EDGING_STOP_MENU);
    ui_menu_add_menu(m, &EDGING_SENSOR_MENU);
}

static void on_motor_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&MOTOR_MIN_SPEED_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&MOTOR_RAMP_TIME_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&COOLDOWN_RANDOM_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&AROUSAL_HOLDOFF_INPUT);
}

static void on_stop_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&AROUSAL_EARLY_STOP_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&CLENCH_BOOST_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&CLENCH_BOOST_AMOUNT_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&AROUSAL_DECAY_RATE_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&AROUSAL_LIMIT_FLOOR_INPUT);
}

static void on_sensor_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&CAL_ENABLED_INPUT);
    ui_menu_add_item(m, _("Set Reference"), on_cal_reference, NULL);
    ui_menu_add_input(m, (ui_input_t*)&SENSOR_SENSITIVITY_INPUT);
}

DYNAMIC_MENU(EDGING_SETTINGS_MENU, "Edging Settings", on_open);
DYNAMIC_MENU(EDGING_MOTOR_MENU, "Motor & Cooldown", on_motor_open);
DYNAMIC_MENU(EDGING_STOP_MENU, "Arousal Tuning", on_stop_open);
DYNAMIC_MENU(EDGING_SENSOR_MENU, "Sensor & Scaling", on_sensor_open);
