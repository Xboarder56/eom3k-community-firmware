#include "util/name_cut.h"

#include <string.h>

size_t name_cut(char* out, size_t out_size, const char* in) {
    if (out == NULL || out_size == 0) return 0;
    size_t n = 0;
    if (in != NULL) {
        size_t len = strlen(in);
        n = len < out_size - 1 ? len : out_size - 1;
        // Cut short: step back over the continuation bytes (10xxxxxx) of the character at the
        // cut, and its first byte too, so that no part of a character is left at the end.
        if (n < len) {
            while (n > 0 && ((unsigned char)in[n] & 0xC0) == 0x80) n--;
        }
        memcpy(out, in, n);
    }
    out[n] = '\0';
    return n;
}
