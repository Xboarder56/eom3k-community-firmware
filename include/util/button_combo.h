#ifndef __util__button_combo_h
#define __util__button_combo_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * A button that has been down together with another one is no hold of its own (src/ui/ui.c; plain
 * data so the native tests can run it: test_button_combo.c).
 *
 * Holding a button does what pressing it does in menus and inputs. BACK and OK held together for
 * 5 s unlock the controls: letting go of one of them early must not leave the other as a hold that
 * saves or goes back.
 */
typedef struct {
    uint8_t buttons; // down now, and down together with another button at some time since
} button_combo_t;

/** A button (its bit) goes down. down: the buttons that are down (it may be missing). */
void button_combo_down(button_combo_t* c, uint8_t button, uint8_t down);

/** The button has been part of a combination since it went down. */
bool button_combo_has(const button_combo_t* c, uint8_t button);

/** Forgets buttons that are up again. Called every UI tick, after the button events. */
void button_combo_tick(button_combo_t* c, uint8_t down);

#ifdef __cplusplus
}
#endif

#endif
