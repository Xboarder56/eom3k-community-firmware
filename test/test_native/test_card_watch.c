/** Noticing that the SD card was taken out (src/util/card_watch.c). */
#include "../../src/util/card_watch.c"

#include <stddef.h>
#include <unity.h>

void test_card_watch_only_a_card_that_does_not_answer_is_gone(void) {
    TEST_ASSERT_TRUE(card_watch_no_answer(EIO));
    TEST_ASSERT_TRUE(card_watch_no_answer(ENODEV));
    static const int other[] = { 0, ENOENT, ENOSPC, EACCES, ENOMEM, ENFILE };
    for (size_t i = 0; i < sizeof(other) / sizeof(other[0]); i++) {
        TEST_ASSERT_FALSE(card_watch_no_answer(other[i]));
    }
}

void test_card_watch_says_a_change_once(void) {
    card_watch_t cw = { 0 };
    card_watch_note(&cw, false);
    TEST_ASSERT_FALSE(card_watch_changed(&cw));
    card_watch_note(&cw, true);
    card_watch_note(&cw, true);
    TEST_ASSERT_TRUE(card_watch_changed(&cw));
    TEST_ASSERT_TRUE(cw.gone);
    TEST_ASSERT_FALSE(card_watch_changed(&cw));
    card_watch_note(&cw, true); // the next write fails too
    TEST_ASSERT_FALSE(card_watch_changed(&cw));
    card_watch_note(&cw, false);
    TEST_ASSERT_TRUE(card_watch_changed(&cw));
    TEST_ASSERT_FALSE(cw.gone);
    // Gone and back before the screen looked: nothing to say.
    card_watch_note(&cw, true);
    card_watch_note(&cw, false);
    TEST_ASSERT_FALSE(card_watch_changed(&cw));
}
