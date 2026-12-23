#ifndef __util__firmware_job_h
#define __util__firmware_job_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/firmware_image.h"

/**
 * One firmware update asked for by a web client, from the request to the restart (2.1.3). Plain data
 * and rules, no device dependencies: the native tests run it against a pretend flash, with a lost
 * connection at every piece and a power cut at every write (test_firmware_update.c). api/firmware.c
 * puts the device around it, and the lock: every function here is called with it held, except that
 * the main task runs flash->finish and flash->set_boot (firmware_job_install) without it.
 *
 *   IDLE -> PREPARING -> RECEIVING (upload) or DOWNLOADING (online) -> VERIFYING -> RESTARTING
 *                \______________\__________________________________________/
 *                                             ENDING -> IDLE
 *
 * The web server's task starts it, hands in the pieces and cancels; the main task does the rest.
 * ENDING: over without a new firmware, `result` says why; the main task has still to leave update
 * mode, and nothing else starts before it has.
 */

#define FIRMWARE_PIECE_MAX 4092 // and its offset, 4 bytes: a frame of 4096
// An upload whose client sends nothing for this long is over.
#define FIRMWARE_IDLE_MS 20000u
// The partition is erased ahead of the pieces, a step at a time: one block of the flash chip, which
// it erases in one go and several times as fast as the block's 16 sectors one after the other
// (typical chips: 0.15 s for the block, 0.045 s for each sector). An app partition begins at a
// block's beginning (the partition table tool sees to it), so a step counted from there is a block.
#define FIRMWARE_ERASE_STEP (64u * 1024u)
#define FIRMWARE_SECTOR 4096u // the least a flash chip erases

typedef enum {
    FIRMWARE_JOB_IDLE = 0,
    FIRMWARE_JOB_PREPARING,
    FIRMWARE_JOB_RECEIVING,
    FIRMWARE_JOB_DOWNLOADING,
    FIRMWARE_JOB_VERIFYING,
    FIRMWARE_JOB_RESTARTING,
    FIRMWARE_JOB_ENDING,
} firmware_job_state_t;

/** The free app partition. Each returns whether it worked. */
typedef struct {
    bool (*begin)(void* ctx, uint32_t erase); // opens it, its first `erase` bytes erased; not 0
    // Erases `len` bytes from `offset`: whole sectors, behind everything that is written.
    bool (*erase)(void* ctx, uint32_t offset, uint32_t len);
    bool (*write)(void* ctx, const uint8_t* data, size_t len); // the next bytes, into erased flash
    bool (*finish)(void* ctx);   // is what was written a whole, undamaged image? Ends the writing.
    bool (*set_boot)(void* ctx); // start from it from now on
    void (*abort)(void* ctx);    // ends the writing; the partition is not used
    void* ctx;
} firmware_flash_t;

typedef struct {
    firmware_job_state_t state;
    bool upload;
    bool taken;     // the main task is preparing
    bool open;      // flash->begin worked, and neither finish nor abort came yet
    bool cancelled; // while the main task prepares, downloads: it ends the job when it can
    uint32_t client;
    uint32_t last_ms;
    uint32_t done, size;
    uint32_t erased; // of an upload: the partition is erased from its beginning up to here
    // Why the last one ended without a new firmware: a code of the API. NULL: none did.
    const char* result;
    firmware_image_t* image; // the caller's memory, for as long as the job is not idle
} firmware_job_t;

/** Starts an upload of `image`, or an online update (NULL). false if one is under way. */
bool firmware_job_start(firmware_job_t* job, firmware_image_t* image, uint32_t client, uint32_t now_ms);

/** Main task: true once per job, when it is to be prepared. */
bool firmware_job_take(firmware_job_t* job);

/** Main task: prepared (NULL), or why not. */
void firmware_job_prepared(
    firmware_job_t* job, const firmware_flash_t* flash, const char* error, uint32_t now_ms
);

/**
 * How many bytes to erase next, when the partition is erased up to `erased` and the image has
 * `size` bytes: to the end of the block of `step` bytes that begins or goes on at `erased`, but not
 * past the end of the sector the image ends in (so never past the partition, which the image fits
 * in). 0 once all of the image's sectors are erased. From 0 on every result is a whole block but
 * the last.
 */
uint32_t firmware_job_erase_len(uint32_t erased, uint32_t size, uint32_t step);

/**
 * A piece from `client`. NULL if it was written; otherwise the error code. "bad_offset" and
 * "invalid_argument" change nothing (go on at job->done); after any other the job is over. Before a
 * piece is written that reaches past what is erased, the next FIRMWARE_ERASE_STEP is erased.
 */
const char* firmware_job_piece(
    firmware_job_t* job, const firmware_flash_t* flash, uint32_t client, uint32_t offset,
    const uint8_t* data, size_t len, uint32_t now_ms
);

/**
 * Ends it, if it can still be ended: not once the image is being verified. An upload only for the
 * client it came from. `why`: the result code. Returns whether it did.
 */
bool firmware_job_cancel(
    firmware_job_t* job, const firmware_flash_t* flash, uint32_t client, const char* why
);

/** Main task, now and then: ends an upload whose client went silent. */
void firmware_job_poll(firmware_job_t* job, const firmware_flash_t* flash, uint32_t now_ms);

/**
 * Main task, WITHOUT the lock, in state VERIFYING of an upload: nobody else touches the flash then.
 * The only place that changes what the device starts from, and only for a verified image. NULL or
 * the error code, for firmware_job_installed().
 */
const char* firmware_job_install(const firmware_flash_t* flash);

/**
 * Main task: an online update has all of its image and goes on to install it. false if it was
 * cancelled before that; from here on it cannot be.
 */
bool firmware_job_downloaded(firmware_job_t* job);

/** Main task: the new firmware is in place (NULL), or why not. Also ends an online update. */
void firmware_job_installed(firmware_job_t* job, const char* error);

/** Main task, in state ENDING: update mode is left. Another job may start. */
void firmware_job_left(firmware_job_t* job);

const char* firmware_job_state_name(firmware_job_state_t state);

#ifdef __cplusplus
}
#endif

#endif
