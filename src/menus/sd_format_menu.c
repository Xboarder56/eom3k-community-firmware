/**
 * Main Menu > Format SD Card: one page, from looking for the card to the restart.
 *
 * It erases everything on the card, so it is made hard to do by accident: it begins only in manual mode with
 * the motor off, says what is lost, and starts with CANCEL chosen. Only a turn of the knob to ERASE and then a
 * press of OK erases, so no second click does; nothing happens by waiting. A press counts only if the button
 * went down on what the page shows now.
 *
 * It then uses what a firmware update uses (update_session.h): toys disconnected, plugins and the clients'
 * commands paused, nothing can start the motor. The formatting runs on its own task (system/sd_format.h), and
 * this page goes on being drawn. A restart follows, whatever comes of it: the card that was read at the start
 * is gone. Only if nothing was written (no card, no memory) does the device go on as before.
 */
#include "config.h"
#include "data_logger.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "menus/common.h"
#include "menus/index.h"
#include "orgasm_control.h"
#include "system/motor_output.h"
#include "system/sd_format.h"
#include "system/websocket_handler.h"
#include "ui/control_lock.h"
#include "ui/graphics.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "update_mode.h"
#include "update_session.h"
#include "util/card_format.h"
#include "util/i18n.h"
#include <stdio.h>
#include <string.h>

#define LINE_Y0 10
#define LINE_PITCH 9
#define LINE_BUF 64

static struct {
    sd_format_view_t view;
    bool erase; // the knob has chosen ERASE
    sd_format_state_t down_state[4]; // what the page showed when each button went down
} page;

static card_format_may_t may(void) {
    const card_format_device_t d = {
        .locked = control_lock_is_locked(),
        // Its own use of update mode is not in the way: a second try after "Retry" of an accessory.
        .updating = update_mode_active() && !update_session_is(UPDATE_BY_FORMAT),
        .manual = orgasm_control_get_output_mode() == OC_MANUAL_CONTROL,
        .motor = motor_output_speed(),
        .recording = data_logger_file_open(),
    };
    return card_format_may(&d);
}

static bool refuse(void) {
    return may() != CARD_FORMAT_MAY;
}

static void say_why_not(card_format_may_t why) {
    switch (why) {
    case CARD_FORMAT_NO_LOCKED: ui_toast("%s", _("Unlock the controls first.")); break;
    case CARD_FORMAT_NO_UPDATE: ui_toast("%s", _("Not during an update.")); break;
    case CARD_FORMAT_NO_SESSION: ui_toast("%s", _("Stop the motor or\nsession first.")); break;
    case CARD_FORMAT_NO_RECORDING: ui_toast("%s", _("Stop the recording\nfirst.")); break;
    default: break;
    }
}

static void say_refused(sd_format_why_t why) {
    switch (why) {
    case SD_FORMAT_NO_CARD: ui_toast("%s", _("No SD card found.")); break;
    case SD_FORMAT_CARD_GONE: ui_toast("%s", _("SD card is gone:\nput it in and restart.")); break;
    case SD_FORMAT_BAD_CARD: ui_toast("%s", _("Not erased: a worn\ncard, or a false\nsize.")); break;
    case SD_FORMAT_BAD_SIZE: ui_toast("%s", _("This card's size\ncannot be used.")); break;
    default: ui_toast("%s", _("Not formatted:\nlow memory.")); break;
    }
}

static void leave(void) {
    ui_open_page(&PAGE_EDGING_STATS, NULL);
}

static bool erased(void) {
    return page.view.state == SD_FORMAT_RUNNING || page.view.state == SD_FORMAT_DONE ||
           page.view.state == SD_FORMAT_FAILED;
}

/* ---- drawing ---- */

static int draw_lines(u8g2_t* d, int row, const char* text) {
    char line[LINE_BUF];
    while (*text != '\0') {
        size_t n = strcspn(text, "\n");
        size_t take = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
        memcpy(line, text, take);
        line[take] = '\0';
        u8g2_DrawUTF8(d, 0, LINE_Y0 + row++ * LINE_PITCH, line);
        text += n;
        if (*text == '\n') text++;
    }
    return row;
}

// The two answers, the chosen one inverted.
static void draw_choice(u8g2_t* d, int x, int w, const char* text, bool chosen) {
    int y = LINE_Y0 + 4 * LINE_PITCH - 1;
    u8g2_SetDrawColor(d, 1);
    if (chosen) u8g2_DrawBox(d, x, y, w, LINE_PITCH);
    u8g2_SetDrawColor(d, chosen ? 0 : 1);
    u8g2_DrawUTF8(d, x + (w - u8g2_GetUTF8Width(d, text)) / 2, y + 1, text);
    u8g2_SetDrawColor(d, 1);
}

static void draw_question(u8g2_t* d) {
    char size[16], text[104];
    card_format_size_text(size, sizeof(size), page.view.sectors);
    const char* what =
        config_is_on_card()
            ? _("Erases everything on the\n%s card, recordings\nand plugins too. The\nsettings are kept.")
            // The start could not read the card's settings: the user's own may still be on it.
            : _("Erases all: %s card.\nDEFAULT settings are\nwritten. Your settings on\nthe card are lost.");
    snprintf(text, sizeof(text), what, size);
    draw_lines(d, 0, text);
    draw_choice(d, 4, 54, _("CANCEL"), !page.erase);
    draw_choice(d, 70, 54, _("ERASE"), page.erase);
}

static void draw_progress(u8g2_t* d) {
    char text[LINE_BUF];
    snprintf(text, sizeof(text), _("Formatting: %d %%"), page.view.percent);
    draw_lines(d, 0, text);
    u8g2_DrawFrame(d, 0, LINE_Y0 + 9, EOM_DISPLAY_WIDTH, 7);
    u8g2_DrawBox(d, 2, LINE_Y0 + 11, (EOM_DISPLAY_WIDTH - 4) * page.view.percent / 100, 3);
    draw_lines(d, 2, _("Do not turn the power\noff. The device restarts\nby itself."));
}

static void on_render(u8g2_t* d, void* arg) {
    const char* left = NULL;
    const char* right = NULL;
    if (page.view.state == SD_FORMAT_LOOKING) left = _("BACK");
    if (page.view.state == SD_FORMAT_FOUND) {
        left = _("BACK");
        right = _("OK");
    }
    if (page.view.state == SD_FORMAT_FAILED) {
        left = _("RESTART");
        right = _("RETRY");
    }
    ui_draw_button_labels(d, left, NULL, right);
    ui_draw_button_disable(d, left == NULL ? 0b111 : right == NULL ? 0b011 : 0b010);
    ui_draw_status(d, _("Format SD Card"));
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);
    switch (page.view.state) {
    case SD_FORMAT_LOOKING: draw_lines(d, 1, _("Looking for the card...")); break;
    case SD_FORMAT_FOUND: draw_question(d); break;
    case SD_FORMAT_RUNNING: draw_progress(d); break;
    case SD_FORMAT_DONE: draw_lines(d, 1, _("The card is ready.\nRestarting...")); break;
    case SD_FORMAT_FAILED:
        draw_lines(d, 0, _("The card is not usable.\nRETRY: again, or with\nanother card, erased too.\nRESTART: goes on with the\ndefault settings."));
        break;
    default: break;
    }
}

/* ---- the page ---- */

static void on_open(void* arg) {
    memset(&page, 0, sizeof(page));
    sd_format_look();
    page.view = sd_format_view();
}

static void on_close(void* arg) {
    // Nothing was written. With an old card erased the page stays until the restart.
    if (!erased()) update_session_end(UPDATE_BY_FORMAT);
}

// Not update_session_restart(): that waits 3 seconds for settings on their way to the card. Here they are on
// it already, or it cannot be used, and nothing else can write to it.
static void restart(const char* message) {
    ui_toast_blocking("%s", message);
    vTaskDelay(pdMS_TO_TICKS(4000)); // to read it: one second was too short for the first person who tried
    websocket_close_all(500);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}

static ui_render_flag_t on_loop(void* arg) {
    sd_format_view_t before = page.view;
    page.view = sd_format_view();
    switch (page.view.state) {
    case SD_FORMAT_FOUND: {
        // A client can start something while the question stands.
        card_format_may_t why = may();
        if (why == CARD_FORMAT_MAY) break;
        leave();
        say_why_not(why);
        return RENDER;
    }
    case SD_FORMAT_REFUSED: {
        sd_format_why_t why = page.view.why;
        leave();
        say_refused(why);
        return RENDER;
    }
    case SD_FORMAT_DONE: restart(_("The card is ready.\nRestarting...")); break;
    default: break;
    }
    if (erased()) ui_reset_idle_timer(); // the screen stays on
    return memcmp(&before, &page.view, sizeof(before)) == 0 ? NORENDER : RENDER;
}

// OK on ERASE.
static void begin(void) {
    card_format_may_t why = may();
    if (why != CARD_FORMAT_MAY) {
        leave();
        say_why_not(why);
        return;
    }
    if (!menu_prepare_update(UPDATE_BY_FORMAT, refuse)) {
        // It has said why, but for this. The page stays for another try, or BACK.
        say_why_not(may());
        return;
    }
    ui_toast_clear(); // "Pausing Bluetooth..."
    sd_format_start();
    page.view = sd_format_view();
}

static int button_index(eom_hal_button_t button) {
    switch (button) {
    case EOM_HAL_BUTTON_BACK: return 0;
    case EOM_HAL_BUTTON_MID: return 1;
    case EOM_HAL_BUTTON_OK: return 2;
    default: return 3;
    }
}

static ui_render_flag_t
on_button(eom_hal_button_t button, eom_hal_button_event_t event, void* arg) {
    sd_format_state_t state = page.view.state;
    int i = button_index(button);
    if (event == EOM_HAL_BUTTON_DOWN) {
        page.down_state[i] = state;
        return NORENDER;
    }
    if (page.down_state[i] != state) return NORENDER;
    page.down_state[i] = SD_FORMAT_IDLE; // each push once
    if (event != EOM_HAL_BUTTON_PRESS) return NORENDER;

    bool back = button == EOM_HAL_BUTTON_BACK, ok = button == EOM_HAL_BUTTON_OK;
    if (state == SD_FORMAT_FAILED) {
        if (back) restart(_("Restarting..."));
        if (ok) {
            sd_format_start();
            page.view = sd_format_view();
        }
        return RENDER;
    }
    if (back && (state == SD_FORMAT_LOOKING || state == SD_FORMAT_FOUND)) {
        leave();
        return RENDER;
    }
    if (ok && state == SD_FORMAT_FOUND) {
        if (page.erase) {
            begin();
        } else {
            leave();
        }
        return RENDER;
    }
    return NORENDER;
}

static ui_render_flag_t on_encoder(int delta, void* arg) {
    if (page.view.state != SD_FORMAT_FOUND || delta == 0) return NORENDER;
    page.erase = delta > 0;
    return RENDER;
}

const ui_page_t PAGE_SD_FORMAT = {
    .title = "Format SD Card",
    .on_open = on_open,
    .on_render = on_render,
    .on_loop = on_loop,
    .on_close = on_close,
    .on_button = on_button,
    .on_encoder = on_encoder,
};

void sd_format_menu_on_select(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    card_format_may_t why = may();
    if (why != CARD_FORMAT_MAY) {
        say_why_not(why);
        return;
    }
    ui_open_page(&PAGE_SD_FORMAT, NULL);
    ui_close_all_menu();
}
