#ifndef __util__file_replace_h
#define __util__file_replace_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/**
 * Replacing a small file on the SD card so that a power cut or a pulled card at any moment leaves
 * either the old content or the new, never a file cut short. Plain stdio: covered by the native
 * tests on the computer's own disk (test/test_native/test_file_replace.c).
 *
 * file_replace_text() writes path.tmp, flushes and closes it, then removes path and renames
 * path.tmp to it (FAT cannot rename onto an existing file). What a cut leaves:
 *   - while path.tmp is written: path as it was (path.tmp is cut short and never read while path
 *     is there);
 *   - between the remove and the rename: no path, a complete path.tmp;
 *   - on a first save: no path, path.tmp perhaps cut short (it then fails to parse: as if never
 *     saved).
 * file_replace_open_read() reads path, or path.tmp if path is missing; the next save puts it in
 * place.
 */

#define FILE_REPLACE_TMP ".tmp"

typedef enum {
    FILE_REPLACE_OK,
    FILE_REPLACE_NO_PATH,      // path too long or no memory
    FILE_REPLACE_OPEN_FAILED,  // no card, card full, folder could not be made
    FILE_REPLACE_WRITE_FAILED, // path is as it was; path.tmp removed
    FILE_REPLACE_RENAME_FAILED, // path.tmp is complete and is what file_replace_open_read reads
} file_replace_result_t;

/** Replace path with len bytes of data. Makes path's folder (one level) if it is missing. */
file_replace_result_t file_replace_text(const char* path, const char* data, size_t len);

/** fopen(path, "r"), or of path.tmp when path does not exist. NULL if neither opens. */
FILE* file_replace_open_read(const char* path);

const char* file_replace_name(file_replace_result_t result);

#ifdef __cplusplus
}
#endif

#endif
