#include "util/file_search.h"
#include <stdio.h>
#include <string.h>

bool file_contains(const char* path, const char* text) {
    FILE* f = fopen(path, "r");
    if (f == NULL) return false;

    // Each piece with the end of the one before it in front, where the text may begin.
    char piece[256];
    size_t length = strlen(text), kept = 0, got;
    bool found = false;
    while (!found && (got = fread(piece + kept, 1, sizeof(piece) - 1 - kept, f)) > 0) {
        size_t end = kept + got;
        piece[end] = '\0';
        found = strstr(piece, text) != NULL;
        kept = end < length ? end : length - 1;
        memmove(piece, piece + end - kept, kept);
    }
    fclose(f);
    return found;
}
