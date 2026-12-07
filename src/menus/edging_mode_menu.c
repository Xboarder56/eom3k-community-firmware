#include "config.h"
#include "menus/index.h"
#include "orgasm_control.h"
#include "ui/input.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"

#include "assets/config_help.h"

extern void edging_stats_page_reset_denial_count(void);
void on_config_save(int value, int final, UI_INPUT_ARG_TYPE arg);

static const ui_input_toggle_t RECORD_AUTO_SESSIONS_INPUT = {
    ToggleInputValues("Auto CSV Record", &Config.record_auto_sessions, on_config_save),
    .input.help = RECORD_AUTO_SESSIONS_HELP,
};

static const ui_input_toggle_t RECORD_KNOB_MARKS_INPUT = {
    ToggleInputValues("Knob Marks", &Config.record_knob_marks, on_config_save),
    .input.help = RECORD_KNOB_MARKS_HELP,
};

// Re-open the menu so the row reads Stop/Start Recording, and keep the cursor on that row
// (ui_reenter_menu() puts it on row 1).
static void reenter_on_same_row(void) {
    size_t row = ui_menu_get_idx();
    ui_reenter_menu();
    ui_menu_set_idx(row);
}

static void
on_start_recording(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    orgasm_control_start_recording();
    reenter_on_same_row();
}

static void
on_stop_recording(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    orgasm_control_stop_recording();
    reenter_on_same_row();
}

static void
on_reset_denial_count(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    edging_stats_page_reset_denial_count();
    ui_toast("%s", _("Denial count reset."));
}

// The Edging Menu holds what is used during a session: first three settings also at the top of
// Edging Settings (the same inputs, edging_settings_menu.c), then recording and the denial count;
// the two recording options, set once, come last. Denial Display is in UI Settings.
// Calibrate Limit is not here: it needs manual mode and the motor off, and is in Edging Settings.
// Row 1 must stay a setting: with Knob Marks on, a stray click selects it (so never Stop
// Recording or Reset Denial Count there).
static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    edging_settings_add_session_rows(m, EDGING_ROW_MOTOR_MAX_SPEED);

    if (orgasm_control_is_recording()) {
        ui_menu_add_item(m, _("Stop Recording"), on_stop_recording, NULL);
    } else {
        ui_menu_add_item(m, _("Start Recording"), on_start_recording, NULL);
    }
    ui_menu_add_page(m, &EDGING_CHART_PAGE);
    ui_menu_add_item(m, _("Reset Denial Count"), on_reset_denial_count, NULL);

    ui_menu_add_input(m, (ui_input_t*)&RECORD_AUTO_SESSIONS_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&RECORD_KNOB_MARKS_INPUT);

#ifdef EOM_BETA
    ui_menu_add_item(m, _("Set Time Limit"), NULL, NULL);
    ui_menu_add_item(m, _("Set Edge Goal"), NULL, NULL);
#endif
}

DYNAMIC_MENU(EDGING_MODE_MENU, "Edging Menu", on_open);
