#include "assets/config_help.h"
#include "config.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "menus/index.h"
#include "ui/knob_light.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/fs.h"
#include "util/i18n.h"
#include <string.h>

static const char* TAG = "menu:ui_settings";

void on_config_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (final) {
        if (eom_hal_get_sd_size_bytes() > 0) {
            ui_toast_blocking(_("Saving..."));
            config_enqueue_save(0);
            config_save_promised();
            ui_toast(_("Saved!"));
        } else {
            ui_toast(_("Temporary Change, no SD card inserted."));
        }
    }
}

static void on_led_brightness_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    knob_light_set_brightness((uint8_t)value);
    on_config_save(value, final, arg);
}

static const ui_input_numeric_t SCREEN_DIM_INPUT = {
    UnsignedInputValues("Screen Dim Delay", &Config.screen_dim_seconds, "Seconds", on_config_save),
    .input.help = SCREEN_DIM_SECONDS_HELP,
};

static const ui_input_numeric_t SCREEN_TIMEOUT_INPUT = {
    UnsignedInputValues(
        "Screen Timeout", &Config.screen_timeout_seconds, "Seconds", on_config_save
    ),
    .input.help = SCREEN_TIMEOUT_SECONDS_HELP,
};

static const ui_input_byte_t LED_BRIGHTNESS_INPUT = {
    ByteInputValues("LED Brightness", &Config.led_brightness, "%", on_led_brightness_save),
    .input.help = LED_BRIGHTNESS_HELP,
};

// How the denial count on the main screen is written.
static void on_denial_mode_save(const ui_input_select_option_t* option, int final, UI_INPUT_ARG_TYPE arg) {
    if (final) {
        Config.denial_count_mode = option->ival;
    }
    on_config_save(option->ival, final, arg);
}

static const ui_input_select_option_t denial_count_modes[] = {
    { .label = "Decimal",  .ival = DENIAL_COUNT_DECIMAL },
    { .label = "8-Bit",    .ival = DENIAL_COUNT_8BIT },
    { .label = "Hex",      .ival = DENIAL_COUNT_HEX },
};

static const ui_input_select_t DENIAL_COUNT_MODE_INPUT = {
    SelectInputValues(
        "Denial Display",
        &Config.denial_count_mode,
        &denial_count_modes,
        sizeof(denial_count_modes) / sizeof(denial_count_modes[0]),
        on_denial_mode_save
    ),
    .input.help = DENIAL_COUNT_MODE_HELP,
};

static const ui_input_toggle_t SCREENSAVER_INPUT = {
    ToggleInputValues("Screensaver", &Config.enable_screensaver, on_config_save),
    .input.help = ENABLE_SCREENSAVER_HELP,
};

static const ui_input_toggle_t REVERSE_MENU_SCROLL_INPUT = {
    ToggleInputValues("Reverse Scroll", &Config.reverse_menu_scroll, on_config_save),
    .input.help = REVERSE_MENU_SCROLL_HELP,
};

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_menu(m, &UI_LANGUAGE_MENU);
    ui_menu_add_input(m, (ui_input_t*)&SCREEN_DIM_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&SCREEN_TIMEOUT_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&LED_BRIGHTNESS_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&DENIAL_COUNT_MODE_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&SCREENSAVER_INPUT);
    ui_menu_add_input(m, (ui_input_t*)&REVERSE_MENU_SCROLL_INPUT);
}

DYNAMIC_MENU(UI_SETTINGS_MENU, "UI Settings", on_open);