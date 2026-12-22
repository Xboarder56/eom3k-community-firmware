#ifndef __util__card_watch_h
#define __util__card_watch_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * Whether the SD card that was there at power-on still answers (system/sd_card_watch.h). Kept
 * apart so that it has no device dependencies and is covered by the native tests
 * (test/test_native/test_card_watch.c). The caller holds one lock around every call.
 */
typedef struct {
    bool gone;  // the card did not answer when it was last used
    bool shown; // `gone` as the screen shows it
} card_watch_t;

/**
 * Whether this errno, from reading a file, says that the card does not answer; "no such file",
 * "disk full" and "no memory" do not.
 */
bool card_watch_no_answer(int err);

/** The card was used: `gone` after a failure that was the card not answering, false otherwise. */
void card_watch_note(card_watch_t* cw, bool gone);

/** True once per change; `gone` in cw is then what to show. */
bool card_watch_changed(card_watch_t* cw);

#ifdef __cplusplus
}
#endif

#endif
