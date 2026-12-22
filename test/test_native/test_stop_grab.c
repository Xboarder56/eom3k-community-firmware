/**
 * Buttons caught together with STOP do nothing (src/util/stop_grab.c, used by src/ui/ui.c).
 */
#include "../../src/util/stop_grab.c"

#include <unity.h>

#define GRAB_STOP 0x02
#define GRAB_AUTO 0x04

static bool other(stop_grab_t* g, stop_grab_event_t e, uint8_t down) {
    return stop_grab_swallow(g, GRAB_AUTO, e, false, down);
}

static bool stop(stop_grab_t* g, stop_grab_event_t e, uint8_t down) {
    return stop_grab_swallow(g, GRAB_STOP, e, true, down);
}

void test_stop_grab_button_after_stop_is_ignored(void) {
    stop_grab_t g = STOP_GRAB_INIT;
    TEST_ASSERT_FALSE(stop(&g, STOP_GRAB_DOWN, 0));
    stop_grab_tick(&g, GRAB_STOP);
    TEST_ASSERT_TRUE(other(&g, STOP_GRAB_DOWN, GRAB_STOP));
    stop_grab_tick(&g, GRAB_STOP | GRAB_AUTO);
    // STOP is let go first; the other button's release must still do nothing.
    TEST_ASSERT_FALSE(stop(&g, STOP_GRAB_END, GRAB_STOP | GRAB_AUTO));
    stop_grab_tick(&g, GRAB_AUTO);
    TEST_ASSERT_TRUE(other(&g, STOP_GRAB_END, GRAB_AUTO));
}

void test_stop_grab_button_before_stop_is_ignored(void) {
    stop_grab_t g = STOP_GRAB_INIT;
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_DOWN, 0));
    stop_grab_tick(&g, GRAB_AUTO);
    TEST_ASSERT_FALSE(stop(&g, STOP_GRAB_DOWN, GRAB_AUTO));
    // Both let go in one pass of the button driver: STOP first, no tick between.
    TEST_ASSERT_FALSE(stop(&g, STOP_GRAB_END, GRAB_STOP | GRAB_AUTO));
    TEST_ASSERT_TRUE(other(&g, STOP_GRAB_END, GRAB_AUTO));
}

void test_stop_grab_next_push_counts(void) {
    stop_grab_t g = STOP_GRAB_INIT;
    stop(&g, STOP_GRAB_DOWN, GRAB_AUTO);
    stop(&g, STOP_GRAB_END, GRAB_STOP | GRAB_AUTO);
    other(&g, STOP_GRAB_END, GRAB_AUTO);
    stop_grab_tick(&g, 0);
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_DOWN, 0));
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_END, GRAB_AUTO));
    // A tap too short for a PRESS leaves nothing behind either.
    stop(&g, STOP_GRAB_DOWN, GRAB_AUTO);
    stop_grab_tick(&g, 0);
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_DOWN, 0));
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_END, GRAB_AUTO));
}

void test_stop_grab_without_stop_ignores_nothing(void) {
    // MID in a menu is no stop: other buttons work as always beside it.
    stop_grab_t g = STOP_GRAB_INIT;
    TEST_ASSERT_FALSE(stop_grab_swallow(&g, GRAB_STOP, STOP_GRAB_DOWN, false, 0));
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_DOWN, GRAB_STOP));
    TEST_ASSERT_FALSE(other(&g, STOP_GRAB_END, GRAB_STOP | GRAB_AUTO));
}
