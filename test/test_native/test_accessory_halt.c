/**
 * When a wired accessory that does not answer holds up an update (include/util/accessory_halt.h).
 */
#include "util/accessory_halt.h"

#include <unity.h>

void test_accessory_halt(void) {
    accessory_halt_state_t s = { 0 };
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_OK, accessory_halt_note(&s, 0x69, true, true));
    // There, but the halt did not go out: refused every time.
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_FAILED, accessory_halt_note(&s, 0x69, false, true));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_FAILED, accessory_halt_note(&s, 0x69, false, true));

    // Unplugged: refused once, for each accessory of its own.
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_NO_ANSWER, accessory_halt_note(&s, 0x69, true, false));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_NO_ANSWER, accessory_halt_note(&s, 0x4D, false, false));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_OK, accessory_halt_note(&s, 0x69, true, false));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_OK, accessory_halt_note(&s, 0x4D, false, false));

    // It answered in between, or a speed was sent since: refused once again.
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_OK, accessory_halt_note(&s, 0x69, true, true));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_NO_ANSWER, accessory_halt_note(&s, 0x69, true, false));
    accessory_halt_forget(&s);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_NO_ANSWER, accessory_halt_note(&s, 0x69, true, false));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_HALT_NO_ANSWER, accessory_halt_note(&s, 0x4D, true, false));
}
