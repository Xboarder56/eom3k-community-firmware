/**
 * Networking > WiFi Setup: what the device's screen shows while a phone gives it its
 * Wi-Fi network over the device's own setup network.
 *
 * Two pages. The offer, shown once at the first start of a device that never had a network: "Set
 * up WiFi now?" (not when config.json names one: util/wifi_setup_core.h, ws_offer). And the setup
 * itself, from Networking > WiFi Setup at any time, also with a network saved that is out of
 * reach: the way to another network when travelling. It shows what the device waits for:
 *   - a phone: a QR code that makes a phone's camera join the setup network, or after a turn of
 *     the knob its name and password as text, for a computer;
 *   - the page: a second QR code and the address, should the phone not open the page by itself;
 *   - the network being chosen on the phone, the attempt, and how it ended;
 *   - at the end, where the control page is now: a third QR code, and the address as text.
 * The screen is the reliable place for all of this: the phone may lose the setup network when
 * the device joins the home network. The control loop keeps running on both pages; the knob sets
 * no motor speed here, and no button starts anything.
 *
 * Everything goes through system/wifi_setup.h: no radio calls here.
 */
#include "bluetooth_manager.h"
#include "config.h"
#include "menus/common.h"
#include "menus/index.h"
#include "system/wifi_setup.h"
#include "ui/graphics.h"
#include "ui/menu.h"
#include "ui/page.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include "util/name_cut.h"
#include "util/qr_small.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_Y0 10
#define LINE_PITCH 9
#define LINE_ROWS 5
#define CHAR_W 5      // of the small font
#define LINE_CHARS 25 // across the screen
#define LINE_BUF (LINE_CHARS * 4 + 1)

// A QR code: 2 pixels a module, and a margin of 3 on a white box as high as the screen. The
// largest (29 modules) fills the height exactly.
#define QR_SCALE 2
#define QR_MARGIN 3
#define QR_TEXT_MAX 48
_Static_assert(
    29 * QR_SCALE + 2 * QR_MARGIN == EOM_DISPLAY_HEIGHT,
    "the largest QR code fills the screen's height"
);

typedef enum { CODE_NONE = 0, CODE_JOIN, CODE_PAGE, CODE_DONE } code_t;

static struct {
    ws_view_t view;
    bool as_text; // name, password and addresses as text, not as QR codes
    code_t code;  // what the encoded QR code is of
    char code_text[QR_TEXT_MAX];
    qr_small_t qr;
    bool qr_ok;
} page;
static bool page_open;

static void wipe(void* p, size_t n) {
    volatile char* v = p;
    while (n--)
        *v++ = 0;
}

/* ---- drawing ---- */

static void draw_line(u8g2_t* d, int row, const char* text) {
    u8g2_DrawUTF8(d, 0, LINE_Y0 + row * LINE_PITCH, text);
}

// Text with line breaks in it, from `row` down. Returns the next free row.
static int draw_lines(u8g2_t* d, int row, const char* text) {
    char line[LINE_BUF];
    while (*text != '\0' && row < LINE_ROWS) {
        size_t n = strcspn(text, "\n");
        size_t take = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
        memcpy(line, text, take);
        line[take] = '\0';
        draw_line(d, row++, line);
        text += n;
        if (*text == '\n') text++;
    }
    return row;
}

// A network's name after `before`, cut to what a line holds.
static void draw_name(u8g2_t* d, int row, const char* before, const char* ssid) {
    char line[LINE_BUF];
    char name[LINE_BUF];
    size_t used = strlen(before);
    size_t room = used < LINE_CHARS ? LINE_CHARS - used : 0;
    name_cut(name, sizeof(name), ssid);
    // Cut by characters, not bytes: the font's are one cell each.
    size_t chars = 0, i = 0;
    while (name[i] != '\0' && chars < room) {
        i++;
        while ((name[i] & 0xc0) == 0x80)
            i++;
        chars++;
    }
    if (name[i] != '\0' && i >= 2) {
        name[i - 1] = '.';
        name[i - 2] = '.';
    }
    name[i] = '\0';
    snprintf(line, sizeof(line), "%s%s", before, name);
    draw_line(d, row, line);
}

// The setup network's name and its password, to be typed by hand: in the larger font, each under
// its label, with room for the letters that reach below the line.
static void draw_key(u8g2_t* d, int y, const char* label, const char* text) {
    u8g2_DrawUTF8(d, 0, y, label);
    u8g2_SetFont(d, UI_FONT_DEFAULT);
    u8g2_DrawUTF8(d, 0, y + LINE_PITCH, text);
    u8g2_SetFont(d, UI_FONT_SMALL);
}

static const char* failure_text(uint8_t failure) {
    switch (failure) {
    case WS_FAIL_WRONG_PASSWORD: return _("Wrong password?");
    case WS_FAIL_NEEDS_PASSWORD: return _("It needs a password.");
    case WS_FAIL_SECURITY: return _("It has no WPA2 or WPA3.");
    case WS_FAIL_NOT_FOUND: return _("Network not found.");
    default: return _("It did not work.");
    }
}

// The same in two short lines, beside a QR code.
static const char* failure_short(uint8_t failure) {
    switch (failure) {
    case WS_FAIL_WRONG_PASSWORD: return _("Wrong\npassword?");
    case WS_FAIL_NEEDS_PASSWORD: return _("It needs a\npassword.");
    case WS_FAIL_SECURITY: return _("No WPA2 or\nWPA3.");
    case WS_FAIL_NOT_FOUND: return _("Network\nnot found.");
    default: return _("It did\nnot work.");
    }
}

// Which QR code the screen shows now, if any.
static code_t code_wanted(const ws_view_t* v) {
    if (page.as_text) return CODE_NONE;
    switch (v->state) {
    case WS_WAIT_PHONE: return CODE_JOIN;
    case WS_WAIT_PAGE: return CODE_PAGE;
    case WS_FAILED:
        return v->phones == 0 ? CODE_JOIN : CODE_NONE; // the phone has gone: the way back in
    case WS_DONE: return CODE_DONE;
    default: return CODE_NONE;
    }
}

// Encoded when what it says changes, not for every frame.
static void code_refresh(void) {
    const ws_view_t* v = &page.view;
    code_t want = code_wanted(v);
    char text[QR_TEXT_MAX] = "";
    size_t n = 0;
    if (want == CODE_JOIN) n = ws_wifi_qr_text(v, text, sizeof(text));
    if (want == CODE_PAGE) n = ws_url_qr_text(WS_AP_ADDRESS, text, sizeof(text));
    if (want == CODE_DONE) n = ws_url_qr_text(v->ip, text, sizeof(text));
    if (want == page.code && strcmp(text, page.code_text) == 0) return;
    page.code = want;
    memcpy(page.code_text, text, sizeof(page.code_text));
    page.qr_ok = n > 0 && qr_small_encode(text, n, &page.qr);
    wipe(text, sizeof(text));
}

// The code on a white box at the right. Returns the box's left edge.
static int draw_qr(u8g2_t* d) {
    int side = page.qr.size * QR_SCALE;
    int box = side + 2 * QR_MARGIN;
    int x0 = EOM_DISPLAY_WIDTH - box;
    int y0 = (EOM_DISPLAY_HEIGHT - side) / 2;
    u8g2_SetDrawColor(d, 1);
    u8g2_DrawBox(d, x0, 0, box, EOM_DISPLAY_HEIGHT);
    u8g2_SetDrawColor(d, 0);
    for (int row = 0; row < page.qr.size; row++) {
        for (int col = 0; col < page.qr.size; col++) {
            if (qr_small_dark(&page.qr, col, row)) {
                u8g2_DrawBox(
                    d, x0 + QR_MARGIN + col * QR_SCALE, y0 + row * QR_SCALE, QR_SCALE, QR_SCALE
                );
            }
        }
    }
    u8g2_SetDrawColor(d, 1);
    return x0;
}

// An address beside a QR code: on one line if the column holds it, else broken after its second
// part.
static void draw_address(u8g2_t* d, int row, const char* ip, int chars) {
    if (strncmp(ip, "https://", 8) == 0) {
        draw_line(d, row++, "https://");
        ip += 8;
    }
    if ((int)strlen(ip) <= chars) {
        draw_line(d, row, ip);
        return;
    }
    const char* dot = strchr(ip, '.');
    if (dot != NULL) dot = strchr(dot + 1, '.');
    if (dot == NULL) return;
    char head[20];
    size_t n = (size_t)(dot + 1 - ip);
    if (n >= sizeof(head)) return;
    memcpy(head, ip, n);
    head[n] = '\0';
    draw_line(d, row, head);
    if (row + 1 < LINE_ROWS) draw_line(d, row + 1, dot + 1);
}

static void render_with_code(u8g2_t* d) {
    const ws_view_t* v = &page.view;
    ui_draw_button_labels(d, _("BACK"), NULL, NULL);
    ui_draw_button_disable(d, 0b011);
    // The code takes the right half: the status bar's icons and two of the labels with it.
    int x0 = draw_qr(d);
    u8g2_SetDrawColor(d, 0);
    u8g2_DrawBox(
        d,
        EOM_DISPLAY_WIDTH / 3,
        EOM_DISPLAY_HEIGHT - UI_BUTTON_HEIGHT - 1,
        x0 - EOM_DISPLAY_WIDTH / 3,
        UI_BUTTON_HEIGHT + 1
    );
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);
    u8g2_DrawUTF8(d, 0, 0, _("WiFi Setup"));

    switch (page.code) {
    case CODE_JOIN:
        if (v->state == WS_FAILED) {
            int row = draw_lines(d, 0, _("Not joined:"));
            row = draw_lines(d, row, failure_short(v->failure));
            draw_lines(d, row, _("Scan to try\nagain."));
        } else {
            draw_lines(d, 0, _("Scan with a\nphone camera\nand join.\nNo camera?\nTurn knob."));
        }
        break;
    case CODE_PAGE:
        draw_lines(d, 0, _("Phone joined.\nNo page yet?\nTap Sign in\non it, or\nscan this."));
        break;
    case CODE_DONE: {
        // An address with https:// takes a line more.
        bool https = strncmp(v->ip, "https://", 8) == 0;
        int row = draw_lines(d, 0, https ? _("On WiFi.\nScan, or:") : _("On WiFi.\nScan to open\nthe page, or:"));
        draw_address(d, row, v->ip, (x0 - 1) / CHAR_W);
        break;
    }
    default: break;
    }
}

static void setup_on_render(u8g2_t* d, void* arg) {
    const ws_view_t* v = &page.view;

    if (page.code != CODE_NONE && page.qr_ok) {
        render_with_code(d);
        return;
    }

    if (v->state == WS_DONE) {
        ui_draw_button_labels(d, _("BACK"), NULL, _("DONE"));
        ui_draw_button_disable(d, 0b010);
    } else {
        ui_draw_button_labels(d, _("BACK"), NULL, NULL);
        ui_draw_button_disable(d, 0b011);
    }
    ui_draw_status(d, _("WiFi Setup"));
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);

    switch (v->state) {
    case WS_STARTING:
        draw_line(d, 0, _("Looking for networks..."));
        if (v->bt_paused) draw_lines(d, 2, _("Bluetooth is off\nduring the setup."));
        break;
    case WS_WAIT_PHONE:
        // No camera, or a computer: the setup network by hand.
        draw_key(d, LINE_Y0, _("Join this WiFi network:"), v->ap_ssid);
        draw_key(d, LINE_Y0 + 22, _("Password, small letters:"), v->ap_pass);
        break;
    case WS_WAIT_PAGE:
        draw_lines(d, 0, _("Connected. No page yet?\nTap Sign in there, or\nopen this address:"));
        draw_line(d, 4, WS_AP_ADDRESS);
        break;
    case WS_CHOOSE:
        draw_line(d, 0, _("Phone connected."));
        draw_lines(d, v->saved[0] != '\0' ? 1 : 2, _("On the phone, choose\nyour WiFi network."));
        // One network is kept: said before anything is joined. It goes only once the new one
        // has joined.
        if (v->saved[0] != '\0') draw_name(d, 4, _("Replaces "), v->saved);
        break;
    case WS_JOINING:
        draw_line(d, 0, _("Joining"));
        draw_name(d, 1, "", v->ssid);
        draw_line(d, 3, _("Please wait..."));
        break;
    case WS_FAILED:
        if (v->phones == 0) {
            // The phone or computer has left the setup network: the way back in, by hand.
            draw_line(d, 0, failure_text(v->failure));
            draw_line(d, 1, _("Join this WiFi again:"));
            draw_line(d, 3, v->ap_ssid);
            draw_line(d, 4, v->ap_pass);
        } else {
            draw_line(d, 0, _("Could not join"));
            draw_name(d, 1, "", v->ssid);
            draw_line(d, 2, failure_text(v->failure));
            draw_line(d, 4, _("Try again on the phone."));
        }
        break;
    case WS_JOINED:
        draw_name(d, 0, _("On WiFi: "), v->ssid);
        draw_lines(d, 2, _("Saved. The setup\nnetwork closes now."));
        break;
    case WS_DONE:
        draw_name(d, 0, _("On WiFi: "), v->ssid);
        draw_lines(d, 1, _("Open the control page,\nphone on the same WiFi:"));
        // With https:// it takes two lines (draw_address), else one.
        draw_address(d, strncmp(v->ip, "https://", 8) == 0 ? 3 : 4, v->ip, EOM_DISPLAY_WIDTH / CHAR_W);
        break;
    default: break;
    }
}

/* ---- the page ---- */

static void setup_refresh(void) {
    wifi_setup_view(&page.view);
    code_refresh();
}

static void setup_on_open(void* arg) {
    memset(&page, 0, sizeof(page));
    page_open = true;
    setup_refresh();
}

static void setup_on_close(void* arg) {
    // However the page closes: the setup ends with it, its network closes, and Bluetooth goes
    // back to its setting. Its password is not left behind in this file.
    page_open = false;
    wifi_setup_end();
    wipe(&page.view, sizeof(page.view));
    wipe(page.code_text, sizeof(page.code_text));
    wipe(&page.qr, sizeof(page.qr));
    page.code = CODE_NONE;
    page.qr_ok = false;
}

// What became of Bluetooth, if the setup had turned it off and it is not on again. The words of
// the Networking menu's switch, whose check for memory this passed through too
// (bluetooth_manager_start).
static const char* bt_line(uint8_t after) {
    switch (after) {
    case WS_BT_OFF_RULE: return _("Bluetooth is off now.");
    case WS_BT_NO_MEMORY: return _("Bluetooth off:\nlow memory.");
    case WS_BT_FAILED: return _("Bluetooth off:\nstart failed.");
    default: return NULL; // as it was before the setup
    }
}

// Back to the main screen, with what there is to say.
static void setup_leave(const char* message) {
    // Closing the page ends the setup if it still runs, and Bluetooth is given back with it:
    // only then is it known what became of it.
    ui_open_page(&PAGE_EDGING_STATS, NULL);
    ws_view_t v;
    wifi_setup_view(&v);
    const char* bt = bt_line(v.bt_after);
    wipe(&v, sizeof(v));
    if (bt != NULL) {
        ui_toast("%s\n%s", message, bt);
    } else {
        ui_toast("%s", message);
    }
}

// Joined: where the control page is.
static void leave_joined(const char* ip) {
    char text[64];
    snprintf(text, sizeof(text), _("WiFi is set up.\n%s"), ip);
    setup_leave(text);
}

static ui_render_flag_t setup_on_loop(void* arg) {
    ws_view_t before = page.view;
    code_t code = page.code;
    setup_refresh();
    const ws_view_t* v = &page.view;
    if (v->state == WS_OFF) {
        // Ended by itself.
        switch (v->result) {
        case WS_RESULT_DONE:
            leave_joined(v->ip);
            break; // the control page was opened, or time passed
        case WS_RESULT_TIMEOUT: setup_leave(_("WiFi Setup ended:\nnobody came.")); break;
        case WS_RESULT_SESSION: setup_leave(_("WiFi Setup ended:\nthe motor started.")); break;
        case WS_RESULT_ERROR: setup_leave(_("WiFi Setup ended:\nits network failed.")); break;
        default: setup_leave(_("WiFi Setup ended.")); break; // Cancel on the phone
        }
        return RENDER;
    }
    // Somebody is reading the screen, not pressing anything: it stays on.
    ui_reset_idle_timer();
    if (memcmp(&before, v, sizeof(before)) == 0 && code == page.code) return NORENDER;
    return RENDER;
}

static ui_render_flag_t
setup_on_button(eom_hal_button_t button, eom_hal_button_event_t event, void* arg) {
    if (event != EOM_HAL_BUTTON_PRESS &&
        !(button == EOM_HAL_BUTTON_BACK && event == EOM_HAL_BUTTON_HOLD))
        return NORENDER;
    ws_state_t st = page.view.state;
    if (button == EOM_HAL_BUTTON_BACK ||
        (st == WS_DONE && (button == EOM_HAL_BUTTON_OK || button == EOM_HAL_BUTTON_MENU))) {
        if (st == WS_JOINED || st == WS_DONE) {
            leave_joined(page.view.ip); // its text is made before the page closes
        } else {
            setup_leave(_("WiFi Setup ended."));
        }
        return RENDER;
    }
    return NORENDER;
}

static ui_render_flag_t setup_on_encoder(int delta, void* arg) {
    // The knob turns nothing here but the way things are shown: as a QR code, or as text to type
    // (on the main screen it would set the motor speed).
    ws_state_t st = page.view.state;
    bool both = st == WS_WAIT_PHONE || st == WS_WAIT_PAGE || st == WS_DONE ||
                (st == WS_FAILED && page.view.phones == 0);
    if (!both || delta == 0) return NORENDER;
    page.as_text = !page.as_text;
    code_refresh();
    return RENDER;
}

const ui_page_t PAGE_WIFI_SETUP = {
    .title = "WiFi Setup",
    .on_open = setup_on_open,
    .on_render = setup_on_render,
    .on_loop = setup_on_loop,
    .on_close = setup_on_close,
    .on_button = setup_on_button,
    .on_encoder = setup_on_encoder,
};

bool wifi_setup_menu_start(void) {
    ws_begin_t why = wifi_setup_may_begin();
    if (why == WS_BEGUN) {
        // Bluetooth goes off for the setup (the memory is needed). Accessories are told first,
        // with the message that the Networking menu shows for it; that wait blocks this task.
        if (bluetooth_manager_has_connections()) {
            menu_stop_before_wait();
            if (!menu_disconnect_accessories()) return false; // it has said why
        }
        why = wifi_setup_begin();
    }
    switch (why) {
    case WS_BEGUN:
        ui_open_page(&PAGE_WIFI_SETUP, NULL);
        ui_close_all_menu();
        return true;
    case WS_NO_SESSION: ui_toast("%s", _("Stop the motor or\nsession first.")); break;
    case WS_NO_LOCKED: ui_toast("%s", _("Unlock the controls first.")); break;
    case WS_NO_UPDATE: ui_toast("%s", _("Not during an update.")); break;
    case WS_NO_CARD:
        ui_toast("%s", _("WiFi Setup needs the\nSD card: the network\nis saved on it."));
        break;
    case WS_NO_MEMORY: ui_toast("%s", _("WiFi Setup:\nlow memory.\nRemove a plugin.")); break;
    default: ui_toast("%s", _("Couldn't turn Bluetooth off. Try again.")); break;
    }
    return false;
}

void wifi_setup_menu_on_select(
    const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg
) {
    wifi_setup_menu_start();
}

/* ---- the offer at the first start ---- */

static void offer_on_render(u8g2_t* d, void* arg) {
    ui_draw_status(d, _("WiFi Setup"));
    ui_draw_button_labels(d, _("LATER"), NULL, _("SETUP"));
    ui_draw_button_disable(d, 0b010);
    u8g2_SetDrawColor(d, 1);
    u8g2_SetFont(d, UI_FONT_SMALL);
    u8g2_SetFontPosTop(d);
    draw_lines(d, 0, _("Set up WiFi now, from a\nphone or computer?"));
    draw_lines(d, 3, _("Later: Networking >\nWiFi Setup"));
}

static ui_render_flag_t
offer_on_button(eom_hal_button_t button, eom_hal_button_event_t event, void* arg) {
    if (event != EOM_HAL_BUTTON_PRESS) return NORENDER;
    if (button == EOM_HAL_BUTTON_BACK) {
        wifi_setup_offer_answered();
        ui_open_page(&PAGE_EDGING_STATS, NULL);
        return RENDER;
    }
    if (button == EOM_HAL_BUTTON_OK) {
        // Answered once the setup has begun: if it cannot now (too little memory), the next start asks again.
        if (wifi_setup_menu_start()) {
            wifi_setup_offer_answered();
        } else {
            ui_open_page(&PAGE_EDGING_STATS, NULL);
        }
        return RENDER;
    }
    return NORENDER;
}

static ui_render_flag_t offer_on_encoder(int delta, void* arg) {
    return NORENDER; // on the main screen the knob would set the motor speed
}

const ui_page_t PAGE_WIFI_SETUP_OFFER = {
    .title = "WiFi Setup",
    .on_render = offer_on_render,
    .on_button = offer_on_button,
    .on_encoder = offer_on_encoder,
};
