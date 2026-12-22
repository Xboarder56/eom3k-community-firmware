/**
 * A press that wakes the screen only wakes it (src/util/wake_press.c, used by src/ui/ui.c). The
 * HAL sends DOWN, then PRESS or HOLD, for one push of a button.
 */
#include "../../src/util/wake_press.c"

#include <unity.h>

#define MENU 0x08 // EOM_HAL_BUTTON_MENU, the knob
#define BACK 0x01
#define MID 0x02

static bool ev(wake_press_t* w, uint8_t b, wake_event_t e, bool off, uint32_t t) {
    return wake_press_swallow(w, b, e, off, false, t);
}

void test_wake_press_click_on_a_dark_screen_is_swallowed_whole(void) {
    // The owner's repro: screen off, one click of the knob. The DOWN wakes the screen; the PRESS
    // comes with the screen on and must not reach the page (it would write a knob mark).
    wake_press_t w = WAKE_PRESS_INIT;
    TEST_ASSERT_TRUE(ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000));
    TEST_ASSERT_TRUE(ev(&w, MENU, WAKE_EVENT_PRESS, false, 1150));
    TEST_ASSERT_EQUAL_UINT8(0, w.buttons);
}

void test_wake_press_second_click_counts(void) {
    // A quick second click (0.2 s later, as the owner clicks) is a normal click: it writes a mark.
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000);
    ev(&w, MENU, WAKE_EVENT_PRESS, false, 1100);
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_DOWN, false, 1200));
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_PRESS, false, 1300));
}

void test_wake_press_hold_from_dark_opens_nothing(void) {
    wake_press_t w = WAKE_PRESS_INIT;
    TEST_ASSERT_TRUE(ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000));
    TEST_ASSERT_TRUE(ev(&w, MENU, WAKE_EVENT_HOLD, false, 1500));
    TEST_ASSERT_EQUAL_UINT8(0, w.buttons);
    // The next hold opens the menu.
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_DOWN, false, 3000));
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_HOLD, false, 3500));
}

void test_wake_press_without_down_is_swallowed_alone(void) {
    // A PRESS that wakes the screen by itself (no DOWN seen) is the whole press: nothing is left
    // to swallow, and the next press is normal.
    wake_press_t w = WAKE_PRESS_INIT;
    TEST_ASSERT_TRUE(ev(&w, BACK, WAKE_EVENT_PRESS, true, 1000));
    TEST_ASSERT_EQUAL_UINT8(0, w.buttons);
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_DOWN, false, 1100));
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_PRESS, false, 1200));
}

void test_wake_press_on_an_active_screen_passes(void) {
    wake_press_t w = WAKE_PRESS_INIT;
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_DOWN, false, 1000));
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_PRESS, false, 1100));
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_HOLD, false, 1600));
}

void test_wake_press_stop_is_never_swallowed(void) {
    wake_press_t w = WAKE_PRESS_INIT;
    TEST_ASSERT_FALSE(wake_press_swallow(&w, MID, WAKE_EVENT_DOWN, true, true, 1000));
    TEST_ASSERT_FALSE(wake_press_swallow(&w, MID, WAKE_EVENT_PRESS, false, true, 1100));
    TEST_ASSERT_EQUAL_UINT8(0, w.buttons);
}

void test_wake_press_buttons_caught_with_it_are_swallowed(void) {
    // Another button that goes down while the waking one is held is the same grab: on a dark main
    // screen the release of AUTO, caught with MENU, started automatic mode. (Until 2.1.3 it counted
    // as a normal press.)
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000);
    wake_press_tick(&w, MENU, 1010);
    TEST_ASSERT_TRUE(ev(&w, BACK, WAKE_EVENT_DOWN, false, 1050));
    wake_press_tick(&w, MENU | BACK, 1060);
    // The waking one is let go first.
    TEST_ASSERT_TRUE(ev(&w, MENU, WAKE_EVENT_PRESS, false, 1100));
    wake_press_tick(&w, BACK, 1110);
    TEST_ASSERT_TRUE(ev(&w, BACK, WAKE_EVENT_PRESS, false, 1200));
    // The next push is a normal one.
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_DOWN, false, 1300));
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_PRESS, false, 1400));
}

void test_wake_press_caught_also_after_its_hold(void) {
    // The HOLD ends the waking press's events, not the grab: the button is still down.
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000);
    ev(&w, MENU, WAKE_EVENT_HOLD, false, 1500);
    wake_press_tick(&w, MENU, 2500);
    TEST_ASSERT_TRUE(ev(&w, BACK, WAKE_EVENT_DOWN, false, 2600));
    TEST_ASSERT_TRUE(ev(&w, BACK, WAKE_EVENT_HOLD, false, 3100));
    // Once the waking button is up, another one counts at once.
    wake_press_tick(&w, 0, 3200);
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_DOWN, false, 3210));
}

void test_wake_press_other_button_after_a_short_tap_counts(void) {
    // A tap too short for a PRESS wakes the screen; the button is up when the other goes down.
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000);
    wake_press_tick(&w, 0, 1010);
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_DOWN, false, 1100));
    TEST_ASSERT_FALSE(ev(&w, BACK, WAKE_EVENT_PRESS, false, 1200));
}

void test_wake_press_stop_caught_with_it_still_stops(void) {
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000);
    TEST_ASSERT_FALSE(wake_press_swallow(&w, MID, WAKE_EVENT_DOWN, false, true, 1050));
    TEST_ASSERT_FALSE(wake_press_swallow(&w, MID, WAKE_EVENT_PRESS, false, true, 1200));
}

void test_wake_press_lost_end_is_forgotten_once_up(void) {
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 1000);
    // Still down, or not long enough: kept.
    wake_press_tick(&w, 0, 1000 + WAKE_PRESS_FORGET_MS - 1);
    TEST_ASSERT_EQUAL_UINT8(MENU, w.buttons);
    wake_press_tick(&w, MENU, 1000 + WAKE_PRESS_FORGET_MS + 500);
    TEST_ASSERT_EQUAL_UINT8(MENU, w.buttons);
    // Up and old: forgotten, so the next click is normal.
    wake_press_tick(&w, 0, 1000 + WAKE_PRESS_FORGET_MS);
    TEST_ASSERT_EQUAL_UINT8(0, w.buttons);
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_DOWN, false, 3000));
    TEST_ASSERT_FALSE(ev(&w, MENU, WAKE_EVENT_PRESS, false, 3100));
}

void test_wake_press_tick_is_right_across_the_clock_wrap(void) {
    wake_press_t w = WAKE_PRESS_INIT;
    ev(&w, MENU, WAKE_EVENT_DOWN, true, 0xFFFFFF00u);
    wake_press_tick(&w, 0, 0x00000010u); // 272 ms later
    TEST_ASSERT_EQUAL_UINT8(MENU, w.buttons);
    wake_press_tick(&w, 0, 0xFFFFFF00u + WAKE_PRESS_FORGET_MS);
    TEST_ASSERT_EQUAL_UINT8(0, w.buttons);
}
