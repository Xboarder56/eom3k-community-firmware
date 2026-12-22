#include "util/utf8.h"

static bool starts_char(char c) {
    return ((unsigned char)c & 0xC0) != 0x80;
}

bool utf8_can_show(const char* text) {
    // U+0080 to U+00FF begin with 0xC2 or 0xC3; anything higher begins with a larger byte.
    for (; *text != '\0'; text++) {
        if (starts_char(*text) && (unsigned char)*text > 0xC3) return false;
    }
    return true;
}

size_t utf8_offset(const char* text, size_t chars) {
    size_t i = 0;
    while (text[i] != '\0') {
        if (starts_char(text[i]) && chars-- == 0) break;
        i++;
    }
    return i;
}

size_t utf8_length(const char* text) {
    size_t n = 0;
    for (; *text != '\0'; text++) n += starts_char(*text);
    return n;
}
