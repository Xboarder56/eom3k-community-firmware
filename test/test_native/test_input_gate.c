/* Input from before a stop (util/input_gate.h, used by ui.c). */
#include "util/input_gate.h"
#include "unity.h"

enum { OK = 1, STOP = 2, BACK = 4 };

void test_input_gate_turn_before_a_stop_does_not_count(void) {
    input_gate_t gate = { 0 };
    input_gate_polled(&gate, 5, 0);
    TEST_ASSERT_FALSE(input_gate_turn_is_old(&gate, 5));
    // A client's stop, or the watchdog's, came in since the inputs were last read.
    TEST_ASSERT_TRUE(input_gate_turn_is_old(&gate, 6));
    input_gate_polled(&gate, 6, 0);
    TEST_ASSERT_FALSE(input_gate_turn_is_old(&gate, 6));
    // The count starts over.
    input_gate_polled(&gate, UINT32_MAX, 0);
    TEST_ASSERT_TRUE(input_gate_turn_is_old(&gate, 0));
}

void test_input_gate_turn_read_with_the_stop_button_does_not_count(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, STOP, true, true));
    input_gate_stop_button(&gate);
    TEST_ASSERT_TRUE(input_gate_turn_is_old(&gate, 0));
    input_gate_polled(&gate, 0, 0);
    TEST_ASSERT_FALSE(input_gate_turn_is_old(&gate, 0));
}

void test_input_gate_a_whole_push_is_ignored(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 1, OK, true, false));
    input_gate_polled(&gate, 1, 0);
    // Another button is pressed anew: it counts, and the release of the old push still does not.
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, BACK, true, false));
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 1, OK, false, false));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, BACK, false, false));
    // The next push of the same button counts.
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, OK, true, false));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, OK, false, false));
}

void test_input_gate_a_lost_release_does_not_reach_the_next_push(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 1, OK, true, false)); // a very short tap: no release
    input_gate_polled(&gate, 1, 0);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, OK, true, false));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, OK, false, false));
}

void test_input_gate_stop_always_counts(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 7, STOP, true, true));
    input_gate_stop_button(&gate);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 8, STOP, false, true));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 9, STOP, true, true));
}

void test_input_gate_a_push_under_way_at_a_stop_is_ignored(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, OK, true, false));
    input_gate_polled(&gate, 0, OK);
    input_gate_polled(&gate, 0, OK);
    // A client's stop, and passes in which nothing is let go.
    input_gate_polled(&gate, 1, OK);
    input_gate_polled(&gate, 1, OK);
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 1, OK, false, false));
    input_gate_polled(&gate, 1, 0);
    // The next push of the same button counts again.
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, OK, true, false));
    input_gate_polled(&gate, 1, OK);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, OK, false, false));
}

void test_input_gate_stop_held_across_a_stop_counts(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, STOP, true, true));
    input_gate_stop_button(&gate);
    input_gate_polled(&gate, 1, STOP);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, STOP, false, true));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 1, STOP, true, true));
}

// STOP is a counted stop itself (orgasm_control_stop_for): what was down before it, or is read with it,
// does not count, and the first push or turn after it does.
void test_input_gate_the_stop_buttons_own_stop(void) {
    input_gate_t gate = { 0 };
    input_gate_polled(&gate, 3, 0);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 3, OK, true, false));
    input_gate_polled(&gate, 3, OK);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 3, STOP, true, true));
    input_gate_stop_button(&gate); // and the count goes to 4
    TEST_ASSERT_TRUE(input_gate_turn_is_old(&gate, 4));
    input_gate_polled(&gate, 4, OK | STOP);
    // STOP let go: that is STOP's still, on whatever screen (not a button that ends the hold).
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 4, STOP, false, true));
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 4, OK, false, false));
    input_gate_polled(&gate, 4, 0);
    TEST_ASSERT_FALSE(input_gate_turn_is_old(&gate, 4));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 4, OK, true, false));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 4, OK, false, false));
}
void test_input_gate_stop_let_go_on_another_screen(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, STOP, true, true));
    input_gate_stop_button(&gate);
    input_gate_polled(&gate, 1, STOP);
    // A menu or a page has opened meanwhile: the same button is no STOP there.
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 1, STOP, false, false));
}

// A wait of the main task: what is turned and pressed meanwhile comes with the next reading, or with the
// present one if a button's handler waited (the HAL reads the buttons first, then the knob).
void test_input_gate_wait_between_two_readings(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, BACK, true, false));
    input_gate_polled(&gate, 0, BACK);
    input_gate_wait(&gate, false, BACK);
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 0, OK, true, false));
    TEST_ASSERT_TRUE(input_gate_turn_is_old(&gate, 0));
    input_gate_polled(&gate, 0, BACK | OK);
    // The first turn after it counts, and the first push; the rest of those from before does not.
    TEST_ASSERT_FALSE(input_gate_turn_is_old(&gate, 0));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, STOP, true, false));
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 0, BACK, false, false));
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 0, OK, false, false));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, OK, true, false));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, OK, false, false));
}

void test_input_gate_wait_in_a_buttons_handler(void) {
    input_gate_t gate = { 0 };
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, OK, false, false)); // ENTER, and its row waits
    input_gate_wait(&gate, true, OK);
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 0, BACK, true, false)); // read after OK in this reading
    TEST_ASSERT_TRUE(input_gate_turn_is_old(&gate, 0));
    input_gate_polled(&gate, 0, BACK);
    TEST_ASSERT_FALSE(input_gate_turn_is_old(&gate, 0)); // the knob has been read since the wait
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 0, 8, true, false)); // read before OK: only now
    input_gate_polled(&gate, 0, BACK | 8);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, OK, true, false));
    TEST_ASSERT_TRUE(input_gate_button_is_old(&gate, 0, BACK, false, false));
}

void test_input_gate_stop_counts_right_after_a_wait(void) {
    input_gate_t gate = { 0 };
    input_gate_wait(&gate, false, STOP);
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, STOP, true, true));
    TEST_ASSERT_FALSE(input_gate_button_is_old(&gate, 0, STOP, false, true));
}
