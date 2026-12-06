#ifndef __system__sd_writer_h
#define __system__sd_writer_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Writes files the control loop asks for on a task of its own ("SDWRITE", lowest priority, started
 * when there is something to write and ended after it), so that the control loop never waits for
 * the SD card. Used for a plugin's settings saved from its menu and for the MENU+BACK screenshot.
 * The settings file has its own task (system/config_saver.h); recordings have theirs.
 *
 * The caller's data is copied; the queue holds SD_JOBS_SLOTS jobs (util/sd_jobs.h). A job for a
 * file that is still waiting replaces it (latest content wins); one for a file being written now
 * waits behind it. A full queue or no memory: the call returns false and nothing is queued.
 *
 * The result of a write is known only later: sd_writer_poll(), on the control loop, shows it on
 * the screen (ui_toast) once the job has ended. A card that hangs holds up only this task and the
 * files queued behind it.
 */

/** Replace the text file at path with text (util/file_replace.h: never left cut short). */
bool sd_writer_put_text(const char* path, const char* text, const char* fail_message);

/**
 * Save a screenshot as a 1-bit BMP at path (util/bmp_mono.h) from a copy of the frame buffer:
 * tile_width x tile_height tiles of 8 bytes. Shows ok_message or fail_message when written.
 */
bool sd_writer_put_screenshot(
    const char* path, const uint8_t* frame_buffer, uint8_t tile_width, uint8_t tile_height,
    const char* ok_message, const char* fail_message
);

/**
 * The control loop, every pass: shows the message of a job that ended, and starts the task again
 * if it could not be started (low memory), at most once a second.
 */
void sd_writer_poll(void);

/**
 * Wait until no job is waiting or being written, at most timeout_ms. True if none is. For a
 * restart; not on the control loop.
 */
bool sd_writer_flush(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif
