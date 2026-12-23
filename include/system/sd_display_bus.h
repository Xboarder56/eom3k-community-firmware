#ifndef __system__sd_display_bus_h
#define __system__sd_display_bus_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * The OLED is on the SD card's SPI bus (eom-hal display.c: both on HSPI). The SD driver holds the
 * bus for the whole of each card command, the card's busy time included: about 1 ms for a read,
 * some 36 ms for many writes, hundreds of milliseconds on a slow card. A screen update in that time
 * would wait for it, and with it the main loop and the control step.
 *
 * So every command to the card is sent under a lock, whoever sends it: a wrapper around the driver's
 * sdspi_host_do_transaction takes it, nobody else does it for the card. The screen waits for it two
 * ticks at most, and not at all for a background writer (below); if it does not get it, the update or
 * the contrast change is kept and tried again in the next pass of the main loop. Nobody holds the lock
 * for longer than one card command or one frame (2 ms), so the web server's task, which runs every
 * client's stop, waits here for one frame at most (FatFs lets one task at a time use the card).
 *
 * A save is hundreds of commands, one right after the other, and the screen would hardly ever find
 * the lock free in between. So the tasks that write in the background (RECWRITER in data_logger.c,
 * CFGSAVE in config_saver.c, SDWRITE in sd_writer.c) pause between two commands when the screen
 * waits, until the frame is out: a few ticks, and not again for a while (sd_display_bus.c).
 *
 * They do not pause while anybody waits for them: a task that needs a lock they hold (the file
 * system's), a client's command (configSave, recordingStop, or a logGet that needs the card: a stop
 * may be queued behind it), a restart that waits for the last save. The screen then stands still
 * for as long as they write.
 *
 * Every other task that uses the card does not pause either, since others wait for it: the main
 * task, the web server's, the plugin task, a console command from a client.
 */

/** Once, at start-up, before anything can write to the card (main.c, before storage_init()). */
void sd_display_bus_init(void);

/** The calling task writes files in the background: from here on it pauses for the screen. */
void sd_display_bus_background_writer(void);

/**
 * true: somebody begins to wait for the card or for a writer, false: no longer. Calls can overlap;
 * the writers do not pause for the screen from the first to the last.
 */
void sd_display_bus_hurry(bool begins);

/** The screen: true if it may use the bus now; then call sd_display_bus_unlock_display(). */
bool sd_display_bus_try_lock_for_display(void);
void sd_display_bus_unlock_display(void);

#ifdef __cplusplus
}
#endif

#endif
