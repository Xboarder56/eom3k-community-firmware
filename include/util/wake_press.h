#ifndef __util__wake_press_h
#define __util__wake_press_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * A button press that wakes the screen only wakes it (src/ui/ui.c; plain data so the native tests
 * can run it: test_wake_press.c).
 *
 * While the screen is dimmed, off or showing the screensaver, a press only wakes it: no knob mark,
 * no menu, no toast dismissed, no other action. The HAL sends DOWN when a button goes down, then
 * PRESS (released within half a second) or HOLD (still down after half a second). The DOWN wakes
 * the screen, so by the time the PRESS comes the screen is on again: the whole press is swallowed,
 * not only the event that woke the screen. The next press is a normal press, however soon it
 * comes (a quick second click after a waking click writes a knob mark).
 *
 * A button that goes down while the one that woke the screen is still held is part of the same grab
 * and is swallowed too: MENU and AUTO caught together on a dark main screen must not start automatic
 * mode.
 *
 * The motor stop (MID on the main screen) is never swallowed: it stops the motor with the screen
 * off too.
 */

// What the HAL sends for one button (eom_hal_button_event_t, in its order).
typedef enum {
    WAKE_EVENT_PRESS = 0,
    WAKE_EVENT_HOLD = 1,
    WAKE_EVENT_DOWN = 2,
} wake_event_t;

// A swallowed press whose PRESS or HOLD never came is forgotten this long after it began, once the
// button is up: a lost event must not swallow the next real press. Longer than a HOLD (500 ms).
#define WAKE_PRESS_FORGET_MS 1000u

typedef struct {
    uint8_t buttons;  // buttons (eom_hal_button_t bits) whose press is being swallowed
    uint8_t waking;   // buttons that woke the screen and are still down
    uint32_t since_ms; // when the last of them went down
} wake_press_t;

#define WAKE_PRESS_INIT { 0, 0, 0 }

/**
 * One button event.
 *
 * @param button     the button's bit
 * @param event      the event
 * @param screen_off the screen was dimmed, off or showing the screensaver before this event
 * @param exempt     never swallowed (the motor stop)
 * @param now_ms     the time
 * @return true if the event is swallowed: it does nothing but wake the screen.
 */
bool wake_press_swallow(
    wake_press_t* w, uint8_t button, wake_event_t event, bool screen_off, bool exempt, uint32_t now_ms
);

/**
 * Forgets the buttons that woke the screen once they are up, and a swallowed press whose button is up and which began WAKE_PRESS_FORGET_MS ago or more.
 * Called every UI tick.
 *
 * @param buttons_down the buttons down now (eom_hal_get_button_state())
 */
void wake_press_tick(wake_press_t* w, uint8_t buttons_down, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
