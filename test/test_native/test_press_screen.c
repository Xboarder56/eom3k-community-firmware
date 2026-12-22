/**
 * A button's release counts only on the screen it was pushed on (src/util/press_screen.c, used by
 * src/ui/ui.c).
 */
#include "../../src/util/press_screen.c"

#include <unity.h>

#define PS_BACK 0x01
#define PS_OK 0x04

static const int ps_main_page, ps_chart_page, ps_menu, ps_input;

void test_press_screen_same_screen_counts(void) {
    press_screen_t p = { 0 };
    press_screen_id_t menu = { .page = &ps_main_page, .menu = &ps_menu };
    press_screen_down(&p, PS_OK, &menu);
    TEST_ASSERT_FALSE(press_screen_changed(&p, PS_OK, &menu));
}

void test_press_screen_any_change_is_seen(void) {
    press_screen_id_t was = { .page = &ps_main_page, .menu = &ps_menu, .message = 5 };
    press_screen_id_t now[4] = { was, was, was, was };
    now[0].page = &ps_chart_page;
    now[1].menu = NULL;
    now[2].input = &ps_input;
    now[3].message = 7;
    for (int i = 0; i < 4; i++) {
        press_screen_t p = { 0 };
        press_screen_down(&p, PS_OK, &was);
        TEST_ASSERT_TRUE(press_screen_changed(&p, PS_OK, &now[i]));
        // Only that push: the next one on the new screen is normal.
        press_screen_down(&p, PS_OK, &now[i]);
        TEST_ASSERT_FALSE(press_screen_changed(&p, PS_OK, &now[i]));
    }
}

void test_press_screen_buttons_are_apart(void) {
    // BACK closes the menu; OK, pushed with it, is let go on the main screen.
    press_screen_t p = { 0 };
    press_screen_id_t menu = { .page = &ps_main_page, .menu = &ps_menu };
    press_screen_id_t page = { .page = &ps_main_page };
    press_screen_down(&p, PS_BACK, &menu);
    press_screen_down(&p, PS_OK, &menu);
    TEST_ASSERT_FALSE(press_screen_changed(&p, PS_BACK, &menu));
    press_screen_down(&p, PS_BACK, &page);
    TEST_ASSERT_TRUE(press_screen_changed(&p, PS_OK, &page));
    TEST_ASSERT_FALSE(press_screen_changed(&p, PS_BACK, &page));
}

void test_press_screen_unseen_start_counts(void) {
    press_screen_t p = { 0 };
    press_screen_id_t page = { .page = &ps_main_page };
    TEST_ASSERT_FALSE(press_screen_changed(&p, PS_OK, &page));
}
