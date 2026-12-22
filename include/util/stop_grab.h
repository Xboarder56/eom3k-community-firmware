#ifndef __util__stop_grab_h
#define __util__stop_grab_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Other buttons caught together with STOP do nothing (src/ui/ui.c; plain data so the native tests
 * can run it: test_stop_grab.c).
 *
 * STOP is grabbed in a hurry, and a thumb can take the button next to it along. STOP stops the
 * motor as it goes down and leaves the device in manual mode, so the release of AUTO/MANUAL a
 * moment later used to start automatic mode again. Every button that is down when STOP goes down,
 * or goes down while STOP is held, is ignored until it has been let go. The next push of it is a
 * normal one.
 */

typedef enum {
    STOP_GRAB_DOWN,
    STOP_GRAB_END, // PRESS or HOLD: the last event of a push
} stop_grab_event_t;

typedef struct {
    uint8_t stop;   // the stop button's bit while it is held, else 0
    uint8_t ignore; // buttons whose push is ignored
} stop_grab_t;

#define STOP_GRAB_INIT { 0, 0 }

/**
 * One button event.
 *
 * @param button  the button's bit
 * @param is_stop the button is the motor stop now (MID on the main screen)
 * @param down    the buttons that are down (the one going down may be missing)
 * @return true if the event is ignored. Never for the stop button.
 */
bool stop_grab_swallow(
    stop_grab_t* g, uint8_t button, stop_grab_event_t event, bool is_stop, uint8_t down
);

/** Forgets buttons that are up again. Called every UI tick, after the button events. */
void stop_grab_tick(stop_grab_t* g, uint8_t down);

#ifdef __cplusplus
}
#endif

#endif
