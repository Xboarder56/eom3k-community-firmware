#ifndef __util__sd_jobs_h
#define __util__sd_jobs_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * The queue of the SD-card writer (system/sd_writer.c): files the control loop asks to have
 * written, which the writer's task writes. Kept apart so that it has no device dependencies and
 * is covered by the native tests (test/test_native/test_sd_jobs.c). No locking here: the writer
 * calls these under its lock, and they never allocate, free or wait.
 *
 * Rules:
 * - Jobs run in the order they were put, one at a time.
 * - A job for a path that already has a job waiting (not yet taken) replaces that one in its
 *   place: the latest content wins and a burst of saves of one file is one write. The replaced
 *   job is handed back for the caller to free outside the lock.
 * - A job being written (taken) is never replaced: a new one for its path waits behind it.
 * - With all SD_JOBS_SLOTS waiting, a new job for another path is refused; the caller frees it and
 *   tells the user.
 */

#define SD_JOBS_SLOTS 4

typedef enum {
    // Replace a text file: written to path.tmp, then put in place (util/file_replace.h).
    SD_JOB_TEXT,
    // A screenshot: data is a copy of the display's frame buffer (util/bmp_mono.h).
    SD_JOB_SCREENSHOT,
} sd_job_kind_t;

typedef struct {
    sd_job_kind_t kind;
    char* path;  // heap, owned by the job
    void* data;  // heap, owned by the job
    size_t len;  // bytes of data
    uint8_t tile_width, tile_height; // SD_JOB_SCREENSHOT: the frame buffer's size in 8x8 tiles
    // Shown when the job has ended (static strings, or NULL for none).
    const char* ok_message;
    const char* fail_message;
} sd_job_t;

typedef struct {
    sd_job_t slot[SD_JOBS_SLOTS];
    size_t head;  // the oldest waiting job
    size_t count; // waiting jobs
} sd_jobs_t;

typedef enum {
    SD_JOBS_ADDED,
    SD_JOBS_REPLACED, // *replaced holds the job it took the place of
    SD_JOBS_FULL,     // nothing changed
} sd_jobs_put_t;

void sd_jobs_init(sd_jobs_t* q);

sd_jobs_put_t sd_jobs_put(sd_jobs_t* q, const sd_job_t* job, sd_job_t* replaced);

/** Takes the oldest waiting job into *job. False if none waits. */
bool sd_jobs_take(sd_jobs_t* q, sd_job_t* job);

#ifdef __cplusplus
}
#endif

#endif
