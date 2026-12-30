#ifndef __util__input_gate_h
#define __util__input_gate_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * What was turned or pressed before a stop must not start the motor after it.
 *
 * The knob and the buttons are read once a pass of the main loop. While something holds the loop up (a
 * card, a connection), a turn waits, and it may be handled after a stop that came later, from a client,
 * the watchdog or the STOP button itself. So input that is read in the same pass as a stop, or in the
 * first pass after it, does not count, and neither does the rest of a push that began then or was under
 * way when the stop came: MANUAL let go after a client's stop would start automatic mode. STOP itself
 * always counts.
 *
 * The same for a wait of the main task (connecting a toy, searching the accessory port, joining a Wi-Fi):
 * what is turned or pressed meanwhile is read after it, all at once, and the screen may be another one.
 * The HAL reads the buttons first, then the knob. So after a wait in a button's handler (a menu) the turns
 * come in the same reading, buttons in that one or the next; after one outside (a client's) all come in the
 * next. Main task; header only, so the native tests use it as it is (ui.c).
 */
typedef struct {
    uint32_t stops;   // orgasm_control_stop_count() when the inputs were last read
    bool stop_button; // the STOP button was among those being read now
    uint8_t buttons;  // went down before a stop or a wait
    // So many readings, the present one included, may have what was turned and pressed during a wait.
    uint8_t waited_turns, waited_buttons;
} input_gate_t;

/** All inputs of this pass have been handled. `down`: the buttons down now. */
static inline void input_gate_polled(input_gate_t* gate, uint32_t stops, uint8_t down) {
    if (stops != gate->stops) gate->buttons |= down;
    gate->stops = stops;
    gate->stop_button = false;
    if (gate->waited_turns > 0) gate->waited_turns--;
    if (gate->waited_buttons > 0) gate->waited_buttons--;
}

/** The main task is about to wait. `reading`: in the handler of an input. `down`: the buttons down now. */
static inline void input_gate_wait(input_gate_t* gate, bool reading, uint8_t down) {
    gate->buttons |= down;
    gate->waited_turns = 1;
    gate->waited_buttons = reading ? 2 : 1;
}

/** The STOP button was pressed. */
static inline void input_gate_stop_button(input_gate_t* gate) {
    gate->stop_button = true;
}

static inline bool input_gate_before_stop(const input_gate_t* gate, uint32_t stops) {
    return gate->stop_button || stops != gate->stops;
}

/** @return true if a turn read now may be older than a stop, or from during a wait: ignore it. */
static inline bool input_gate_turn_is_old(const input_gate_t* gate, uint32_t stops) {
    return input_gate_before_stop(gate, stops) || gate->waited_turns > 0;
}

/** The same for an event of a button (one bit): `down` when it goes down, else what follows. */
static inline bool
input_gate_button_is_old(input_gate_t* gate, uint32_t stops, uint8_t button, bool down, bool is_stop) {
    bool old = input_gate_before_stop(gate, stops) || gate->waited_buttons > 0 ||
               (!down && (gate->buttons & button) != 0);
    gate->buttons &= (uint8_t)~button;
    if (is_stop) return false;
    if (old && down) gate->buttons |= button;
    return old;
}

#ifdef __cplusplus
}
#endif

#endif
