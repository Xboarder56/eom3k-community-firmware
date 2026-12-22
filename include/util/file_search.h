#ifndef __util__file_search_h
#define __util__file_search_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * Whether `text` (1 to 100 characters) stands anywhere in the file. The file is read in pieces of
 * 256 bytes on the stack: for a look at a file that may be too large to read whole.
 */
bool file_contains(const char* path, const char* text);

#ifdef __cplusplus
}
#endif

#endif
