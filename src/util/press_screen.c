#include "util/press_screen.h"

void press_screen_down(press_screen_t* p, uint8_t button, const press_screen_id_t* now) {
    for (int i = 0; i < PRESS_SCREEN_BUTTONS; i++) {
        if (button & (1u << i)) p->screen[i] = *now;
    }
    p->known |= button;
}

bool press_screen_changed(press_screen_t* p, uint8_t button, const press_screen_id_t* now) {
    bool changed = false;
    for (int i = 0; i < PRESS_SCREEN_BUTTONS; i++) {
        if (!(button & p->known & (1u << i))) continue;
        const press_screen_id_t* then = &p->screen[i];
        if (then->page != now->page || then->menu != now->menu || then->input != now->input ||
            then->message != now->message) {
            changed = true;
        }
    }
    p->known &= (uint8_t)~button;
    return changed;
}
