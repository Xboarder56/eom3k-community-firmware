/** The OLED's lit and dimmed brightness commands (src/util/oled_level.c). */
#include "../../src/util/oled_level.c"

#include <unity.h>

void test_oled_level_lit_restores_u8g2_init_values(void) {
    uint8_t c[OLED_LEVEL_CMD_BYTES];
    TEST_ASSERT_EQUAL(6, oled_level_commands(OLED_LEVEL_LIT, c));
    const uint8_t want[] = { 0x81, 0xFF, 0xD9, 0xF1, 0xDB, 0x40 };
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, c, 6);
}

void test_oled_level_dim_lowers_contrast_precharge_and_vcomh(void) {
    uint8_t c[OLED_LEVEL_CMD_BYTES];
    TEST_ASSERT_EQUAL(6, oled_level_commands(OLED_LEVEL_DIM, c));
    const uint8_t want[] = { 0x81, 0x00, 0xD9, 0x11, 0xDB, 0x00 };
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, c, 6);
    // Both pre-charge phases stay valid (1 to 15 clocks; 0 is invalid on the SSD1306).
    TEST_ASSERT_TRUE((c[3] & 0x0F) >= 1 && (c[3] >> 4) >= 1);
    // VCOMH: only 0x00, 0x20, 0x30 (and u8g2's 0x40) are levels the panel knows.
    TEST_ASSERT_EQUAL_UINT8(0, c[5] & 0x8F);
}
