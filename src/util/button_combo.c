#include "util/button_combo.h"

void button_combo_down(button_combo_t* c, uint8_t button, uint8_t down) {
    uint8_t others = down & (uint8_t)~button;
    c->buttons &= (uint8_t)~button;
    if (others != 0) c->buttons |= button | others;
}

bool button_combo_has(const button_combo_t* c, uint8_t button) {
    return (c->buttons & button) != 0;
}

void button_combo_tick(button_combo_t* c, uint8_t down) {
    c->buttons &= down;
}
