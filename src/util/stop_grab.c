#include "util/stop_grab.h"

bool stop_grab_swallow(
    stop_grab_t* g, uint8_t button, stop_grab_event_t event, bool is_stop, uint8_t down
) {
    if (is_stop) {
        if (event == STOP_GRAB_DOWN) {
            g->stop = button;
            g->ignore = down & (uint8_t)~button;
        }
        return false;
    }
    if (button == g->stop) return false;

    if (event == STOP_GRAB_DOWN && (g->stop & down)) g->ignore |= button;
    if (!(g->ignore & button)) return false;
    if (event == STOP_GRAB_END) g->ignore &= (uint8_t)~button;
    return true;
}

void stop_grab_tick(stop_grab_t* g, uint8_t down) {
    g->stop &= down;
    g->ignore &= down;
}
