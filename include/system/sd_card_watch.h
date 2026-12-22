#ifndef __system__sd_card_watch_h
#define __system__sd_card_watch_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * Notices that the SD card was taken out while the device runs. The HAL mounts the card at power-on
 * only and keeps its size, so eom_hal_get_sd_size_bytes() goes on saying that it is there, and
 * nothing works on a card that was put back until a restart.
 *
 * The card is not polled: each try would hold the bus it shares with the screen, for a second or
 * more once the card is gone. The tasks that write to it (settings, recordings, plugin settings and
 * screenshots) say how each write went, and after one that failed the same task reads a byte of
 * the settings file: that tells a card that does not answer from one that is full or write
 * protected. The control loop never waits for it.
 *
 * What it changes is only what is shown: the card's icon, one message, getState's sdCard. Writes
 * are still tried, and one that works again takes it back.
 */

/**
 * After using the card, on the task that used it: not the control loop, and without
 * sd_display_bus's lock. ok: it worked. Otherwise it reads from the card to see if it is there.
 */
void sd_card_watch_used(bool ok);

/** The control loop, every pass: shows a change on the screen. */
void sd_card_watch_poll(void);

/** The card did not answer when it was last used. Any task. */
bool sd_card_watch_gone(void);

/** What to show for a failed write: that the card is gone, if it is, else `otherwise`. */
const char* sd_card_watch_text(const char* otherwise);

#ifdef __cplusplus
}
#endif

#endif
