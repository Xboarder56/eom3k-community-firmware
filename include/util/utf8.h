#ifndef __util__utf8_h
#define __util__utf8_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

/** Texts on the screen are UTF-8 (plain functions, native test: test_utf8.c). */

/**
 * The screen's fonts (the _tf ones in ui/graphics.h) have the characters up to U+00FF: Western
 * European letters, no Cyrillic, no Japanese. True if all of `text` can be shown.
 */
bool utf8_can_show(const char* text);

/** The bytes to skip to get past the first `chars` characters; the length if there are fewer. */
size_t utf8_offset(const char* text, size_t chars);

/** The number of characters. */
size_t utf8_length(const char* text);

#ifdef __cplusplus
}
#endif

#endif
