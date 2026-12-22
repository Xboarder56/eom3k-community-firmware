#ifndef __util__press_screen_h
#define __util__press_screen_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * The release of a button counts only on the screen it was pushed on (src/ui/ui.c; plain data so
 * the native tests can run it: test_press_screen.c).
 *
 * Most buttons act when they are let go (PRESS) or after half a second (HOLD). If the screen has
 * changed since the button went down, that event was not meant for the new one: BACK and OK pushed
 * together in a menu closed the menu with BACK, and the release of OK then started automatic mode
 * on the main screen. The same goes for a message that came up meanwhile, which was closed unseen.
 */

/** What is on the screen: compared only. message: 0 without one (ui_toast_get_id()). */
typedef struct {
    const void* page;
    const void* menu;
    const void* input;
    uint32_t message;
} press_screen_id_t;

#define PRESS_SCREEN_BUTTONS 8 // bits of the button mask

typedef struct {
    uint8_t known; // buttons whose push has been seen from its start
    press_screen_id_t screen[PRESS_SCREEN_BUTTONS];
} press_screen_t;

/** A button (its bit) goes down with this on the screen. */
void press_screen_down(press_screen_t* p, uint8_t button, const press_screen_id_t* now);

/**
 * PRESS or HOLD, the last event of a push.
 *
 * @return true if the screen has changed since the button went down: the event is ignored. False if
 *         it has not, or if the start of the push was not seen.
 */
bool press_screen_changed(press_screen_t* p, uint8_t button, const press_screen_id_t* now);

#ifdef __cplusplus
}
#endif

#endif
