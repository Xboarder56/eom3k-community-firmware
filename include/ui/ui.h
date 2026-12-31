#ifndef __ui__ui_h
#define __ui__ui_h

#ifdef __cplusplus
extern "C" {
#endif

// @todo At some point, we can possibly expand the history to a linked list of menu states/args.
#define UI_MENU_HISTORY_DEPTH 10

#include "ui/input.h"
#include "ui/menu.h"
#include "ui/page.h"

void ui_init(void);
void ui_tick(void);
void ui_redraw_all(void);
void ui_send_buffer(void);

void ui_open_page(const ui_page_t* page, void* arg);

void ui_open_menu(const ui_menu_t* menu, void* arg);
void ui_reenter_menu(void);
void ui_close_menu(void);
void ui_close_all_menu(void);

void ui_open_input(const ui_input_t* input, void* arg);
void ui_close_input(void);

void ui_close_all(void);
/** The menu is open, or under the open one (in the menu history). */
bool ui_menu_is_open(const ui_menu_t* menu);
/** The input is open. */
bool ui_input_is_open(const ui_input_t* input);
/** The screen is off, fading out or showing the screensaver (screen_timeout_seconds). Any task. */
bool ui_has_timed_out(void);
void ui_reset_idle_timer(void);
/**
 * The device's motor stop button (MID on the Edging Stats page): the stop that WebSocket "stop" makes
 * (orgasm_control_stop_for): manual mode, motor 0, and plugins kept from the motor until the user does
 * something else. Called with every event of the push: it stops as the button goes down, and again on
 * the PRESS or HOLD only if something runs by then (started meanwhile).
 * Two quick presses also end an automatic recording (util/double_stop.h), after the second stop.
 * @return true if it wrote the stop.
 */
bool ui_stop_button(eom_hal_button_event_t event);
/**
 * ui_stop_button() ended a running session since the last call (then cleared). Read by the main loop,
 * which reports it as EVT_USER_STOP "button". Main task.
 */
bool ui_take_stop_button(void);
/** The main loop has just read the knob and the buttons (eom_hal_tick). */
void ui_inputs_polled(void);
/** The main task is about to wait: what is turned or pressed until it is over does nothing. Main task. */
void ui_inputs_wait(void);

#ifdef __cplusplus
}
#endif

#endif
