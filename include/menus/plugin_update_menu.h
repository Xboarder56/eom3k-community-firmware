#ifndef __menus__plugin_update_menu_h
#define __menus__plugin_update_menu_h

#ifdef __cplusplus
extern "C" {
#endif

#include "ui/menu.h"

/**
 * Update > Update Plugins (menus/plugin_update_menu.c): a row of the Update menu, which it then uses
 * for what it finds. Unlike Check for Updates it never ends a session or a recording: it says so and
 * does nothing.
 */
void plugin_update_menu_select(
    const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg
);

/** The Update menu closes: frees what was found. */
void plugin_update_menu_close(void);

#ifdef __cplusplus
}
#endif

#endif
