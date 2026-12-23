#ifndef __util__log_reader_h
#define __util__log_reader_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * A recording read piece by piece (logGet): the file stays open from one piece to the next. Opened
 * anew for each, the card was read 17 times for 2 KB with 30 recordings on it, and 44 times with
 * 100 (the folder is searched from its start, twice); kept open, once.
 *
 * Only for speed: every request says which file and where, and gets the same bytes whether the
 * file was still open or not. One task uses it.
 */
#define LOG_READER_PATH_MAX 96

// How long a file nobody asks for stays open. A client asks for the next piece at once.
#define LOG_READER_IDLE_MS 2000

typedef struct {
    int fd; // -1: none
    uint32_t size;
    uint32_t at; // where the next read of the file starts
    int64_t used_ms;
    char path[LOG_READER_PATH_MAX];
} log_reader_t;

#define LOG_READER_INIT { .fd = -1 }

typedef enum {
    LOG_READER_OK,
    LOG_READER_NOT_FOUND,
    LOG_READER_PAST_END, // the offset; r->size is the file's
    LOG_READER_FAILED,
} log_reader_result_t;

/**
 * Up to *len bytes from offset into buf; *len becomes how many there are. Opens the file if it is
 * not the open one. Closes it at its last piece and on any error.
 */
log_reader_result_t log_reader_read(
    log_reader_t* r, const char* path, uint32_t offset, void* buf, uint32_t* len, int64_t now_ms
);

void log_reader_close(log_reader_t* r);

/** Open, and not used for LOG_READER_IDLE_MS. */
bool log_reader_idle(const log_reader_t* r, int64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
