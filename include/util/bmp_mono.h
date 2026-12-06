#ifndef __util__bmp_mono_h
#define __util__bmp_mono_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/**
 * A screenshot of the display as a 1-bit BMP file, built from a copy of the u8g2 frame buffer
 * (tiles of 8 x 8 pixels; each byte is a column of 8 pixels, bit 0 at the top). The display is
 * driven turned by 180 degrees, so the buffer holds the picture upside down and
 * mirrored: picture pixel (x, y) is buffer pixel (w-1-x, h-1-y), as the screenshot code before
 * 2.1.1-dev.17 read it. That code then stored the picture's top row first in a file whose rows are
 * read bottom first, so its files were upside down (from the code; not compared with a device
 * screenshot). Here the bottom row comes first. The file is written a row at a time: about 1 KB for the 128 x 64 display, where the 24-bit image of
 * earlier releases took about 48 KB of memory to make. Plain C: covered by the native tests
 * (test/test_native/test_bmp_mono.c).
 */

#define BMP_MONO_HEADER_BYTES 62

/** Bytes of one row in the file (a multiple of 4). */
size_t bmp_mono_row_bytes(unsigned width);

/** The file header for width x height pixels (black 0, white 1) into out. */
void bmp_mono_header(uint8_t out[BMP_MONO_HEADER_BYTES], unsigned width, unsigned height);

/**
 * Row `row` of the file (0 is the bottom row of the picture) into out (bmp_mono_row_bytes bytes),
 * from the frame buffer `fb` of tile_width x tile_height tiles.
 */
void bmp_mono_row(uint8_t* out, const uint8_t* fb, uint8_t tile_width, uint8_t tile_height, unsigned row);

#ifdef __cplusplus
}
#endif

#endif
