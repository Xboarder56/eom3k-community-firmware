/**
 * Networking > Phone Link (doc/BLE.md 12.2): the setting, Pair a Phone (a page: the 60 s window
 * and the "Allow this phone?" prompt) and Paired Phones (Forget, Forget All).
 *
 * Everything goes through system/phone_link.h: no Bluetooth stack calls here.
 */
#include "assets/config_help.h"
#include "config.h"
#include "esp_timer.h"
#include "menus/common.h"
#include "menus/index.h"
#include "system/phone_link.h"
#include "ui/graphics.h"
#include "ui/input.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- Pair a Phone (a page; the control loop keeps running) ---- */

#define LINE_Y0 10
#define LINE_PITCH 9
#define LINE_CHARS 26

static struct {
    phone_pair_state_t shown;
    int seconds;
    // The ALLOW button went down while "Allow this phone?" showed: only its release answers.
    bool allow_down;
} pair_page;

// Back to Networking > Phone Link (opening a page closed the menus).
static void phone_link_menu_return(void) {
    ui_open_page(&PAGE_EDGING_STATS, NULL);
    ui_open_menu(&MAIN_MENU, NULL);
    ui_open_menu(&NETWORKING_MENU, NULL);
    ui_open_menu(&PHONE_LINK_MENU, NULL);
}

static void pair_on_open(void* arg) {
    memset(&pair_page, 0, sizeof(pair_page));
    pair_page.shown = phone_link_pair_state(&pair_page.seconds);
}

static void pair_on_close(void* arg) {
    // Closes the window; a phone still waiting for the knob is refused.
    phone_link_pair_end();
}

static ui_render_flag_t pair_on_loop(void* arg) {
    int seconds = 0;
    phone_pair_state_t st = phone_link_pair_state(&seconds);
    const char* done = NULL;
    switch (st) {
    case PHONE_PAIR_DONE: done = _("Phone paired."); break;
    case PHONE_PAIR_REFUSED: done = _("Not allowed. On the\nphone, forget the\ndevice."); break;
    case PHONE_PAIR_FAILED: done = _("Pairing failed."); break;
    case PHONE_PAIR_ALREADY: done = _("Already paired.\nForget it in Paired\nPhones first."); break;
    case PHONE_PAIR_TIMEOUT: done = ""; break;
    default: break;
    }
    if (done != NULL) {
        phone_link_menu_return();
        if (done[0] != '\0') ui_toast("%s", done);
        return RENDER;
    }
    if (st != pair_page.shown || seconds != pair_page.seconds) {
        if (st != pair_page.shown) pair_page.allow_down = false;
        pair_page.shown = st;
        pair_page.seconds = seconds;
        return RENDER;
    }
    return NORENDER;
}

static void draw_line(u8g2_t* d, int row, const char* text) {
    u8g2_DrawUTF8(d, 0, LINE_Y0 + row * LINE_PITCH, text);
}

static void pair_on_render(u8g2_t* d, void* arg) {
    char text[LINE_CHARS];
    ui_draw_status(d, _("Pair a Phone"));
    bool ask = pair_page.shown == PHONE_PAIR_ASK;
    if (ask) {
        ui_draw_button_labels(d, _("REFUSE"), NULL, _("ALLOW"));
        ui_draw_button_disable(d, 0b010);
    } else {
        ui_draw_button_labels(d, _("BACK"), NULL, NULL);
        ui_draw_button_disable(d, 0b011);
    }

    u8g2_SetDrawColor(d, 1);
    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);
    if (ask) {
        draw_line(d, 0, _("Allow this phone?"));
        draw_line(d, 2, _("Click knob: allow"));
        snprintf(text, sizeof(text), _("BACK: refuse   %2d s"), pair_page.seconds);
        draw_line(d, 3, text);
    } else {
        draw_line(d, 0, _("On the phone, open"));
        draw_line(d, 1, _("the page, tap"));
        draw_line(d, 2, _("Connect, then Pair."));
        snprintf(text, sizeof(text), _("Waiting...     %2d s"), pair_page.seconds);
        draw_line(d, 3, text);
    }
}

static ui_render_flag_t
pair_on_button(eom_hal_button_t button, eom_hal_button_event_t event, void* arg) {
    if (button == EOM_HAL_BUTTON_BACK) {
        if (event == EOM_HAL_BUTTON_PRESS) {
            // Refuses a phone that waits (pair_on_close), or cancels the window.
            if (pair_page.shown == PHONE_PAIR_ASK) phone_link_pair_answer(false);
            phone_link_menu_return();
            if (pair_page.shown == PHONE_PAIR_ASK) {
                ui_toast("%s", _("Not allowed. On the\nphone, forget the\ndevice."));
            }
            return RENDER;
        }
        return NORENDER;
    }
    // The knob's click (MENU) or the ALLOW button (OK), pressed down on this screen.
    if (button != EOM_HAL_BUTTON_MENU && button != EOM_HAL_BUTTON_OK) return NORENDER;
    if (pair_page.shown != PHONE_PAIR_ASK) return NORENDER;
    if (event == EOM_HAL_BUTTON_DOWN) {
        pair_page.allow_down = true;
    } else if (event == EOM_HAL_BUTTON_PRESS && pair_page.allow_down) {
        pair_page.allow_down = false;
        phone_link_pair_answer(true);
    }
    return NORENDER;
}

static ui_render_flag_t pair_on_encoder(int delta, void* arg) {
    // The knob turning does nothing here (on the main screen it would set the motor speed).
    return NORENDER;
}

const ui_page_t PAGE_PAIR_PHONE = {
    .title = "Pair a Phone",
    .on_open = pair_on_open,
    .on_render = pair_on_render,
    .on_loop = pair_on_loop,
    .on_close = pair_on_close,
    .on_button = pair_on_button,
    .on_encoder = pair_on_encoder,
};

static void on_pair(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    switch (phone_link_pair_begin()) {
    case PHONE_PAIR_STARTED:
        ui_open_page(&PAGE_PAIR_PHONE, NULL);
        ui_close_all_menu();
        break;
    case PHONE_PAIR_LIST_FULL: ui_toast("%s", _("Two phones are\npaired. Forget one\nfirst.")); break;
    case PHONE_PAIR_PHONE_CONNECTED:
        ui_toast("%s", _("A phone is connected.\nDisconnect it first."));
        break;
    case PHONE_PAIR_NO_LINK:
        ui_toast("%s", _("No free Bluetooth\nlink. Disconnect a\ntoy first."));
        break;
    default: ui_toast("%s", _("Bluetooth off.")); break;
    }
}

/* ---- Paired Phones ---- */

// Item and menu argument: 1 or 2 for a phone, PHONES_ALL for all of them.
#define PHONES_ALL ((void*)(intptr_t)3)

static void on_forget(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    intptr_t which = (intptr_t)item->arg;
    phone_link_forget(item->arg == PHONES_ALL ? -1 : (int)which - 1);
    ui_close_menu();
    ui_toast("%s", _("Forgotten. Forget the\ndevice on the phone\ntoo."));
}

static void on_forget_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_item(m, arg == PHONES_ALL ? _("Forget All") : _("Forget"), on_forget, arg);
}

// "Forget this phone?" / "Forget all phones?" (title set from the argument).
DYNAMIC_MENU(PHONE_FORGET_MENU, "Forget this phone?", on_forget_open);
DYNAMIC_MENU(PHONES_FORGET_ALL_MENU, "Forget all phones?", on_forget_open);

static void on_phone(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    ui_open_menu(item->arg == PHONES_ALL ? &PHONES_FORGET_ALL_MENU : &PHONE_FORGET_MENU, item->arg);
}

static void on_paired_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    int n = phone_link_paired_count();
    for (int i = 0; i < n; i++) {
        char label[UI_MENU_TITLE_MAX];
        if (phone_link_paired_connected(i)) {
            snprintf(label, sizeof(label), _("Phone %d (connected)"), i + 1);
        } else {
            snprintf(label, sizeof(label), _("Phone %d"), i + 1);
        }
        ui_menu_item_t* item = ui_menu_add_item(m, label, on_phone, (void*)(intptr_t)(i + 1));
        if (item != NULL) item->flags.translate_title = 0;
    }
    if (n > 1) ui_menu_add_item(m, _("Forget All"), on_phone, PHONES_ALL);
    if (n == 0) ui_menu_add_item(m, _("No phone paired."), NULL, NULL);
}

DYNAMIC_MENU(PHONE_LINK_PAIRED_MENU, "Paired Phones", on_paired_open);

/* ---- Phone Link ---- */

static void on_phone_link_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (!final) return;
    on_config_save(value, final, arg);
    // Advertising starts or stops; a phone's link ends (doc/BLE.md 2).
    phone_link_apply();
    ui_reenter_menu();
}

static const ui_input_toggle_t PHONE_LINK_ON_INPUT = {
    ToggleInputValues("Enable Phone Link", &Config.phone_link_on, on_phone_link_save),
    .input.help = PHONE_LINK_ON_HELP,
};

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&PHONE_LINK_ON_INPUT);
    if (!Config.phone_link_on) return;
    ui_menu_add_item(m, _("Pair a Phone..."), on_pair, NULL);
    ui_menu_item_t* item = ui_menu_add_menu(m, &PHONE_LINK_PAIRED_MENU);
    if (item != NULL) {
        snprintf(item->label, sizeof(item->label), _("Paired Phones (%d)"), phone_link_paired_count());
        item->flags.translate_title = 0;
    }
}

DYNAMIC_MENU(PHONE_LINK_MENU, "Phone Link", on_open);
