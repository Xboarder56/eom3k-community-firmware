/**
 * The 1-bit BMP screenshot (src/util/bmp_mono.c): the header, and where a pixel of the u8g2 frame
 * buffer (display driven turned by 180 degrees) lands in the file.
 */
#include "../../src/util/bmp_mono.c"

#include <string.h>
#include <unity.h>

static uint32_t le32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

void test_bmp_mono_header(void) {
    uint8_t h[BMP_MONO_HEADER_BYTES];
    bmp_mono_header(h, 128, 64);
    TEST_ASSERT_EQUAL_UINT8('B', h[0]);
    TEST_ASSERT_EQUAL_UINT8('M', h[1]);
    TEST_ASSERT_EQUAL_UINT32(62 + 16 * 64, le32(h + 2));
    TEST_ASSERT_EQUAL_UINT32(62, le32(h + 10));
    TEST_ASSERT_EQUAL_UINT32(40, le32(h + 14));
    TEST_ASSERT_EQUAL_UINT32(128, le32(h + 18));
    TEST_ASSERT_EQUAL_UINT32(64, le32(h + 22));
    TEST_ASSERT_EQUAL_UINT8(1, h[28]); // bits per pixel
    TEST_ASSERT_EQUAL_UINT32(2, le32(h + 46));
    // Palette: 0 black, 1 white.
    TEST_ASSERT_EQUAL_UINT32(0, le32(h + 54));
    TEST_ASSERT_EQUAL_UINT32(0x00ffffff, le32(h + 58));
    TEST_ASSERT_EQUAL_size_t(16, bmp_mono_row_bytes(128));
    TEST_ASSERT_EQUAL_size_t(4, bmp_mono_row_bytes(8));
    TEST_ASSERT_EQUAL_size_t(8, bmp_mono_row_bytes(33));
}

void test_bmp_mono_pixels_land_upright(void) {
    // 128 x 64: 16 x 8 tiles. Buffer pixel (x, y) is byte (y / 8) * 128 + x, bit y % 8.
    static uint8_t fb[16 * 8 * 8];
    uint8_t row[16];
    memset(fb, 0, sizeof(fb));
    // Buffer pixel (0, 0) is the picture's bottom-right pixel (turned by 180 degrees): file row 0
    // (the bottom row), last column.
    fb[0] |= 1;
    // Buffer pixel (127, 63) is the picture's top-left: file row 63, first column.
    fb[7 * 128 + 127] |= 0x80;
    // Buffer pixel (10, 20): picture (117, 43), file row 20, column 117.
    fb[2 * 128 + 10] |= 1 << 4;

    bmp_mono_row(row, fb, 16, 8, 0);
    TEST_ASSERT_EQUAL_UINT8(0x01, row[15]);
    for (int i = 0; i < 15; i++) TEST_ASSERT_EQUAL_UINT8(0, row[i]);

    bmp_mono_row(row, fb, 16, 8, 63);
    TEST_ASSERT_EQUAL_UINT8(0x80, row[0]);
    for (int i = 1; i < 16; i++) TEST_ASSERT_EQUAL_UINT8(0, row[i]);

    bmp_mono_row(row, fb, 16, 8, 20);
    TEST_ASSERT_EQUAL_UINT8(0x80 >> (117 % 8), row[117 / 8]);

    // Past the last row: blank.
    memset(row, 0xaa, sizeof(row));
    bmp_mono_row(row, fb, 16, 8, 64);
    for (int i = 0; i < 16; i++) TEST_ASSERT_EQUAL_UINT8(0, row[i]);
}
