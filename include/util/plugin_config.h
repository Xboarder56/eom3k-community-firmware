#ifndef __util__plugin_config_h
#define __util__plugin_config_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

/**
 * A plugin's settings over the WebSocket (pluginConfig, pluginConfigSet in src/api/plugins.c; the
 * main task's side in src/system/plugin_config_remote.c). The decisions are plain data here so the
 * native tests can run them: test_plugin_config.c.
 */

// The longest text a client may set (bytes, without the end). A longer text from the plugin's own
// file is still read and kept.
#define PLUGIN_CONFIG_TEXT_MAX 128

// The setting that turns a feature plugin on and off. Not a firmware notion: every feature plugin
// of eom-plugins declares a bool setting of this name and does nothing while it is false.
#define PLUGIN_CONFIG_ENABLED_KEY "enabled"

typedef enum {
    PLUGIN_CONFIG_OK = 0,
    PLUGIN_CONFIG_NOT_FOUND,    // no plugin of that name is loaded
    PLUGIN_CONFIG_NO_SETTINGS,  // the plugin declares no settings
    PLUGIN_CONFIG_UNKNOWN_KEY,  // the plugin declares no setting of that exact name
    PLUGIN_CONFIG_DUPLICATE,    // the same setting twice in one request
    PLUGIN_CONFIG_WRONG_TYPE,   // not a JSON true/false, whole number or text as the setting is
    PLUGIN_CONFIG_OUT_OF_RANGE, // a number outside the setting's range (plugin_config_int_range)
    PLUGIN_CONFIG_TOO_LONG,     // a text longer than PLUGIN_CONFIG_TEXT_MAX
    PLUGIN_CONFIG_LOCKED,       // the controls are locked and this is more than turning it off
    PLUGIN_CONFIG_UPDATING,     // a firmware update is running
    PLUGIN_CONFIG_NO_SD,        // no SD card: the settings could not be saved
    PLUGIN_CONFIG_SAVE_FAILED,  // the save could not be queued: nothing was changed
    PLUGIN_CONFIG_NO_MEMORY,
    PLUGIN_CONFIG_BUSY,         // the main task did not take the request in time: not carried out
    PLUGIN_CONFIG_TIMEOUT,      // taken, but not finished in time: read the settings to see
} plugin_config_result_t;

/**
 * The range a whole-number setting takes, as the device's Plugin Settings menu has it: the declared
 * min and max (the int range where one is missing), widened to include the default and the current
 * value. A plugin whose default lies outside its own range (lovense-driver once had max_level
 * default 20, max 5) would otherwise trap the setting.
 */
void plugin_config_int_range(
    bool has_min, int min, bool has_max, int max, int def, int cur, int* lo, int* hi
);

/** A JSON number that is a whole number an int holds. */
bool plugin_config_whole(double value, int* out);

/**
 * While the controls are locked, a request may change one thing only: turn the plugin off, its
 * "enabled" bool setting from true to false. A member that repeats the value the setting has is no
 * change, so a client that sends back the whole form with only the switch turned off gets through.
 *
 * @param key     the setting's name
 * @param is_bool the setting is a bool setting (and the new value a JSON true or false)
 * @param value   the new bool value (is_bool only)
 * @param changed the new value differs from the current one
 */
bool plugin_config_lock_allows(const char* key, bool is_bool, bool value, bool changed);

/**
 * Turning a plugin off while it has the motor (request_motor_control, the plugin control mode
 * named after it) stops the motor, as the WebSocket "stop" does: a plugin turned off may stop
 * running its own code with the motor still where it left it. Turning off a plugin that does not
 * have the motor changes nothing else.
 *
 * @param name   the plugin's name, cut as orgasm_control_get_plugin_owner cuts it (name_cut)
 * @param was_on its "enabled" setting was true before the change
 * @param now_on and is true after it
 * @param owner  orgasm_control_get_plugin_owner: the plugin that has the motor, "" if none
 */
bool plugin_config_off_stops_motor(const char* name, bool was_on, bool now_on, const char* owner);

#ifdef __cplusplus
}
#endif

#endif
