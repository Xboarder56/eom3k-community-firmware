/**
 * Menu history ring indexes (include/ui/menu_history.h): going back from slot 0 after the history
 * has wrapped must land on the last slot, also with a 32-bit size_t as on the ESP32.
 */
#include "../../include/ui/menu_history.h"

#include <stdint.h>
#include <unity.h>

void test_menu_history_back_from_slot_0_wraps_to_the_last(void) {
    TEST_ASSERT_EQUAL_UINT(9, menu_history_prev(0, 10));
    TEST_ASSERT_EQUAL_UINT(0, menu_history_prev(1, 10));
    TEST_ASSERT_EQUAL_UINT(8, menu_history_prev(9, 10));
    // What the former (depth - 1) % 10 gave at 0 with a 32-bit size_t.
    TEST_ASSERT_EQUAL_UINT(5, (uint32_t)(UINT32_MAX % 10));
}

void test_menu_history_forward_wraps_to_slot_0(void) {
    TEST_ASSERT_EQUAL_UINT(1, menu_history_next(0, 10, 1));
    TEST_ASSERT_EQUAL_UINT(0, menu_history_next(9, 10, 1));
    TEST_ASSERT_EQUAL_UINT(1, menu_history_next(9, 10, 2));
}

void test_menu_history_back_then_forward_is_the_same_slot(void) {
    for (size_t i = 0; i < 10; i++) {
        TEST_ASSERT_EQUAL_UINT(i, menu_history_next(menu_history_prev(i, 10), 10, 1));
    }
}
