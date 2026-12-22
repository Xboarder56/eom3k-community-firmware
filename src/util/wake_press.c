#include "util/wake_press.h"

bool wake_press_swallow(
    wake_press_t* w, uint8_t button, wake_event_t event, bool screen_off, bool exempt, uint32_t now_ms
) {
    bool ends_press = event == WAKE_EVENT_PRESS || event == WAKE_EVENT_HOLD;

    // Let go (after a HOLD it is still down; wake_press_tick sees it go up).
    if (event == WAKE_EVENT_PRESS) w->waking &= (uint8_t)~button;

    if (exempt) {
        w->buttons &= (uint8_t)~button;
        return false;
    }

    // The rest of a press that woke the screen: swallowed up to its PRESS or HOLD.
    if (w->buttons & button) {
        if (ends_press) w->buttons &= (uint8_t)~button;
        return true;
    }

    if (!screen_off) {
        // Down while the button that woke the screen is still held: the same grab, all of it.
        if (event != WAKE_EVENT_DOWN || !(w->waking & (uint8_t)~button)) return false;
        w->buttons |= button;
        w->since_ms = now_ms;
        return true;
    }

    // A DOWN wakes the screen: its PRESS or HOLD is still to come. A PRESS or HOLD that wakes it
    // (no DOWN was seen) is the whole press.
    if (event == WAKE_EVENT_DOWN) {
        w->buttons |= button;
        w->waking |= button;
        w->since_ms = now_ms;
    }
    return true;
}

void wake_press_tick(wake_press_t* w, uint8_t buttons_down, uint32_t now_ms) {
    w->waking &= buttons_down;
    if (w->buttons == 0 || now_ms - w->since_ms < WAKE_PRESS_FORGET_MS) return;
    w->buttons &= buttons_down;
}
