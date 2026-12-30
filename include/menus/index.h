#ifndef __menus__index_h
#define __menus__index_h

#include "ui/menu.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Register your menus here.
 */

extern const ui_menu_t MAIN_MENU;
extern const ui_menu_t EDGING_SETTINGS_MENU;
extern const ui_menu_t ORGASM_SETTINGS_MENU;
extern const ui_menu_t UI_SETTINGS_MENU;
extern const ui_menu_t USER_PROFILES_MENU;
extern const ui_menu_t NETWORKING_MENU;
extern const ui_menu_t UPDATE_MENU;
extern const ui_menu_t ACCESSORY_PORT_MENU;
extern const ui_menu_t BLUETOOTH_SCAN_MENU;
// Networking > Phone Link (menus/phone_link_menu.c).
extern const ui_menu_t PHONE_LINK_MENU;
// Networking > WiFi Setup (menus/wifi_setup_menu.c): begins the setup and opens its page, or says
// why not. Main task.
bool wifi_setup_menu_start(void);
void wifi_setup_menu_on_select(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg);
// Main Menu > Format SD Card (menus/sd_format_menu.c): opens its page, or says why not. Main task.
void sd_format_menu_on_select(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg);
extern const ui_menu_t CONNECTED_ACCESSORIES_MENU;
extern const ui_menu_t UI_LANGUAGE_MENU;
extern const ui_menu_t PLUGIN_SETTINGS_MENU;
/**
 * Closes every menu and input if the plugin settings menus (whose items hold the plugins) are
 * open, before a plugin is replaced. Main task. @return true if it closed them.
 */
bool plugin_settings_menu_close(void);

extern const ui_menu_t EDGING_MODE_MENU;

// Re-opens Main Menu > Edging Settings after the "Calibrate Limit" page (edging_settings_menu.c).
void edging_settings_menu_return(bool on_arousal_limit);
// Adds Arousal Limit, [Motor Max Speed], [Calibrate Limit] and Cooldown Delay to a menu, in this
// order; `rows` is a mask of the EDGING_ROW_* in brackets (edging_settings_menu.c).
#define EDGING_ROW_MOTOR_MAX_SPEED (1u << 0)
#define EDGING_ROW_CALIBRATE_LIMIT (1u << 1)
void edging_settings_add_session_rows(const ui_menu_t* m, unsigned rows);

#ifdef __cplusplus
}
#endif

#endif
