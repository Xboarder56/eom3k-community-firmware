#include "actions/motor.h"
#include "esp_log.h"
#include "orgasm_control.h"

#define PERM_MOTOR_READ "motor:read"
#define PERM_MOTOR_WRITE "motor:write"

static const char* TAG = "actions:motor";

/**
 * What stands for the calling plugin when it has the motor (orgasm_control_request_plugin_control).
 * A driver plugin runs the motor for as long as its toy's connection lasts, and two toys can use the
 * same plugin: the connection (the scope's user data: ble_conn_ctx_t, plugin_driver.c). Any other
 * plugin: the plugin itself.
 */
static const void* _holder(mta_plugin_t* plugin, mta_scope_t* scope) {
    const void* connection = mta_scope_get_user_data(scope);
    return connection != NULL ? connection : plugin;
}

static const char* _mode_str(orgasm_output_mode_t mode) {
    switch (mode) {
    case OC_MANUAL_CONTROL: return "manual";
    case OC_AUTOMAITC_CONTROL: return "automatic";
    case OC_PLUGIN_CONTROL: return "plugin";
    default: return "unknown";
    }
}

/**
 * Read the current commanded motor speed. In automatic mode, with set_motor_scale applied.
 *
 * @plugin get_motor_speed
 * @module motor
 * @returns int Current motor speed (0-255)
 */
static int
host_get_motor_speed(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count) {
    (void)args;
    if (arg_count != 0) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_ARG_COUNT_MISMATCH,
            "get_motor_speed: expected no args, got %d",
            arg_count
        );
    }

    ESP_LOGD(TAG, "Getting current commanded motor speed");

    return mta_return_int(plugin, scope, (int32_t)orgasm_control_get_motor_speed());
}

/**
 * Read the current output mode.
 *
 * @plugin get_output_mode
 * @module motor
 * @returns string "manual", "automatic", or "plugin"
 */
static int
host_get_output_mode(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count) {
    (void)args;
    if (arg_count != 0) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_ARG_COUNT_MISMATCH,
            "get_output_mode: expected no args, got %d",
            arg_count
        );
    }

    ESP_LOGD(TAG, "Getting current output mode");

    return mta_return_string(plugin, scope, _mode_str(orgasm_control_get_output_mode()));
}

/**
 * Claim exclusive plugin control of the motor. While held, the firmware's
 * built-in auto-edging state machine stands down and set_motor_speed()
 * becomes effective. Does nothing while a user stop holds (WebSocket "stop", until the user
 * sets a mode or speed or uses the device's buttons or knob): get_output_mode() still says
 * "manual".
 *
 * @plugin request_motor_control
 * @module motor
 * @returns void
 */
static int host_request_motor_control(
    mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count
) {
    (void)args;
    if (arg_count != 0) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_ARG_COUNT_MISMATCH,
            "request_motor_control: expected no args, got %d",
            arg_count
        );
    }

    ESP_LOGD(TAG, "Requesting exclusive plugin control of the motor");

    // Refused quietly while the user stop holds: no error, so that a plugin that asks on every
    // tick puts no message on the screen. The first refusal is logged.
    // The name is copied (getState pluginControlBy).
    (void)orgasm_control_request_plugin_control(mta_plugin_get_name(plugin), _holder(plugin, scope));
    return mta_return_void(plugin, scope);
}

/**
 * Release plugin motor control, returning the device to manual mode at the speed set last. Does
 * nothing, with no error, unless this plugin has the motor (since 2.1.3): not in automatic or
 * manual mode, nor after another plugin has taken the motor.
 *
 * @plugin release_motor_control
 * @module motor
 * @returns void
 */
static int host_release_motor_control(
    mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count
) {
    (void)args;
    if (arg_count != 0) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_ARG_COUNT_MISMATCH,
            "release_motor_control: expected no args, got %d",
            arg_count
        );
    }

    ESP_LOGD(TAG, "Releasing plugin control of the motor");

    if (!orgasm_control_release_plugin_control(_holder(plugin, scope))) {
        ESP_LOGD(TAG, "Not released: the plugin does not have the motor");
    }
    return mta_return_void(plugin, scope);
}

/**
 * Switch the device to automatic edging, for example to start another round after a plugin
 * held motor control. Releases plugin control and restarts the selected vibration mode from
 * its start speed. Refused while a firmware update is in progress, and while a user stop holds
 * (WebSocket "stop", until the user sets a mode or speed or uses the device's buttons or knob).
 *
 * @plugin start_automatic_control
 * @module motor
 * @returns int 1 if the device is now in automatic mode, 0 if refused
 */
static int host_start_automatic_control(
    mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count
) {
    (void)args;
    if (arg_count != 0) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_ARG_COUNT_MISMATCH,
            "start_automatic_control: expected no args, got %d",
            arg_count
        );
    }

    ESP_LOGD(TAG, "Starting automatic control");

    return mta_return_int(plugin, scope, orgasm_control_start_automatic_control() ? 1 : 0);
}

/**
 * Directly set the motor speed. Only takes effect while this plugin holds
 * motor control via request_motor_control(); otherwise it is an error. A plugin that has lost the
 * motor (to the user or another plugin) gets the error once, then the call does nothing (since
 * 2.1.3). Does nothing, with no error, while a user stop holds (WebSocket "stop").
 *
 * @plugin set_motor_speed
 * @module motor
 * @arg speed:int Motor speed, clamped to 0-255
 * @returns void
 */
static int
host_set_motor_speed(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count) {
    static const mta_arg_spec_t specs[] = {
        { "speed", MTA_KIND_INT },
    };

    mta_argv_t v[1];
    int ret = mta_read_args(plugin, scope, args, arg_count, specs, 1, v, "set_motor_speed");
    if (ret != 0) return ret;

    ESP_LOGD(TAG, "Setting motor speed to: %d", v[0].val.i);

    int speed = v[0].val.i;
    if (speed < 0) speed = 0;
    if (speed > 255) speed = 255;

    // Checked and set in one step: another task can take the motor away at any moment.
    switch (orgasm_control_set_motor_speed_direct(_holder(plugin, scope), (uint8_t)speed)) {
    case OC_PLUGIN_SPEED_NOT_HOLDER:
        return mta_raise(
            plugin,
            MTA_RT_ERR_HOST_DISPATCH_FAILED,
            "set_motor_speed: plugin does not hold motor control (call request_motor_control first)"
        );
    // Refused quietly rather than raised: a raise puts a message on the screen on every call, and a
    // message eats button presses (after a stop, those that would end it).
    case OC_PLUGIN_SPEED_STOPPED:
    case OC_PLUGIN_SPEED_NOT_HOLDER_AGAIN: ESP_LOGD(TAG, "Speed not set: no motor control"); break;
    case OC_PLUGIN_SPEED_OK: break;
    }
    return mta_return_void(plugin, scope);
}

/**
 * Lower the motor speed of automatic mode for the rest of the session: every speed it works out is
 * scaled by this percentage on its way to the motor, toys and accessories. It can only lower.
 * The ramp, the arousal limit, stops and cooldown stay as they are, and the motor is not taken
 * below Motor Min Speed, except by 0, which turns it off. Not applied in manual or plugin mode.
 * Back to 100 in manual mode, after every stop, and when this plugin is turned off, removed or
 * replaced, or its toy disconnects. The last plugin to set it counts. Does nothing, with no error,
 * in manual mode: set it from "mode_set" 1 or later. Since 2.1.3.
 *
 * @plugin set_motor_scale
 * @module motor
 * @arg percent:int Percentage, clamped to 0-100; 100 is no change
 * @returns void
 */
static int
host_set_motor_scale(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count) {
    static const mta_arg_spec_t specs[] = {
        { "percent", MTA_KIND_INT },
    };

    mta_argv_t v[1];
    int ret = mta_read_args(plugin, scope, args, arg_count, specs, 1, v, "set_motor_scale");
    if (ret != 0) return ret;

    ESP_LOGD(TAG, "Setting automatic mode's motor scale to: %d %%", v[0].val.i);

    orgasm_control_set_motor_scale(
        mta_plugin_get_name(plugin), _holder(plugin, scope), v[0].val.i
    );
    return mta_return_void(plugin, scope);
}

/**
 * Read the speed scale of automatic mode in use, whichever plugin set it. Since 2.1.3.
 *
 * @plugin get_motor_scale
 * @module motor
 * @returns int Percentage (0-100), 100 when none is set
 */
static int
host_get_motor_scale(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t arg_count) {
    (void)args;
    if (arg_count != 0) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_ARG_COUNT_MISMATCH,
            "get_motor_scale: expected no args, got %d",
            arg_count
        );
    }

    return mta_return_int(plugin, scope, orgasm_control_get_motor_scale());
}

void action_motor_init(void) {
    mta_register_system_function("get_motor_speed", host_get_motor_speed, PERM_MOTOR_READ);
    mta_register_system_function("get_output_mode", host_get_output_mode, PERM_MOTOR_READ);
    mta_register_system_function(
        "request_motor_control", host_request_motor_control, PERM_MOTOR_WRITE
    );
    mta_register_system_function(
        "release_motor_control", host_release_motor_control, PERM_MOTOR_WRITE
    );
    mta_register_system_function("set_motor_speed", host_set_motor_speed, PERM_MOTOR_WRITE);
    mta_register_system_function("set_motor_scale", host_set_motor_scale, PERM_MOTOR_WRITE);
    mta_register_system_function("get_motor_scale", host_get_motor_scale, PERM_MOTOR_READ);
    mta_register_system_function(
        "start_automatic_control", host_start_automatic_control, PERM_MOTOR_WRITE
    );
}
