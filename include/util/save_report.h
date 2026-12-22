#ifndef __util__save_report_h
#define __util__save_report_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * When to say on the screen that the settings could not be saved (src/config_defs.c; plain data so
 * the native tests can run it: test_save_report.c).
 *
 * The settings file is written by a task of its own, after a menu has already said "Saved!". A
 * failure is reported whenever a menu said so, and once when saves begin to fail. Not each time
 * for the others: in automatic mode every turn of the knob saves the Arousal Limit, and a message
 * after each would take the knob away from someone who is turning the limit down.
 */
typedef struct {
    bool promised; // the screen said "Saved!" and no save has ended since
    bool failing;  // the last save failed
} save_report_t;

/** The screen says "Saved!" for a save that has only been asked for. */
void save_report_promise(save_report_t* r);

/** A save of a change has ended. Returns true if its failure is to be shown. */
bool save_report_ended(save_report_t* r, bool ok);

#ifdef __cplusplus
}
#endif

#endif
