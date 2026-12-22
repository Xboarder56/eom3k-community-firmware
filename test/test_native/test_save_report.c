/**
 * When a failed settings save is shown (src/util/save_report.c, used by src/config_defs.c).
 */
#include "../../src/util/save_report.c"

#include <unity.h>

void test_save_report_good_save_shows_nothing(void) {
    save_report_t r = { 0 };
    save_report_promise(&r);
    TEST_ASSERT_FALSE(save_report_ended(&r, true));
    TEST_ASSERT_FALSE(save_report_ended(&r, true));
}

void test_save_report_every_broken_promise_is_shown(void) {
    save_report_t r = { 0 };
    for (int i = 0; i < 3; i++) {
        save_report_promise(&r);
        TEST_ASSERT_TRUE(save_report_ended(&r, false));
    }
}

void test_save_report_knob_saves_show_the_first_failure_only(void) {
    save_report_t r = { 0 };
    TEST_ASSERT_TRUE(save_report_ended(&r, false));
    TEST_ASSERT_FALSE(save_report_ended(&r, false));
    TEST_ASSERT_FALSE(save_report_ended(&r, false));
    // A menu in between is told.
    save_report_promise(&r);
    TEST_ASSERT_TRUE(save_report_ended(&r, false));
    // Saves work again, then fail again: shown again.
    TEST_ASSERT_FALSE(save_report_ended(&r, true));
    TEST_ASSERT_TRUE(save_report_ended(&r, false));
}
