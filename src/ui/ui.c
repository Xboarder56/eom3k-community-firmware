#include "ui/ui.h"
#include "ui/menu_history.h"
#include "assets.h"
#include "config.h"
#include "data_logger.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "orgasm_control.h"
#include "system/event_manager.h"
#include "system/sd_display_bus.h"
#include "ui/control_lock.h"
#include "ui/graphics.h"
#include "ui/screenshot.h"
#include "ui/toast.h"
#include "util/button_combo.h"
#include "util/double_stop.h"
#include "util/i18n.h"
#include "util/input_gate.h"
#include "util/oled_level.h"
#include "util/press_screen.h"
#include "util/stop_grab.h"
#include "util/wake_press.h"
#include <string.h>

static const char* TAG = "UI";

static volatile struct ui_state {
    const ui_page_t* current_page;
    void* current_page_arg;

    const ui_menu_t* menu_history[UI_MENU_HISTORY_DEPTH];
    void* menu_arg_history[UI_MENU_HISTORY_DEPTH];
    size_t menu_idx_history[UI_MENU_HISTORY_DEPTH];
    size_t menu_history_depth;

    const ui_input_t* current_input;
    void* current_input_arg;

    ui_render_flag_t force_rerender;
    uint64_t last_input_ms;

    enum {
        UI_ACTIVE,
        UI_IDLE,
        UI_SCREENSAVER,
    } idle_state;
} UI;

static uint8_t _initialized = 0;

/**
 * A brightness change (lit or dimmed, util/oled_level.h) goes over the bus the SD card shares,
 * like a frame: during a command to the card it is kept and sent by ui_tick as soon as the bus is
 * free, so the main loop never waits for the card (system/sd_display_bus.h). The last one asked for
 * wins. -1: none waiting.
 */
static int8_t level_pending = -1;

static void send_level(void) {
    if (level_pending < 0 || !sd_display_bus_try_lock_for_display()) return;
    uint8_t cmds[OLED_LEVEL_CMD_BYTES];
    size_t n = oled_level_commands((oled_level_t)level_pending, cmds);
    u8x8_t* u8x8 = u8g2_GetU8x8(eom_hal_get_display_ptr());
    // As u8x8's own contrast message does: each command, then its argument (SSD1306 takes both
    // in command mode).
    u8x8_cad_StartTransfer(u8x8);
    for (size_t i = 0; i + 1 < n; i += 2) {
        u8x8_cad_SendCmd(u8x8, cmds[i]);
        u8x8_cad_SendArg(u8x8, cmds[i + 1]);
    }
    u8x8_cad_EndTransfer(u8x8);
    sd_display_bus_unlock_display();
    level_pending = -1;
}

static void set_level(oled_level_t level) {
    level_pending = (int8_t)level;
    send_level();
}

static void fade_cancel(void);

bool ui_has_timed_out(void) {
    return UI.idle_state == UI_SCREENSAVER;
}

void ui_reset_idle_timer(void) {
    UI.last_input_ms = esp_timer_get_time() / 1000UL;

    if (UI.idle_state != UI_ACTIVE) {
        // The buffer holds the fade, the black screen or the screensaver: draw the screen anew.
        if (UI.idle_state == UI_SCREENSAVER) UI.force_rerender = RENDER;
        fade_cancel();
        set_level(OLED_LEVEL_LIT);
        UI.idle_state = UI_ACTIVE;
        ui_tick();
    }
}

/**
 * MID is the motor stop: the Edging Stats page with no input and no menu open (a toast may be up).
 * Matches the page by pointer because it is the only page with a stop button.
 */
static bool is_stop_button(eom_hal_button_t button) {
    if (button != EOM_HAL_BUTTON_MID) return false;
    if (UI.current_input != NULL || UI.menu_history[UI.menu_history_depth] != NULL) return false;
    return UI.current_page == &PAGE_EDGING_STATS;
}

// Input from before a stop or from during a wait does not count (util/input_gate.h).
static input_gate_t input_gate;
static bool reading_inputs; // a handler has been called since ui_inputs_polled()

void ui_inputs_wait(void) {
    input_gate_wait(&input_gate, reading_inputs, eom_hal_get_button_state());
}

void ui_inputs_polled(void) {
    reading_inputs = false;
    input_gate_polled(&input_gate, orgasm_control_stop_count(), eom_hal_get_button_state());
}

// STOP has ended a running session; see ui_take_stop_button.
static bool stop_button_ended;

bool ui_take_stop_button(void) {
    bool ended = stop_button_ended;
    stop_button_ended = false;
    return ended;
}

// STOP twice, quickly (util/double_stop.h).
static double_stop_t double_stop;

bool ui_stop_button(eom_hal_button_event_t event) {
    input_gate_stop_button(&input_gate);
    // The HAL sends DOWN first, then PRESS (released within half a second), HOLD (still down after
    // half a second) or, for a very short tap, nothing. Only DOWN comes every time.
    bool running = orgasm_control_session_running();
    if (event != EOM_HAL_BUTTON_DOWN && !running) return false;

    // The same stop as a client's "stop". The motor first: it is off, and plugins are kept from it, when
    // this returns. They hear of it later in this pass of the main loop, so none of them can hold it up.
    orgasm_control_stop_for(OC_STOP_BUTTON);
    if (running) stop_button_ended = true;
    // The stop is done. A second quick press also ends a recording that automatic mode started.
    if (event == EOM_HAL_BUTTON_DOWN &&
        double_stop_down(&double_stop, (uint32_t)(esp_timer_get_time() / 1000))) {
        data_logger_stop_auto_recording();
    }
    return true;
}

/**
 * A toast eats every button press but the motor stop: MID still stops the motor while a toast is
 * up. Blocking (non-dismissable) toasts included: stop must always work, and stopping cannot
 * disturb the operation behind the toast.
 *
 * @return 1 if the motor was stopped.
 */
static int handle_toast_stop_button(eom_hal_button_t button, eom_hal_button_event_t event) {
    return is_stop_button(button) && ui_stop_button(event);
}

// Three filters keep a button from doing what its push was not meant for. handle_button asks them in
// this order; none ever keeps STOP from stopping the motor. Main task.
// 1. Buttons caught together with STOP: ignored (util/stop_grab.h).
static stop_grab_t stop_grab = STOP_GRAB_INIT;
// 2. Presses that woke the screen: the rest of each is swallowed (util/wake_press.h).
static wake_press_t wake_press = WAKE_PRESS_INIT;
// 3. Releases that come on another screen than the one the button went down on
//    (util/press_screen.h).
static press_screen_t press_screen;
// Buttons that have been down together with another: their HOLD is no hold (util/button_combo.h).
static button_combo_t button_combo;
_Static_assert(
    (int)EOM_HAL_BUTTON_PRESS == WAKE_EVENT_PRESS && (int)EOM_HAL_BUTTON_HOLD == WAKE_EVENT_HOLD &&
        (int)EOM_HAL_BUTTON_DOWN == WAKE_EVENT_DOWN,
    "wake_event_t follows the HAL's button events"
);

static press_screen_id_t screen_now(void) {
    return (press_screen_id_t){
        .page = UI.current_page,
        .menu = UI.menu_history[UI.menu_history_depth],
        .input = UI.current_input,
        .message = ui_toast_get_id(),
    };
}

static void handle_button(eom_hal_button_t button, eom_hal_button_event_t event) {
    ui_render_flag_t rf = PASS;
    reading_inputs = true;
    if (input_gate_button_is_old(
            &input_gate, orgasm_control_stop_count(), (uint8_t)button, event == EOM_HAL_BUTTON_DOWN,
            is_stop_button(button)
        )) {
        ui_reset_idle_timer();
        return;
    }
    press_screen_id_t screen = screen_now();
    if (event == EOM_HAL_BUTTON_DOWN) {
        press_screen_down(&press_screen, (uint8_t)button, &screen);
        button_combo_down(&button_combo, (uint8_t)button, eom_hal_get_button_state());
    }
    // Read before the wake below: dimmed, off or the screensaver.
    bool screen_off = UI.idle_state != UI_ACTIVE;
    ui_reset_idle_timer();
    u8g2_t* display = eom_hal_get_display_ptr();

    // All button input is suppressed while locked; only the BACK+OK
    // escape-hatch combo (polled continuously in control_lock_tick()) or a
    // power cycle can get out.
    if (control_lock_is_locked()) return;

    // A button caught together with STOP does nothing: it must not start the motor again.
    if (stop_grab_swallow(
            &stop_grab, (uint8_t)button,
            event == EOM_HAL_BUTTON_DOWN ? STOP_GRAB_DOWN : STOP_GRAB_END, is_stop_button(button),
            eom_hal_get_button_state()
        )) {
        return;
    }

    // A press that wakes the screen only wakes it: no knob mark, no menu, no toast dismissed, and
    // it does not count as someone at the device, who ends a stop's hold. The DOWN wakes the screen,
    // so its PRESS or HOLD is swallowed as well. The motor stop is never swallowed.
    if (wake_press_swallow(
            &wake_press, (uint8_t)button, (wake_event_t)event, screen_off, is_stop_button(button),
            (uint32_t)(esp_timer_get_time() / 1000)
        )) {
        return;
    }

    // The screen the button went down on is gone, or a message came up since: the release does
    // nothing. On the main screen that of STOP still stops the motor, but closes no message.
    if (event != EOM_HAL_BUTTON_DOWN &&
        press_screen_changed(&press_screen, (uint8_t)button, &screen)) {
        if (is_stop_button(button) && ui_stop_button(event)) UI.force_rerender = 1;
        return;
    }

    // Someone is at the device: any press but STOP ends the hold of a stop, so plugins may take
    // the motor again (doc/WebSocket.md, "stop"). Every event of the press, before anything acts
    // on it.
    orgasm_control_user_input(is_stop_button(button) ? STOP_INPUT_STOP_BUTTON : STOP_INPUT_BUTTON, 0);

    // Handle Screenshots / Debug Control (Menu + Other)
    if (event == EOM_HAL_BUTTON_HOLD) {
        uint8_t down = eom_hal_get_button_state() & (~button);

        if (down) { // Multi-Button Combo
            if (button == EOM_HAL_BUTTON_MENU) {
                if (down == EOM_HAL_BUTTON_BACK) {
                    // Written by the SD writer's task, which reports "Screenshot saved." when
                    // done; refused at once without a card or with its queue full.
                    if (ui_screenshot_save(NULL) == 0) ui_toast("%s", _("Screenshot failed."));
                }
            }

            return;
        }

        // The other button of a combination was let go early: what is left is no hold.
        if (button_combo_has(&button_combo, (uint8_t)button) && !is_stop_button(button)) return;
    }

    // Handle Toast Clearing. Other buttons only dismiss the toast; forwarding them could
    // trigger menu items unexpectedly. The motor stops are the exception: they act first, and
    // the toast is then handled as for any other press (a click or a
    // hold still dismisses a dismissable toast; a blocking toast stays).
    if (ui_toast_is_active()) {
        if (handle_toast_stop_button(button, event)) UI.force_rerender = 1;

        // Calibrate's motor check: any button going down stops it, as on the page itself.
        if (event == EOM_HAL_BUTTON_DOWN && calibrate_page_stop_if_running(button)) {
            UI.force_rerender = 1;
        }

        if (ui_toast_is_dismissable() && event != EOM_HAL_BUTTON_DOWN) {
            ui_toast_dismiss();
            UI.force_rerender = 1;
        }

        return;
    }

    // Forward to active UI
    if (UI.current_input != NULL) {
        const ui_input_t* i = UI.current_input;
        void* arg = UI.current_input_arg;
        rf = ui_input_handle_button(i, button, event, arg);
    }

    else if (UI.menu_history[UI.menu_history_depth] != NULL) {
        const ui_menu_t* m = UI.menu_history[UI.menu_history_depth];
        void* arg = UI.menu_arg_history[UI.menu_history_depth];
        rf = ui_menu_handle_button(m, button, event, arg);
    }

    else if (UI.current_page != NULL) {
        const ui_page_t* p = UI.current_page;
        void* arg = UI.current_page_arg;
        rf = ui_page_handle_button(p, button, event, arg);
    }

    if (rf == RENDER) {
        UI.force_rerender = 1;
    }
}

static void handle_encoder(int delta) {
    ui_render_flag_t rf = PASS;
    reading_inputs = true;
    bool old = input_gate_turn_is_old(&input_gate, orgasm_control_stop_count());
    ui_reset_idle_timer();

    if (old || control_lock_is_locked()) return;

    orgasm_control_user_input(STOP_INPUT_KNOB, delta);

    // Toasts always eat encoder...
    if (ui_toast_is_active()) {
        if (ui_toast_scroll(delta) == RENDER) {
            UI.force_rerender = 1;
        }

        return;
    }

    if (UI.current_input != NULL) {
        const ui_input_t* i = UI.current_input;
        void* arg = UI.current_input_arg;
        rf = ui_input_handle_encoder(i, delta, arg);
    }

    else if (UI.menu_history[UI.menu_history_depth] != NULL) {
        const ui_menu_t* m = UI.menu_history[UI.menu_history_depth];
        void* arg = UI.menu_arg_history[UI.menu_history_depth];
        rf = ui_menu_handle_encoder(m, delta, arg);
    }

    else if (UI.current_page != NULL) {
        const ui_page_t* p = UI.current_page;
        void* arg = UI.current_page_arg;
        rf = ui_page_handle_encoder(p, delta, arg);
    }

    if (rf == RENDER) UI.force_rerender = 1;
}

void ui_init(void) {
    if (_initialized) return;

    // We can't simply memset here since that's, apparently, not volatile safe.
    UI.current_page = NULL;
    UI.current_page_arg = NULL;
    UI.menu_history_depth = 0;
    UI.current_input = NULL;
    UI.force_rerender = 0;
    UI.last_input_ms = esp_timer_get_time() / 1000UL;
    UI.idle_state = UI_ACTIVE;
    // The lit level from the start, as every wake sets it (util/oled_level.h): stock firmware
    // woke to full contrast, so the screen got brighter after its first dim.
    set_level(OLED_LEVEL_LIT);

    for (int i = 0; i < UI_MENU_HISTORY_DEPTH; i++) {
        UI.menu_history[i] = NULL;
        UI.menu_arg_history[i] = NULL;
    }

    eom_hal_register_button_handler(handle_button);
    eom_hal_register_encoder_handler(handle_encoder);
    control_lock_init();
    _initialized = true;
}

void ui_open_page(const ui_page_t* p, void* arg) {
    ui_page_handle_close(UI.current_page, UI.current_page_arg);

    UI.current_page = p;
    UI.current_page_arg = arg;

    if (p != NULL) {
        ui_page_handle_open(p, arg);
        UI.force_rerender = RENDER;
    }
}

void ui_open_input(const ui_input_t* i, void* arg) {
    ui_input_handle_close(UI.current_input, UI.current_input_arg);

    UI.current_input = i;
    UI.current_input_arg = arg;

    if (i != NULL) {
        ui_input_handle_open(i, arg);
        UI.force_rerender = RENDER;
    }
}

void ui_close_input(void) {
    if (UI.current_input == NULL) return;

    ui_input_handle_close(UI.current_input, UI.current_input_arg);
    UI.current_input = NULL;
    UI.current_input_arg = NULL;
    UI.force_rerender = RENDER;
}

void ui_open_menu(const ui_menu_t* menu, void* arg) {
    size_t new_idx = menu_history_next(UI.menu_history_depth, UI_MENU_HISTORY_DEPTH, 1);
    size_t next_idx = menu_history_next(UI.menu_history_depth, UI_MENU_HISTORY_DEPTH, 2);

    // Prevent infinite menu loops
    // todo - this throws away the arg pointer, which may not be what we want here since that could
    // lead to leaks, check how this is implemented. We may not call close until we go back or
    // dispose a menu. The problem, however, is that at a certain point a lower menu MAY hold onto
    // something a higher menu wants in an arg, so if we dispose it here, it'll break higher menus.
    UI.menu_arg_history[next_idx] = NULL;
    UI.menu_history[next_idx] = NULL;

    const ui_menu_t* current = UI.menu_history[UI.menu_history_depth];

    if (current != NULL) {
        UI.menu_idx_history[UI.menu_history_depth] = ui_menu_get_idx();
        ui_menu_handle_close(current, UI.menu_arg_history[UI.menu_history_depth]);
    }

    UI.menu_history[new_idx] = menu;
    UI.menu_arg_history[new_idx] = arg;
    UI.menu_idx_history[new_idx] = 0;
    UI.menu_history_depth = new_idx;
    UI.force_rerender = RENDER;

    ui_menu_handle_open(menu, arg);
}

void ui_reenter_menu(void) {
    const ui_menu_t* current = UI.menu_history[UI.menu_history_depth];

    if (current != NULL) {
        // The cursor stays on its row, or goes to the last one if there are fewer now.
        size_t row = ui_menu_get_idx();
        UI.menu_idx_history[UI.menu_history_depth] = 0;
        ui_menu_handle_close(current, UI.menu_arg_history[UI.menu_history_depth]);
        ui_menu_handle_open(current, UI.menu_arg_history[UI.menu_history_depth]);
        while (row > 0 && ui_menu_get_nth_item(current, row) == NULL) row--;
        ui_menu_set_idx(row);
    }
}

// this will automatically go back, if it needs to.
void ui_close_menu(void) {
    size_t new_idx = menu_history_prev(UI.menu_history_depth, UI_MENU_HISTORY_DEPTH);

    const ui_menu_t* current = UI.menu_history[UI.menu_history_depth];

    if (current != NULL) {
        ui_menu_handle_close(current, UI.menu_arg_history[UI.menu_history_depth]);
    }

    UI.menu_history[UI.menu_history_depth] = NULL;
    UI.menu_arg_history[UI.menu_history_depth] = NULL;
    UI.menu_idx_history[UI.menu_history_depth] = 0;
    UI.menu_history_depth = new_idx;
    UI.force_rerender = RENDER;

    const ui_menu_t* menu = UI.menu_history[UI.menu_history_depth];

    if (menu != NULL) {
        ui_menu_handle_open(menu, UI.menu_arg_history[UI.menu_history_depth]);
        ui_menu_set_idx(UI.menu_idx_history[UI.menu_history_depth]);
    }
}

void ui_close_all_menu(void) {
    while (UI.menu_history[UI.menu_history_depth] != NULL) {
        ui_close_menu();
    }
}

void ui_close_all(void) {
    ui_close_input();
    ui_close_all_menu();
}

bool ui_menu_is_open(const ui_menu_t* menu) {
    for (size_t i = 0; i < UI_MENU_HISTORY_DEPTH; i++) {
        if (UI.menu_history[i] == menu) return true;
    }
    return false;
}

bool ui_input_is_open(const ui_input_t* input) {
    return input != NULL && UI.current_input == input;
}

/**
 * Mersenne prime hash calculation to quickly detect if the buffer ever changed.
 */
static size_t calculate_hash(const uint8_t* buf, size_t len) {
    size_t hash = 2166136261U;
    for (int i = 0; i < len; i++) {
        hash = (127 * hash) + buf[i];
    }
    return hash;
}

// Hash of the frame on the screen.
static size_t last_hash = 0;
// A finished frame is waiting in the buffer because the bus was busy (send_frame).
static bool send_pending = false;

static size_t frame_hash(u8g2_t* display) {
    size_t bufsz = 8 * u8g2_GetBufferTileHeight(display) * u8g2_GetBufferTileWidth(display);
    return calculate_hash(u8g2_GetBufferPtr(display), bufsz);
}

/**
 * Send the buffer to the screen if it differs from what is shown. During a command to the SD card,
 * which shares the bus, the frame is not sent but kept: ui_tick sends it as soon as the bus is free,
 * so the main loop never waits for the card (system/sd_display_bus.h).
 */
static void send_frame(u8g2_t* display) {
    size_t hash = frame_hash(display);
    if (hash == last_hash) {
        send_pending = false;
        return;
    }
    if (!sd_display_bus_try_lock_for_display()) {
        send_pending = true;
        return;
    }
    u8g2_SendBuffer(display);
    sd_display_bus_unlock_display();
    last_hash = hash;
    send_pending = false;
}

void ui_send_buffer(void) {
    // Render Common First
    ui_toast_render();
    send_frame(eom_hal_get_display_ptr());
}

static void render_screensaver_frame() {
    static const int pos_x_max = EOM_DISPLAY_WIDTH - 24;
    static const int pos_y_max = EOM_DISPLAY_HEIGHT - 24;
    static int16_t pos_x = 0;
    static int16_t pos_y = 0;
    static uint8_t direction = 0b11;
    static long last_frame_ms = 0;
    long millis = esp_timer_get_time() / 1000;
    u8g2_t* display = eom_hal_get_display_ptr();

    if (millis - last_frame_ms > (1000 / 20)) {
        last_frame_ms = millis;
        u8g2_ClearBuffer(display);
        pos_x += (direction & 1) ? 1 : -1;
        pos_y += (direction & 2) ? 1 : -1;

        if (pos_x >= pos_x_max || pos_x <= 0) {
            direction ^= 0b01;
        }

        if (pos_y >= pos_y_max || pos_y <= 0) {
            direction ^= 0b10;
        }

        int pressure_icon = orgasm_control_get_average_pressure() / 1024;

        u8g2_SetDrawColor(display, 1);
        u8g2_DrawBitmap(display, pos_x, pos_y, 24 / 8, 24, PLUG_ICON[pressure_icon % 4]);
        if (ui_icon_is_set(UI_ICON_RECORD)) {
            ui_draw_record_tag(
                display, EOM_DISPLAY_WIDTH - UI_RECORD_TAG_WIDTH, 0, ui_record_blink_on()
            );
        }
        ui_send_buffer();
    }
}

/**
 * The screen has timed out with the screensaver off: it stays black, except for the record symbol in
 * the top right corner while a recording runs, so that a recording is never invisible, and for the
 * message of an operation going on. Sends a frame only when one of them changes (the tag: 2 per second
 * while recording, one when it ends).
 */
// The record dot's phase in the last page frame: 1 dot, 0 ring only, -1 no recording.
static int8_t page_record_phase = -1;

static int8_t screen_off_shown; // 0 black, 1 ring with dot, 2 ring only; -1: whatever the fade left
static uint32_t screen_off_message; // the message of an operation going on, 0 for none

static void render_screen_off_frame(void) {
    u8g2_t* display = eom_hal_get_display_ptr();
    int8_t want = 0;

    if (ui_icon_is_set(UI_ICON_RECORD)) want = ui_record_blink_on() ? 1 : 2;
    uint32_t message = ui_toast_is_dismissable() ? 0 : ui_toast_get_id();
    if (want == screen_off_shown && message == screen_off_message) return;

    screen_off_shown = want;
    screen_off_message = message;
    u8g2_ClearBuffer(display);
    if (want != 0) {
        ui_draw_record_tag(display, EOM_DISPLAY_WIDTH - UI_RECORD_TAG_WIDTH, 0, want == 1);
    }
    ui_send_buffer(); // of the messages only one of an operation going on (ui_toast_render)
}

/**
 * The screen-timeout fade: four ever darker patterns over the last frame, 100 ms apart. ui_tick
 * steps it, so the main loop never waits for it; frames go through send_frame's hold-back like
 * any other. `step` counts down from FADE_STEPS: a pattern at each step above 1, the end at 1.
 * 0: no fade.
 */
enum { FADE_STEPS = 5, FADE_STEP_MS = 100 };
static struct {
    uint8_t step;
    uint32_t next_ms;
} fade;

static void fade_start(uint32_t millis) {
    fade.step = FADE_STEPS;
    fade.next_ms = millis;
}

static void fade_cancel(void) {
    fade.step = 0;
}

// One step of the fade when it is due. True while it runs: nothing else is drawn meanwhile.
static bool fade_tick(uint32_t millis) {
    if (fade.step == 0) return false;
    if ((int32_t)(millis - fade.next_ms) < 0) return true;
    if (fade.step > 1) {
        ui_draw_pattern_fill(
            eom_hal_get_display_ptr(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, fade.step - 1
        );
        ui_send_buffer();
    }
    fade.step--;
    fade.next_ms = millis + FADE_STEP_MS;
    if (fade.step != 0) return true;
    screen_off_shown = -1;
    return false;
}

enum { LOCKED_MESSAGE_MS = 5000 };
// The least time between two redraws that a page asks for itself: 25 a second. In a session the main
// screen asks at every control step, some 35 times a second, more than anybody sees. A little under
// 40 ms, as the main loop comes round every 10.
enum { PAGE_REDRAW_MS = 36 };

/**
 * While the controls are locked no button closes a message, and it would cover the main screen
 * until the unlock: it closes by itself after 5 s. Not one that belongs to an operation going on
 * (blocking), and not while the screen is off, where nobody has seen it.
 */
static void locked_message_tick(uint32_t millis) {
    static uint32_t shown_id, since_ms;
    uint32_t id = 0;
    if (control_lock_is_locked() && UI.idle_state != UI_SCREENSAVER && ui_toast_is_dismissable()) {
        id = ui_toast_get_id();
    }
    if (id != shown_id) {
        shown_id = id;
        since_ms = millis;
    } else if (id != 0 && millis - since_ms >= LOCKED_MESSAGE_MS) {
        shown_id = 0;
        ui_toast_dismiss();
        UI.force_rerender = RENDER;
    }
}

void ui_tick(void) {
    int rendered = 0;
    u8g2_t* display = eom_hal_get_display_ptr();
    uint32_t millis = esp_timer_get_time() / 1000UL;

    // A frame held back while the SD card had the bus. The buffer still holds it: drawing only
    // happens below, and always ends with ui_send_buffer.
    if (send_pending) send_frame(display);
    send_level();

    // Runs unconditionally (locked or not) so the escape hatch can never
    // itself be locked out.
    control_lock_tick();

    locked_message_tick(millis);

    // A waking press whose PRESS or HOLD never came must not swallow the next press.
    wake_press_tick(&wake_press, eom_hal_get_button_state(), millis);
    stop_grab_tick(&stop_grab, eom_hal_get_button_state());
    button_combo_tick(&button_combo, eom_hal_get_button_state());
    double_stop_tick(&double_stop, eom_hal_get_button_state() & EOM_HAL_BUTTON_MID, millis);

    // Check idle. In 32 bits like millis: in 64 bits (last_input_ms) the difference became huge
    // once millis wrapped (after 49.7 days on), and the screen dimmed again at once after every wake.
    uint32_t idle_ms = millis - (uint32_t)UI.last_input_ms;
    if (UI.idle_state == UI_ACTIVE && Config.screen_dim_seconds != 0 &&
        idle_ms > ((uint32_t)Config.screen_dim_seconds * 1000UL)) {
        UI.idle_state = UI_IDLE;
        set_level(OLED_LEVEL_DIM);
    }

    if (UI.idle_state != UI_SCREENSAVER && Config.screen_timeout_seconds != 0 &&
        idle_ms > ((uint32_t)Config.screen_timeout_seconds * 1000UL)) {
        UI.idle_state = UI_SCREENSAVER;
        set_level(OLED_LEVEL_DIM);
        fade_start(millis);
    }

    if (UI.idle_state == UI_SCREENSAVER) {
        if (fade_tick(millis)) return;
        if (Config.enable_screensaver == true) {
            render_screensaver_frame();
        } else {
            render_screen_off_frame();
        }
        return;
    }

    // Taken before anything is drawn: a redraw asked for from here on (a message from another task
    // while the frame goes out) is for the next pass, not lost.
    bool force = __atomic_exchange_n(&UI.force_rerender, NORENDER, __ATOMIC_ACQ_REL) == RENDER;

    // Reset render conditions:
    u8g2_SetDrawColor(display, 1);
    u8g2_SetFont(display, UI_FONT_DEFAULT);

    if (UI.current_input != NULL) {
        const ui_input_t* i = UI.current_input;
        void* arg = UI.current_input_arg;

        ui_render_flag_t rf = ui_input_handle_loop(i, arg);
        if (force) rf = RENDER;

        if (!rendered) {
            if (rf == RENDER) {
                u8g2_ClearBuffer(display);

                if (UI.menu_history[UI.menu_history_depth] != NULL) {
                    ui_menu_handle_render(
                        UI.menu_history[UI.menu_history_depth],
                        display,
                        UI.menu_arg_history[UI.menu_history_depth]
                    );
                } else if (UI.current_page != NULL) {
                    ui_page_handle_render(UI.current_page, display, UI.current_page_arg);
                }

                ui_input_handle_render(i, display, arg);
                ui_send_buffer();
            }

            rendered = 1;
        }
    }

    if (UI.menu_history[UI.menu_history_depth] != NULL) {
        const ui_menu_t* m = UI.menu_history[UI.menu_history_depth];
        void* arg = UI.menu_arg_history[UI.menu_history_depth];

        ui_render_flag_t rf = ui_menu_handle_loop(m, arg);
        if (force) rf = RENDER;

        if (!rendered) {
            if (rf == RENDER) {
                u8g2_ClearBuffer(display);
                ui_menu_handle_render(m, display, arg);
                ui_send_buffer();
            }

            rendered = 1;
        }
    }

    if (UI.current_page != NULL) {
        const ui_page_t* p = UI.current_page;
        void* arg = UI.current_page_arg;

        // TODO: Swap pages to take an arg, not the current page.
        ui_render_flag_t rf = p->on_loop == NULL ? NORENDER : p->on_loop(arg);
        if (force) rf = RENDER;

        // The record dot blinks by the clock, but a page redraws only when its on_loop asks: the
        // edging pages in manual mode with the motor off ask for nothing, so the dot froze until
        // the next button press. Redraw when the phase differs from the one last drawn (twice a
        // second while recording; send_frame drops frames that did not change).
        int8_t record_phase = ui_icon_is_set(UI_ICON_RECORD) ? (ui_record_blink_on() ? 1 : 0) : -1;
        bool blink = record_phase != page_record_phase;
        if (blink) rf = RENDER;

        // What the page asks for too early waits for its turn, and is then drawn as it is by then. At
        // once, as before: whatever calls ui_redraw_all() (keys, messages, symbols) and the record dot.
        static bool page_waits = false;
        static uint32_t page_drawn_ms = 0;
        if (rf == RENDER) page_waits = true;
        if (page_waits) rf = force || blink || millis - page_drawn_ms >= PAGE_REDRAW_MS ? RENDER : NORENDER;

        if (!rendered) {
            if (rf == RENDER && p->on_render != NULL) {
                u8g2_ClearBuffer(display);
                p->on_render(display, arg);
                ui_send_buffer();
                page_record_phase = record_phase;
                page_waits = false;
                page_drawn_ms = millis;
            }

            rendered = 1;
        }
    }
}

void ui_redraw_all(void) {
    UI.force_rerender = RENDER;
}