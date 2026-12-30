/**
 * STOP pressed twice, quickly, ends an automatic recording (include/util/double_stop.h, used by
 * ui_stop_button in src/ui/ui.c). The tests play the main loop: a pass every 10 ms.
 */
#include "util/double_stop.h"

#include <unity.h>

static double_stop_t d;
static uint32_t now;

static void start(uint32_t at) {
    d = (double_stop_t){ 0 };
    now = at;
}

static void pass_ms(uint32_t ms, bool down) {
    for (uint32_t t = 0; t < ms; t += 10) {
        now += 10;
        double_stop_tick(&d, down, now);
    }
}

// Down for `held`, then up for `up`. Returns whether it was the second press of two.
static bool push(uint32_t held, uint32_t up) {
    bool second = double_stop_down(&d, now);
    double_stop_tick(&d, true, now);
    pass_ms(held - 10, true);
    pass_ms(up + 10, false);
    return second;
}

void test_double_stop_two_quick_presses(void) {
    for (uint32_t apart = 150; apart <= DOUBLE_STOP_WINDOW_MS; apart += 50) {
        start(5000);
        TEST_ASSERT_FALSE(push(80, apart - 80));
        TEST_ASSERT_TRUE(push(80, 100));
    }
}

void test_double_stop_a_later_press_is_a_first_one(void) {
    start(5000);
    TEST_ASSERT_FALSE(push(80, DOUBLE_STOP_WINDOW_MS - 80 + 10));
    TEST_ASSERT_FALSE(push(80, 300)); // too late, but the first of the next two
    TEST_ASSERT_TRUE(push(80, 300));
    TEST_ASSERT_FALSE(push(80, 300)); // the third press of three is a first one again
    TEST_ASSERT_TRUE(push(80, 300));
}

void test_double_stop_a_bounce_is_no_second_press(void) {
    // As the button goes down, and as it comes up after a short and a long push.
    for (uint32_t held = 20; held <= 900; held += 40) {
        for (uint32_t up = 10; up < DOUBLE_STOP_UP_MS - 10; up += 10) {
            start(5000);
            TEST_ASSERT_FALSE(push(held, up));
            TEST_ASSERT_FALSE(push(20, up));
            TEST_ASSERT_FALSE(push(20, 100));
            // The real second press still counts, from the first DOWN on.
            // `now` before push() moves it: C leaves open which argument of a call is worked out first.
            bool in_time = now - 5000 <= DOUBLE_STOP_WINDOW_MS;
            TEST_ASSERT_EQUAL(in_time, push(80, 100));
        }
    }
}

void test_double_stop_one_long_push_is_one_press(void) {
    start(5000);
    TEST_ASSERT_FALSE(push(5000, 10)); // and a bounce at its end
    TEST_ASSERT_FALSE(push(20, 300));
    // A first press held a little, then a second within the second.
    start(5000);
    TEST_ASSERT_FALSE(push(700, 150));
    TEST_ASSERT_TRUE(push(80, 100));
}

void test_double_stop_across_the_clock_wrap(void) {
    for (uint32_t before = 0; before <= 400; before += 50) {
        start(0u - before);
        TEST_ASSERT_FALSE(push(80, 200));
        TEST_ASSERT_TRUE(push(80, 200));
        start(0u - before);
        TEST_ASSERT_FALSE(push(80, 20)); // a bounce
        TEST_ASSERT_FALSE(push(80, 1100));
        TEST_ASSERT_FALSE(push(80, 200)); // too late
    }
    // A press that is long over does not count when the clock comes to the same time again.
    start(5000);
    TEST_ASSERT_FALSE(push(80, 1500));
    now = 5300;
    TEST_ASSERT_FALSE(push(80, 200));
    // The very first press, at any time.
    start(0);
    TEST_ASSERT_FALSE(push(80, 200));
}
