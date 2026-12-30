/**
 * Networking > Bluetooth Remote, "Phone Link" in the code (doc/BLE.md 12.2): the setting, Pair a Device
 * (a page: the 60 s window and the "Allow this device?" prompt) and Paired Devices (Forget, Forget All).
 * In these texts the phone or computer is the "device", and this one the "EOM".
 *
 * Everything goes through system/phone_link.h: no Bluetooth stack calls here.
 */
#include "assets/config_help.h"
#include "config.h"
#include "esp_timer.h"
#include "menus/common.h"
#include "menus/index.h"
#include "system/phone_link.h"
#include "ui/control_lock.h"
#include "ui/graphics.h"
#include "ui/input.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include "util/phone_policy.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- Pair a Device (a page; the control loop keeps running) ---- */

#define LINE_Y0 10
#define LINE_PITCH 9
#define LINE_CHARS 26

// A push that began before the question could be read is not an answer to it.
#define ASK_READ_MS 500

static struct {
    phone_pair_state_t shown;
    int seconds;
    bool locked;
    // The question on the screen, and since when.
    uint32_t question;
    int64_t asked_ms;
    // The button (the knob or ALLOW) that went down while this question could be read: only its
    // release within half a second, a click, allows the phone. 0: none.
    uint8_t allow_down;
} pair_page;

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}

static void pair_ask_shown(uint32_t question) {
    pair_page.question = question;
    pair_page.asked_ms = now_ms();
    pair_page.allow_down = 0;
}

// Back to Networking > Bluetooth Remote (opening a page closed the menus).
static void phone_link_menu_return(void) {
    ui_open_page(&PAGE_EDGING_STATS, NULL);
    ui_open_menu(&MAIN_MENU, NULL);
    ui_open_menu(&NETWORKING_MENU, NULL);
    ui_open_menu(&PHONE_LINK_MENU, NULL);
}

static void pair_on_open(void* arg) {
    memset(&pair_page, 0, sizeof(pair_page));
    uint32_t question = 0;
    pair_page.shown = phone_link_pair_state(&pair_page.seconds, &question);
    pair_page.locked = control_lock_is_locked();
    pair_ask_shown(question);
}

static void pair_on_close(void* arg) {
    // Closes the window; a phone still waiting for the knob is refused.
    phone_link_pair_end();
}

static ui_render_flag_t pair_on_loop(void* arg) {
    int seconds = 0;
    uint32_t question = 0;
    phone_pair_state_t st = phone_link_pair_state(&seconds, &question);
    const char* done = NULL;
    switch (st) {
    case PHONE_PAIR_DONE: done = _("Device paired."); break;
    case PHONE_PAIR_REFUSED: done = _("Not allowed. On the\nphone or PC, forget\nthe EOM."); break;
    case PHONE_PAIR_FAILED: done = _("Pairing failed."); break;
    case PHONE_PAIR_ALREADY: done = _("Already paired. In\nPaired Devices,\nforget it first."); break;
    case PHONE_PAIR_TIMEOUT: done = ""; break;
    default: break;
    }
    if (done != NULL) {
        phone_link_menu_return();
        if (done[0] != '\0') ui_toast("%s", done);
        return RENDER;
    }
    bool locked = control_lock_is_locked();
    if (st != pair_page.shown || question != pair_page.question) {
        pair_ask_shown(question);
    } else if (seconds == pair_page.seconds && locked == pair_page.locked) {
        return NORENDER;
    }
    pair_page.shown = st;
    pair_page.seconds = seconds;
    pair_page.locked = locked;
    return RENDER;
}

static void draw_line(u8g2_t* d, int row, const char* text) {
    u8g2_DrawUTF8(d, 0, LINE_Y0 + row * LINE_PITCH, text);
}

static void pair_on_render(u8g2_t* d, void* arg) {
    char text[LINE_CHARS];
    ui_draw_status(d, _("Pair a Device"));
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
        draw_line(d, 0, _("Allow this device?"));
        // While the controls are locked no button answers: the question runs out, and refuses.
        draw_line(d, 2, pair_page.locked ? _("Unlock first.") : _("Click knob: allow"));
        snprintf(
            text, sizeof(text), pair_page.locked ? _("Refused in %2d s") : _("BACK: refuse   %2d s"),
            pair_page.seconds
        );
        draw_line(d, 3, text);
    } else {
        draw_line(d, 0, _("On the phone or PC,"));
        draw_line(d, 1, _("open the page, tap"));
        draw_line(d, 2, _("Connect, then Pair."));
        snprintf(text, sizeof(text), _("Waiting...     %2d s"), pair_page.seconds);
        draw_line(d, 3, text);
    }
}

static ui_render_flag_t
pair_on_button(eom_hal_button_t button, eom_hal_button_event_t event, void* arg) {
    if (button == EOM_HAL_BUTTON_BACK) {
        // A long push does the same: it can only refuse.
        if (event == EOM_HAL_BUTTON_PRESS || event == EOM_HAL_BUTTON_HOLD) {
            // Refuses a phone that waits (pair_on_close), or cancels the window.
            if (pair_page.shown == PHONE_PAIR_ASK) {
                phone_link_pair_answer(false, pair_page.question);
            }
            phone_link_menu_return();
            if (pair_page.shown == PHONE_PAIR_ASK) {
                ui_toast("%s", _("Not allowed. On the\nphone or PC, forget\nthe EOM."));
            }
            return RENDER;
        }
        return NORENDER;
    }
    // The knob's click (MENU) or the ALLOW button (OK). It must be meant: a click, not a long push,
    // that began on this question, once it could be read. (A release from another screen or under
    // a message never gets here: ui.c.)
    if (button != EOM_HAL_BUTTON_MENU && button != EOM_HAL_BUTTON_OK) return NORENDER;
    if (event == EOM_HAL_BUTTON_DOWN) {
        bool read = pair_page.shown == PHONE_PAIR_ASK && now_ms() - pair_page.asked_ms >= ASK_READ_MS;
        pair_page.allow_down = read ? (uint8_t)button : 0;
        return NORENDER;
    }
    bool click = event == EOM_HAL_BUTTON_PRESS && pair_page.allow_down == (uint8_t)button;
    pair_page.allow_down = 0;
    if (click && pair_page.shown == PHONE_PAIR_ASK) {
        phone_link_pair_answer(true, pair_page.question);
    }
    return NORENDER;
}

static ui_render_flag_t pair_on_encoder(int delta, void* arg) {
    // The knob turning does nothing here (on the main screen it would set the motor speed).
    return NORENDER;
}

const ui_page_t PAGE_PAIR_PHONE = {
    .title = "Pair a Device",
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
    case PHONE_PAIR_LIST_FULL: ui_toast("%s", _("Two devices are\npaired. Forget one\nfirst.")); break;
    case PHONE_PAIR_PHONE_CONNECTED:
        ui_toast("%s", _("Disconnect the other\ndevice first."));
        break;
    case PHONE_PAIR_NO_LINK:
        ui_toast("%s", _("No free Bluetooth\nlink. Disconnect a\ntoy first."));
        break;
    default: ui_toast("%s", _("Bluetooth off.")); break;
    }
}

/* ---- Paired Devices ---- */

// Item and menu argument: 1 or 2 for a phone, PHONES_ALL for all of them.
#define PHONES_ALL ((void*)(intptr_t)3)

// A name, a space and a number, or "Device 1" in another language.
#define PHONE_TITLE_SIZE (PHONE_NAME_MAX + 14)

// What phone `index` is called here: its name (phone_link_paired_name), with its number if both have the same,
// or "Device 1" without one.
static void phone_title(int index, char* title, size_t size) {
    char name[PHONE_NAME_MAX + 1] = "";
    char other[PHONE_NAME_MAX + 1] = "";
    phone_link_paired_name(index, name, sizeof(name));
    phone_link_paired_name(1 - index, other, sizeof(other));
    if (name[0] == '\0') {
        snprintf(title, size, _("Device %d"), index + 1);
    } else if (strcmp(name, other) == 0) {
        snprintf(title, size, "%s %d", name, index + 1);
    } else {
        snprintf(title, size, "%s", name);
    }
}

static void on_forget(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    intptr_t which = (intptr_t)item->arg;
    phone_link_forget(item->arg == PHONES_ALL ? -1 : (int)which - 1);
    ui_close_menu();
    ui_toast("%s", _("Forgotten. Now\nforget the EOM on\nthe phone or PC too."));
}

static void on_forget_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    if (arg == PHONES_ALL) {
        ui_menu_add_item(m, _("Forget All"), on_forget, arg);
        return;
    }
    char title[PHONE_TITLE_SIZE];
    char label[UI_MENU_TITLE_MAX];
    phone_title((int)(intptr_t)arg - 1, title, sizeof(title));
    snprintf(label, sizeof(label), "%s %s", _("Forget"), title);
    ui_menu_add_item(m, label, on_forget, arg);
}

// "Forget this device?" / "Forget all devices?" (title set from the argument).
DYNAMIC_MENU(PHONE_FORGET_MENU, "Forget this device?", on_forget_open);
DYNAMIC_MENU(PHONES_FORGET_ALL_MENU, "Forget all devices?", on_forget_open);

static void on_phone(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    ui_open_menu(item->arg == PHONES_ALL ? &PHONES_FORGET_ALL_MENU : &PHONE_FORGET_MENU, item->arg);
}

static void on_paired_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    int n = phone_link_paired_count();
    for (int i = 0; i < n; i++) {
        // The connected one is marked in front: behind a long name the mark would be off the screen.
        char label[PHONE_TITLE_SIZE + 1];
        bool connected = phone_link_paired_connected(i);
        if (connected) label[0] = MENU_ICON_BLUETOOTH;
        phone_title(i, label + connected, PHONE_TITLE_SIZE);
        ui_menu_item_t* item = ui_menu_add_item(m, label, on_phone, (void*)(intptr_t)(i + 1));
        if (item != NULL) item->flags.translate_title = 0;
    }
    if (n > 1) ui_menu_add_item(m, _("Forget All"), on_phone, PHONES_ALL);
    if (n == 0) ui_menu_add_item(m, _("No device paired."), NULL, NULL);
}

DYNAMIC_MENU(PHONE_LINK_PAIRED_MENU, "Paired Devices", on_paired_open);

/* ---- Phone Link ---- */

static void on_phone_link_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (!final) return;
    on_config_save(value, final, arg);
    // Advertising starts or stops; a phone's link ends (doc/BLE.md 2).
    phone_link_apply();
    ui_reenter_menu();
}

static const ui_input_toggle_t PHONE_LINK_ON_INPUT = {
    ToggleInputValues("Enable Bluetooth Remote", &Config.phone_link_on, on_phone_link_save),
    .input.help = PHONE_LINK_ON_HELP,
};

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_input(m, (ui_input_t*)&PHONE_LINK_ON_INPUT);
    if (!Config.phone_link_on) return;
    ui_menu_add_item(m, _("Pair a Device..."), on_pair, NULL);
    ui_menu_item_t* item = ui_menu_add_menu(m, &PHONE_LINK_PAIRED_MENU);
    if (item != NULL) {
        snprintf(item->label, sizeof(item->label), _("Devices (%d)"), phone_link_paired_count());
        item->flags.translate_title = 0;
    }
}

DYNAMIC_MENU(PHONE_LINK_MENU, "Bluetooth Remote", on_open);
