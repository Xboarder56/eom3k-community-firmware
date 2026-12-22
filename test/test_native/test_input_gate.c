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
