#include "accessory_driver.h"
#include "assets.h"
#include "config.h"
#include "data_logger.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "menus/index.h"
#include "orgasm_control.h"
#include "system/event_manager.h"
#include "system/motor_output.h"
#include "ui/knob_light.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include "util/inflation.h"
#include "util/plug_level.h"
#include <math.h>
#include <string.h>

#define CHANGE_NOTICE_DELAY_MS 1000UL
#define RECORDING_NOTICE_MS 2000UL

// record_knob_marks: the knob click writes this mark, and the knob LED goes white for this long
// to confirm it. How many clicks follow each other is counted afterwards, from the recording.
#define KNOB_MARK_ID 1
#define KNOB_MARK_BLINK_MS 150UL

static const char* TAG = "page:edging_stats";

volatile static struct {
    uint16_t arousal_peak;
    uint64_t arousal_peak_last_ms;
    uint64_t arousal_peak_update_ms;
    uint64_t arousal_change_notice_ms;
    // "Recording stopped." shows until then; 0: it does not.
    uint64_t recording_notice_ms;
    uint16_t denial_count;
    event_handler_node_t* _h_denial;
    // Nonzero while the knob LED shows a mark blink: when to give the LED back.
    uint64_t mark_blink_end_ms;
} state = { 0 };

// The plug symbol: how far it is squeezed above its resting pressure.
static plug_level_t plug;

static void _evt_orgasm_denial(
    const char* evt, EVENT_HANDLER_ARG_TYPE eap, int eai, EVENT_HANDLER_ARG_TYPE hap
) {
    state.denial_count += 1;
}

// This is exposed for external linkage.
void edging_stats_page_reset_denial_count(void) {
    state.denial_count = 0;
    // From a client nothing else redraws the main screen while arousal and pressure stand still.
    ui_redraw_all();
}

uint16_t edging_stats_page_get_denial_count(void) {
    return state.denial_count;
}

// The same: "Recording stopped." in place of the pressure and the denials for 2 seconds. Unlike a message
// it takes no press and no turn. Main task.
void edging_stats_page_recording_stopped(void) {
    state.recording_notice_ms = esp_timer_get_time() / 1000UL + RECORDING_NOTICE_MS;
    ui_redraw_all();
}

static void on_open(void* arg) {
    // ui_toast_multiline(
    //     "Richter: Die monster. You don't belong in this world!\n\n"
    //     "Dracula: It was not by my hand that I am once again given flesh. I was called here by "
    //     "humans who wish to pay me tribute.\n\n"
    //     "Richter: Tribute!?! You steal men's souls and make them your slaves!\n\n"
    //     "Dracula: Perhaps the same could be said of all religions...\n\n"
    //     "Richter: Your words are as empty as your soul! Mankind ill needs a savior such as
    //     you!\n\n" "Dracula: What is a man? (throws his wine glass to the floor) A miserable
    //     little pile of " "secrets. But enough talk... Have at you!\n\n" "Belmont:
    //     alsdjf;lskdfj;alskdjf;laskdjf;alskdjf;alksdjflsdkf <3"
    // );

    // Register the orgasm denial counter, and keep it registered. It'll keep ticking while we're in
    // this page, until we can find a way to allow the edging_chart and edging_stats page to
    // maintain a shared state between them.
    //
    // This requires a notion of page state, probably, which would be nice.
    //
    if (state._h_denial == NULL) {
        state._h_denial =
            event_manager_register_handler(EVT_ORGASM_DENIAL, &_evt_orgasm_denial, NULL);
    }
}

static void _start_mark_blink(void) {
    // In plugin control the LED may show a colour the plugin chose, which could not be put back.
    if (orgasm_control_get_output_mode() == OC_PLUGIN_CONTROL) return;
    knob_light_set(0xFF, 0xFF, 0xFF);
    state.mark_blink_end_ms = esp_timer_get_time() / 1000UL + KNOB_MARK_BLINK_MS;
}

static void _end_mark_blink(bool now) {
    if (state.mark_blink_end_ms == 0) return;
    if (!now && (uint64_t)(esp_timer_get_time() / 1000UL) < state.mark_blink_end_ms) return;
    state.mark_blink_end_ms = 0;
    orgasm_control_refresh_led();
}

// The pressure as shown, in percent of the sensor's range; -1 during a pressure sensor fault, when
// the last pressure is an old one.
static int _pressure_percent(void) {
    if (orgasm_control_sensor_fault()) return -1;
    return orgasm_control_get_last_pressure() * 100 / 4095;
}

// Automatic mode waits after a stop: whole seconds left, 0 while arousal is still over a limit with no
// Cooldown Delay; -1 when it is not waiting.
static int _pause_seconds(void) {
    if (orgasm_control_get_output_mode() != OC_AUTOMAITC_CONTROL) return -1;
    orgasm_control_sample_info_t info;
    orgasm_control_get_sample_info(&info);
    if (info.ctl == NULL || strcmp(info.ctl, "cooldown") != 0) return -1;
    return (int)((info.ctl_left_ms + 999) / 1000);
}

// The pressure or the inflation check has changed on the screen since the last call.
static bool _pressure_moved(void) {
    static int shown, shown_inflation, shown_status;
    int pressure = _pressure_percent();
    int inflation = orgasm_control_get_inflation_percent();
    int status = orgasm_control_get_inflation_status();
    bool moved = pressure != shown || inflation != shown_inflation || status != shown_status;
    shown = pressure;
    shown_inflation = inflation;
    shown_status = status;
    return moved;
}

static ui_render_flag_t on_loop(void* arg) {
    ui_render_flag_t render = NORENDER;
    // 64 bits, as the times kept in `state` are: with 32 here the limit notice never ended once
    // the device had been on for 49.7 days.
    uint64_t millis = esp_timer_get_time() / 1000UL;

    if (orgasm_control_updated()) {
        orgasm_control_clear_update_flag();

        // Update Arousal Peak
        uint16_t arousal = orgasm_control_get_arousal();

        if (arousal > state.arousal_peak) {
            state.arousal_peak = arousal;
            state.arousal_peak_last_ms = millis;
        }

        render = RENDER;
    }

    if (state.arousal_peak > 0 && millis - state.arousal_peak_last_ms > 3000 &&
        millis - state.arousal_peak_update_ms > 100) {
        state.arousal_peak *= 0.90;
        state.arousal_peak_update_ms = millis;
        render = RENDER;
    }

    // Arousal and motor speed may both stand still (manual, motor off) while the pressure moves.
    if (_pressure_moved()) render = RENDER;

    const uint8_t plug_was = plug.level;
    // Before the first measurement after the start the pressure is 0, and the first one would look like a squeeze.
    const bool measured = orgasm_control_get_last_update_ms() != 0 && !orgasm_control_sensor_fault();
    plug_level_update(&plug, measured ? orgasm_control_get_last_pressure() : -1, (uint32_t)millis);
    if (plug.level != plug_was) render = RENDER;

    static int shown_pause;
    int pause = _pause_seconds();
    if (pause != shown_pause) render = RENDER;
    shown_pause = pause;

    static int shown_bpm;
    int bpm = motor_output_pulse().bpm;
    if (bpm != shown_bpm) render = RENDER;
    shown_bpm = bpm;

    // Clear notices
    if (state.arousal_change_notice_ms > 0 && millis > state.arousal_change_notice_ms) {
        state.arousal_change_notice_ms = 0;
        render = RENDER;
    }

    if (state.recording_notice_ms > 0 && millis > state.recording_notice_ms) {
        state.recording_notice_ms = 0;
        render = RENDER;
    }

    _end_mark_blink(false);

    return render;
}

static void _draw_buttons(u8g2_t* d, orgasm_output_mode_t mode) {
    const char* btn1 = _("MENU");
    const char* btn2 = _("STOP");

    if (mode == OC_MANUAL_CONTROL) {
        ui_draw_button_labels(d, btn1, btn2, _("AUTO"));
    } else if (mode == OC_AUTOMAITC_CONTROL) {
        ui_draw_button_labels(d, btn1, btn2, _("MANUAL"));
    } else if (mode == OC_PLUGIN_CONTROL) {
        // As in automatic mode: the button takes the motor from the plugin.
        ui_draw_button_labels(d, btn1, btn2, _("MANUAL"));
    }
}

// Inflation check (util/inflation.h), in the status line between the title and the icons: the
// at-rest pressure ("78%") and a 5-pixel mark, a check within the tolerance, an arrow up to inflate
// a little, down to let some air out. Only with a target set, and not while the motor runs. With
// too little room the percent goes first, then the mark.
static void _draw_inflation(u8g2_t* d, uint8_t title_right) {
    if (Config.inflation_target_percent <= 0) return;
    inflation_status_t status = (inflation_status_t)orgasm_control_get_inflation_status();
    int percent = orgasm_control_get_inflation_percent();
    if (status != INFLATION_OK && status != INFLATION_LOW && status != INFLATION_HIGH) return;
    if (percent < 0 || orgasm_control_sensor_fault()) return;

    char text[12];
    snprintf(text, sizeof(text), "%d%%", percent);
    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);
    int mark_w = 5;
    int text_w = u8g2_GetStrWidth(d, text);
    int right = (int)ui_status_icons_left() - 3; // last column that may be drawn, plus 1
    int left_limit = (int)title_right + 3;
    bool with_text = right - (text_w + 1 + mark_w) >= left_limit;
    if (!with_text && right - mark_w < left_limit) return;

    int x = right - mark_w;
    u8g2_SetDrawColor(d, 1);
    if (with_text) u8g2_DrawStr(d, x - 1 - text_w, 0, text);
    switch (status) {
    case INFLATION_OK: // a check
        u8g2_DrawLine(d, x, 3, x + 1, 5);
        u8g2_DrawLine(d, x + 1, 5, x + 4, 0);
        break;
    case INFLATION_LOW: // up: inflate a little
        u8g2_DrawVLine(d, x + 2, 0, 7);
        u8g2_DrawLine(d, x, 2, x + 2, 0);
        u8g2_DrawLine(d, x + 2, 0, x + 4, 2);
        break;
    default: // down: let some air out
        u8g2_DrawVLine(d, x + 2, 0, 7);
        u8g2_DrawLine(d, x, 4, x + 2, 6);
        u8g2_DrawLine(d, x + 2, 6, x + 4, 4);
        break;
    }
}

static void _draw_status(u8g2_t* d, orgasm_output_mode_t mode) {
    const char* title;
    char text[24];
    int pause = _pause_seconds();
    if (pause >= 0) {
        // The motor starts again by itself after this.
        if (pause > 0) {
            snprintf(text, sizeof(text), _("Paused %d s"), pause);
        } else {
            strlcpy(text, _("Paused"), sizeof(text));
        }
        title = text;
    } else if (mode == OC_AUTOMAITC_CONTROL) {
        title = _("Auto Edging");
    } else if (mode == OC_MANUAL_CONTROL) {
        title = _("Manual");
    } else if (mode == OC_PLUGIN_CONTROL) {
        // While it pulses the motor: the rhythm, which the knob may change (EVT_KNOB_TURN).
        int bpm = motor_output_pulse().bpm;
        if (bpm > 0) {
            snprintf(text, sizeof(text), _("Plugin %d BPM"), bpm);
            title = text;
        } else {
            title = _("Plugin Control");
        }
    } else {
        title = "---";
    }
    ui_draw_status(d, title);
    u8g2_SetFont(d, UI_FONT_SMALL);
    _draw_inflation(d, (uint8_t)u8g2_GetUTF8Width(d, title));
}

float _get_arousal_bar_max(void) {
    static int last_sens_thresh = 0;
    static float last_arousal_max = 0;

    // Memoize to prevent recalculating on renders.
    if (Config.sensitivity_threshold != last_sens_thresh) {
        last_sens_thresh = Config.sensitivity_threshold;
        // Scale to twice the threshold, then snap to the nearest half-decade
        // (10^0.5 ≈ 3.16× steps). This keeps the threshold marker in the lower
        // half of the bar for normal settings, while ultra-low thresholds
        // visibly occupy a small fraction of the window — signalling misconfiguration
        // rather than erratic readings.
        float target = Config.sensitivity_threshold * 2.0f;
        if (target < 100.0f) target = 100.0f;
        last_arousal_max = pow10f(ceilf(log10f(target) * 2.0f) / 2.0f);
    }

    return last_arousal_max;
}

static void _draw_meters(u8g2_t* d, orgasm_output_mode_t mode) {
    if (mode == OC_MANUAL_CONTROL) {
        ui_draw_bar_graph(d, 10, 'S', motor_output_speed(), 255);
    } else {
        ui_draw_shaded_bar_graph(
            d, 10, 'S', motor_output_speed(), 255, Config.motor_max_speed
        );
    }

    // Arousal Bar
    ui_draw_shaded_bar_graph_with_peak(
        d,
        EOM_DISPLAY_HEIGHT - 18,
        'A',
        orgasm_control_get_arousal(),
        _get_arousal_bar_max(),
        orgasm_control_get_effective_threshold(),
        state.arousal_peak
    );
}

static void _draw_speed_change(u8g2_t* d) {
    char msg[32];
    snprintf(msg, sizeof(msg), _("Speed: %0.0f%%"), (float)motor_output_speed() / 2.55f);

    u8g2_SetFont(d, UI_FONT_DEFAULT);
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFontPosCenter(d);

    ui_draw_str_center(d, EOM_DISPLAY_WIDTH / 2, EOM_DISPLAY_HEIGHT / 2, msg);
}

static void _draw_arousal_change(u8g2_t* d) {
    char msg[32];
    snprintf(msg, sizeof(msg), _("Threshold: %d"), orgasm_control_get_arousal_threshold());

    u8g2_SetFont(d, UI_FONT_DEFAULT);
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFontPosCenter(d);

    ui_draw_str_center(d, EOM_DISPLAY_WIDTH / 2, EOM_DISPLAY_HEIGHT / 2, msg);
}

static void _draw_recording_stopped(u8g2_t* d) {
    u8g2_SetFont(d, UI_FONT_DEFAULT);
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFontPosCenter(d);

    ui_draw_str_center(d, EOM_DISPLAY_WIDTH / 2, EOM_DISPLAY_HEIGHT / 2, _("Recording stopped."));
}

static void _draw_pressure_icon(u8g2_t* d) {
    const uint16_t PRESSURE_MAX = 4095;
    const uint8_t MID_HEIGHT = 20;
    const uint8_t BAR_LEFT = 26;

    int percent = _pressure_percent();
    bool fault = percent < 0;
    uint16_t pressure = fault ? 0 : orgasm_control_get_last_pressure();
    float pressure_pct = (float)pressure / PRESSURE_MAX;
    float sensitivity_pct = (float)Config.sensor_sensitivity / 255.0f;

    char pres_str[13]; // room for any int, for the compiler's check
    char sens_str[4];
    char pres_str_full[16];
    char sens_str_full[16];

    if (fault) {
        strncpy(pres_str, "--", 4);
    } else if (pressure_pct >= 1.0f) {
        strncpy(pres_str, _("MAX"), 4);
    } else {
        snprintf(pres_str, sizeof(pres_str), "%02d%%", percent);
    }

    if (sensitivity_pct >= 1.0f) {
        strncpy(sens_str, _("MAX"), 4);
    } else {
        snprintf(sens_str, 4, "%02d%%", (int)floor(sensitivity_pct * 100.0f));
    }

    snprintf(pres_str_full, 16, _("Pres: %s"), pres_str);
    snprintf(sens_str_full, 16, _("Sens: %s"), sens_str);

    u8g2_SetDrawColor(d, 1);
    u8g2_SetFont(d, UI_FONT_DEFAULT);
    u8g2_SetFontPosTop(d);
    u8g2_DrawBitmap(d, 0, 20, 24 / 8, 24, PLUG_ICON[fault ? 0 : plug.level * 4 / PLUG_LEVELS]);
    u8g2_DrawUTF8(d, BAR_LEFT, MID_HEIGHT, pres_str_full);
    u8g2_DrawUTF8(d, BAR_LEFT, MID_HEIGHT + 16, sens_str_full);

    if (fault) return; // no reading, so no bar

    // Draw Bar
    uint8_t line_width = u8g2_GetUTF8Width(d, pres_str_full);
    uint8_t pres_width = (int)floor(pressure_pct * (line_width - 7));

    if (pres_width > 0) {
        u8g2_DrawHLine(d, BAR_LEFT, MID_HEIGHT + 12, 1 + pres_width);
    }

    if (pres_width < line_width - 7) {
        u8g2_DrawHLine(d, BAR_LEFT + pres_width + 6, MID_HEIGHT + 12, line_width - pres_width - 7);
    }

    u8g2_DrawVLine(d, BAR_LEFT, MID_HEIGHT + 10, 5);
    u8g2_DrawVLine(d, BAR_LEFT + line_width - 1, MID_HEIGHT + 10, 5);

    u8g2_DrawHLine(d, BAR_LEFT + pres_width + 1, MID_HEIGHT + 10, 5);
    u8g2_DrawHLine(d, BAR_LEFT + pres_width + 2, MID_HEIGHT + 11, 3);
    u8g2_DrawPixel(d, BAR_LEFT + pres_width + 3, MID_HEIGHT + 12);
}

static void _draw_denial_count(u8g2_t* d) {
    const uint8_t MID_HEIGHT = 20;
    const uint8_t DENIAL_WIDTH = 41;
    char denial_str[6];

    switch ((denial_count_mode_t)Config.denial_count_mode) {
    case DENIAL_COUNT_8BIT:
        snprintf(denial_str, sizeof(denial_str), "%03d", (uint8_t)state.denial_count);
        break;
    case DENIAL_COUNT_HEX:
        snprintf(denial_str, sizeof(denial_str), "%02X", (uint8_t)state.denial_count);
        break;
    case DENIAL_COUNT_DECIMAL:
    default: snprintf(denial_str, sizeof(denial_str), "%d", state.denial_count); break;
    }

    u8g2_SetDrawColor(d, 1);
    u8g2_DrawVLine(
        d,
        EOM_DISPLAY_WIDTH - DENIAL_WIDTH - 2,
        MID_HEIGHT + 1,
        EOM_DISPLAY_HEIGHT - MID_HEIGHT - 21
    );

    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);

    ui_draw_str_center(d, EOM_DISPLAY_WIDTH - (DENIAL_WIDTH / 2), MID_HEIGHT, _("Denied"));

    u8g2_SetFont(d, UI_FONT_LARGE);
    ui_draw_str_center(d, EOM_DISPLAY_WIDTH - (DENIAL_WIDTH / 2), MID_HEIGHT + 9, denial_str);
}

static void on_render(u8g2_t* d, void* arg) {
    orgasm_output_mode_t mode = orgasm_control_get_output_mode();

    _draw_buttons(d, mode);
    _draw_status(d, mode);
    _draw_meters(d, mode);

    if (state.arousal_change_notice_ms > 0) {
        _draw_arousal_change(d);
    } else if (state.recording_notice_ms > 0) {
        _draw_recording_stopped(d);
    } else {
        _draw_pressure_icon(d);
        _draw_denial_count(d);
    }
}

static void on_close(void* arg) {
    _end_mark_blink(true);
}

static ui_render_flag_t
on_button(eom_hal_button_t button, eom_hal_button_event_t event, void* arg) {
    // record_knob_marks: a click of the knob (PRESS: released within half a second) marks the
    // open recording and is used up; with no recording open it passes on and opens the main menu
    // as always. A hold (HOLD: still down after half a second) opens the main menu. The HAL sends
    // PRESS or HOLD for one push of the knob, never both, so a hold leaves no mark.
    if (button == EOM_HAL_BUTTON_MENU && Config.record_knob_marks) {
        if (event == EOM_HAL_BUTTON_PRESS && data_logger_is_recording()) {
            if (data_logger_mark(KNOB_MARK_ID)) _start_mark_blink();
            return NORENDER;
        }
        if (event == EOM_HAL_BUTTON_HOLD) {
            ui_open_menu(&MAIN_MENU, NULL);
            return RENDER;
        }
    }

    // The motor stop acts as the button goes down, however long it is then held.
    if (button == EOM_HAL_BUTTON_MID) return ui_stop_button(event) ? RENDER : NORENDER;

    // MENU held for half a second: the main menu, as a click of the knob. Its PRESS does not follow then.
    if (button == EOM_HAL_BUTTON_BACK && event == EOM_HAL_BUTTON_HOLD) {
        ui_open_menu(&MAIN_MENU, NULL);
        return RENDER;
    }

    if (event != EOM_HAL_BUTTON_PRESS) return PASS;

    if (button == EOM_HAL_BUTTON_BACK) {
        ui_open_menu(&EDGING_MODE_MENU, NULL);
    } else if (button == EOM_HAL_BUTTON_OK) {
        orgasm_output_mode_t mode = orgasm_control_get_output_mode();

        if (mode == OC_MANUAL_CONTROL) {
            orgasm_control_start_session(false);
            // The control loop stops it again at its next step (orgasm_control.c,
            // _sensor_fault_step) and only logs that: say why, or the button seems dead.
            if (orgasm_control_sensor_fault()) {
                ui_toast("%s", _("Pressure sensor fault: motor stopped."));
            }
        } else {
            orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
        }
    } else {
        return PASS;
    }

    return RENDER;
}

static ui_render_flag_t on_encoder(int delta, void* arg) {
    orgasm_output_mode_t mode = orgasm_control_get_output_mode();
    uint64_t millis = esp_timer_get_time() / 1000UL;

    if (mode == OC_MANUAL_CONTROL) {
        int speed = motor_output_speed() + delta;
        uint8_t speed_byte = speed > 0xFF ? 0xFF : (speed < 0x00 ? 0x00 : speed);

        orgasm_control_set_motor_speed(speed_byte);
        // websocket_server_broadcast_speed(speed_byte);
        return RENDER;
    }

    if (mode == OC_AUTOMAITC_CONTROL) {
        orgasm_control_increment_arousal_threshold(delta);
        state.arousal_change_notice_ms = millis + CHANGE_NOTICE_DELAY_MS;
        return RENDER;
    }

    // Plugin control: the knob is the plugin's, if it wants it. Nothing here touches the motor.
    if (mode == OC_PLUGIN_CONTROL && delta != 0) event_manager_dispatch(EVT_KNOB_TURN, NULL, delta);

    return NORENDER;
}

const struct ui_page PAGE_EDGING_STATS = {
    .title = "Edging Stats",
    .on_open = on_open,
    .on_render = on_render,
    .on_loop = on_loop,
    .on_close = on_close,
    .on_button = on_button,
    .on_encoder = on_encoder,
};