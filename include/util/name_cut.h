#ifndef __util__name_cut_h
#define __util__name_cut_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

/** The longest plugin name getState reports (plugins, pluginControlBy), in bytes. */
#define NAME_CUT_PLUGIN_MAX 32

/**
 * Copy at most out_size - 1 bytes of in to out, always terminated. A cut is never made inside a
 * UTF-8 character: the copy ends before the character that does not fit whole, so the text stays
 * fit for a JSON reply (a WebSocket text frame must be valid UTF-8). NULL in gives "". Returns
 * the length copied. Plain data, for the native tests (test_name_cut.c).
 */
size_t name_cut(char* out, size_t out_size, const char* in);

#ifdef __cplusplus
}
#endif

#endif
