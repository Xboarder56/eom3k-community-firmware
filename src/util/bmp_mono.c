#include "util/bmp_mono.h"
#include <string.h>

static void _put16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void _put32(uint8_t* p, uint32_t v) {
    _put16(p, (uint16_t)v);
    _put16(p + 2, (uint16_t)(v >> 16));
}

size_t bmp_mono_row_bytes(unsigned width) {
    return ((width + 31) / 32) * 4;
}

void bmp_mono_header(uint8_t out[BMP_MONO_HEADER_BYTES], unsigned width, unsigned height) {
    uint32_t image = (uint32_t)(bmp_mono_row_bytes(width) * height);
    memset(out, 0, BMP_MONO_HEADER_BYTES);
    out[0] = 'B';
    out[1] = 'M';
    _put32(out + 2, BMP_MONO_HEADER_BYTES + image); // file size
    _put32(out + 10, BMP_MONO_HEADER_BYTES);        // pixels start here
    _put32(out + 14, 40);                           // BITMAPINFOHEADER
    _put32(out + 18, width);
    _put32(out + 22, height);                       // positive: bottom row first
    _put16(out + 26, 1);                            // planes
    _put16(out + 28, 1);                            // bits per pixel
    _put32(out + 34, image);
    _put32(out + 38, 2835);                         // 72 dpi
    _put32(out + 42, 2835);
    _put32(out + 46, 2);                            // colours in the palette
    // Palette (blue, green, red, 0): index 0 black, index 1 white.
    out[58] = out[59] = out[60] = 0xff;
}

// Pixel (x, y) of the frame buffer, as u8x8_capture_get_pixel_1 reads it.
static unsigned _pixel(const uint8_t* fb, uint8_t tile_width, unsigned x, unsigned y) {
    return (fb[(y / 8) * tile_width * 8 + x] >> (y & 7)) & 1;
}

void bmp_mono_row(uint8_t* out, const uint8_t* fb, uint8_t tile_width, uint8_t tile_height, unsigned row) {
    unsigned w = tile_width * 8u, h = tile_height * 8u;
    memset(out, 0, bmp_mono_row_bytes(w));
    if (row >= h) return;
    // Picture pixel (x, y) is frame buffer pixel (w-1-x, h-1-y); file row r is picture row h-1-r,
    // so frame buffer row r.
    for (unsigned x = 0; x < w; x++) {
        if (_pixel(fb, tile_width, w - 1 - x, row)) out[x / 8] |= (uint8_t)(0x80 >> (x & 7));
    }
}
