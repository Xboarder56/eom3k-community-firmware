/**
 * A button that was down together with another is no hold of its own (src/util/button_combo.c, used
 * by src/ui/ui.c).
 */
#include "../../src/util/button_combo.c"

#include <unity.h>

#define BC_BACK 0x01
#define BC_OK 0x04

void test_button_combo_alone_is_a_hold(void) {
    button_combo_t c = { 0 };
    button_combo_down(&c, BC_OK, BC_OK);
    button_combo_tick(&c, BC_OK);
    TEST_ASSERT_FALSE(button_combo_has(&c, BC_OK));
}

void test_button_combo_stays_after_the_other_is_let_go(void) {
    // BACK first, then OK; BACK is let go before OK has been down for half a second.
    button_combo_t c = { 0 };
    button_combo_down(&c, BC_BACK, 0);
    button_combo_tick(&c, BC_BACK);
    button_combo_down(&c, BC_OK, BC_BACK);
    TEST_ASSERT_TRUE(button_combo_has(&c, BC_BACK));
    button_combo_tick(&c, BC_OK);
    TEST_ASSERT_TRUE(button_combo_has(&c, BC_OK));
    TEST_ASSERT_FALSE(button_combo_has(&c, BC_BACK));
}

void test_button_combo_next_push_is_new(void) {
    button_combo_t c = { 0 };
    button_combo_down(&c, BC_BACK, 0);
    button_combo_down(&c, BC_OK, BC_BACK);
    button_combo_tick(&c, 0);
    button_combo_down(&c, BC_OK, 0);
    TEST_ASSERT_FALSE(button_combo_has(&c, BC_OK));
    // Also if no tick came between letting go and the next push.
    button_combo_down(&c, BC_BACK, BC_OK);
    button_combo_down(&c, BC_OK, 0);
    TEST_ASSERT_FALSE(button_combo_has(&c, BC_OK));
}
