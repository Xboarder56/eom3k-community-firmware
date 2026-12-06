#ifndef __ui__screenshot_h
#define __ui__screenshot_h

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Save a screenshot as a 1-bit BMP file (util/bmp_mono.h).
 *
 * @param filename Absolute path of the file, written now on the calling task (not the control
 * loop). NULL: a name with the date and time is made, and the file is written later by the SD
 * writer's task (system/sd_writer.h), which shows "Screenshot saved." or "Screenshot failed."
 * when done; for the control loop.
 * @return size_t Bytes written (with NULL: the size it will have once written); 0 if nothing was
 * written or queued (no card, no memory, queue full, write error).
 */
size_t ui_screenshot_save(const char* filename);

/**
 * @brief Save a screenshot to a temporary file and write out the generated filename as above.
 *
 * @param filename Destination pointer to filename buffer
 * @param len maximum write size of the buffer
 * @return size_t As ui_screenshot_save.
 */
size_t ui_screenshot_save_p(char* filename, size_t len);

#ifdef __cplusplus
}
#endif

#endif
