#ifndef __system__sd_display_bus_h
#define __system__sd_display_bus_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * The OLED is on the SD card's SPI bus (eom-hal display.c: both on HSPI). The SD driver holds the
 * bus for the whole of each card command, the card's busy time included: about 1 ms for a read,
 * a few for a write, hundreds of milliseconds on a slow card. A screen update in that time
 * would wait for it, and with it the main loop and the control step.
 *
 * So every command to the card is sent under a lock, whoever sends it: a wrapper around the driver's
 * sdspi_host_do_transaction takes it, and nothing else does for the card. It is held for one card
 * command or one frame (2 ms) at a time. FatFs lets one task at a time use the card, so the web
 * server's task, which runs every client's stop, waits here for one frame at most.
 *
 * Three tasks write in the background: the recording's writer (data_logger.c), the settings saver
 * (config_saver.c, config_save_to_sd) and the SD writer (sd_writer.c). One of them at a time has a
 * file under way, from sd_display_bus_writing(true) to (false); the others wait for it. Meanwhile:
 * - The screen only tries the lock. If it is taken, the update or the contrast change is kept and
 *   tried again in the next pass of the main loop, which does not wait.
 * - A save is hundreds of commands one right after the other, and the screen would hardly ever find
 *   the lock free. So the writer pauses between two commands when the screen waits, until the frame
 *   is out: a few ticks, and not again for a while (sd_display_bus.c).
 * - It does not pause while anybody waits for it: a task that needs a lock it holds (the file
 *   system's), a client's command (configSave, recordingStop, or any other: a stop may be queued
 *   behind it), a restart that waits for the last save, another writer for more than a second (a
 *   recording's rows wait in memory). Nor on a slow card, where those rows have no time to spare: one
 *   that took 0.1 s for a command within the last 20 s. The screen then stands still until the file is
 *   written, as it did for every save before.
 *
 * At other times the card is used by a task that others wait for: the main task itself (menus), the
 * web server's (logList, logGet, pluginInstall), the plugin task, a client's console command. Those do
 * not pause; the screen waits for their command, two ticks at most, and else tries again in the
 * next pass.
 */

/**
 * The priority of every task that writes to the card in the background; all of them on core 0. One above the
 * idle priority: the SD driver waits for an interrupt at every 512 bytes, and a task of the idle priority goes
 * on after it only 10 to 20 ms later, as ESP-IDF's idle task does not yield to its equals (doc/IDF61.md,
 * "Tasks and cores"). Below all of the network's tasks there, and not on the control loop's core.
 */
#define SD_WRITER_PRIORITY (tskIDLE_PRIORITY + 1)

/** Once, at start-up, before anything can write to the card (main.c, before storage_init()). */
void sd_display_bus_init(void);

/**
 * true: the calling task begins to write a file in the background, once no other does; false: it is
 * done. Not nested. Never on the main loop or on the web server's task: it waits for a whole file.
 */
void sd_display_bus_writing(bool begins);

/**
 * true: somebody begins to wait for the card or for a background writer, false: no longer. Calls of
 * several tasks can overlap; the writers do not pause for the screen from the first to the last.
 */
void sd_display_bus_hurry(bool begins);

/**
 * true: from here on only the calling task reaches the card, until it calls this with false: it formats
 * the card (system/sd_format.h). A command of any other task fails at once and is not sent, so that nothing of
 * the old file system is written over the new one. Call it between sd_display_bus_writing(true) and
 * (false). The pauses for the screen are made whoever waits and however slow the card is: nobody
 * else gets anything from it, and a screen that stands still would look like a crash.
 */
void sd_display_bus_only_me(bool begins);

/** The screen: true if it may use the bus now; then call sd_display_bus_unlock_display(). */
bool sd_display_bus_try_lock_for_display(void);
void sd_display_bus_unlock_display(void);

#ifdef __cplusplus
}
#endif

#endif
