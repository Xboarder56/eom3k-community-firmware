#ifndef __update_session_h
#define __update_session_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * What every firmware update does around the update itself, whoever asked for it: the Update menu
 * (menus/update_menu.c) or the web page (api/firmware.c). Main task only; it blocks it, for up to
 * about 13 s while toys disconnect.
 */

typedef enum {
    UPDATE_BY_NOBODY = 0,
    UPDATE_BY_MENU,
    UPDATE_BY_WEB,
    UPDATE_BY_FORMAT, // no update: Format SD Card (menus/sd_format_menu.c), which needs the same quiet
} update_session_owner_t;

typedef enum {
    UPDATE_PREPARED = 0,
    // Update mode is off again, or never was on:
    UPDATE_REFUSED,        // `refuse` said no
    UPDATE_TOY_CONNECTED,  // a toy would not disconnect
    UPDATE_BUSY,           // background work did not end, or another update is prepared already
    // Update mode is on until update_session_end():
    UPDATE_ACCESSORY_NO_ANSWER, // a wired accessory did not answer its stop, for the first time
    UPDATE_ACCESSORY_FAILED,    // a wired accessory did not take its stop
    UPDATE_RECORDING_SAVING,    // the recording was stopped and is still being saved
} update_prepared_t;

/**
 * Stops the motor and any session, disconnects the toys, enters update mode (from then on nothing
 * can start the motor, update_mode.h), stops wired accessories and the recording, and pauses
 * Bluetooth for its memory. After one of the last three results it can be called again.
 *
 * `refuse`, or NULL: asked before anything is stopped, again after the toys are gone and once more
 * when update mode is on, before the motor is touched. When it returns true the update does not
 * start and what runs goes on: an update asked for from the web page never ends a session.
 */
update_prepared_t update_session_prepare(update_session_owner_t who, bool (*refuse)(void));

/** Is update mode on for `who`? */
bool update_session_is(update_session_owner_t who);

/** Ends update mode, if it is on for `who`: Bluetooth starts again, plugins hear the mode. */
void update_session_end(update_session_owner_t who);

/** After an update: lets the settings be saved, closes the web clients, restarts. */
void update_session_restart(void);

#ifdef __cplusplus
}
#endif

#endif
