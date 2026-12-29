#include "config.h"
#include "actions/index.h"
#include "config_defs.h"
#include "mt_actions.h"
#include "system/http_server.h"
#include "util/config_schema.h"
#include "util/wall_clock.h"
#include <string.h>
#include <strings.h>

#define PERM_SYSCFG_READ "syscfg:read"
#define PERM_SYSCFG_WRITE "syscfg:write"

/**
 * Read a system configuration value by key. It is text: a value of one digit counts as its
 * character code in a calculation (9 as 57). The Wi-Fi password (wifi_key) is refused.
 * @TODO This should return typed values.
 *
 * @plugin get_system_config
 * @module config
 * @arg key:string Configuration key path
 * @returns string Configuration value as string
 */
static int
host_get_system_config(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t count) {
    static const mta_arg_spec_t specs[] = {
        { "key", MTA_KIND_STRING },
    };

    mta_argv_t v[1];
    int ret = mta_read_args(plugin, scope, args, count, specs, 1, v, "get_system_config");
    if (ret != 0) return ret;

    // No plugin needs the Wi-Fi password, and one with network access could send it anywhere.
    if (config_schema_is_secret(v[0].val.s)) {
        return mta_raise(
            plugin, MTA_RT_ERR_HOST_DISPATCH_FAILED, "get_system_config: %s is not for plugins",
            v[0].val.s
        );
    }

    char buffer[256] = "";

    // TODO: Figure out config type and return accordingly.
    if (get_config_value(v[0].val.s, buffer, sizeof(buffer))) {
        return mta_return_string(plugin, scope, buffer);
    }

    return mta_raise(
        plugin, MTA_RT_ERR_HOST_DISPATCH_FAILED, "get_system_config: key not found: %s", v[0].val.s
    );
}

/** Would this value leave HTTPS without its files? By the rule configSet has (api/config.c). */
static bool _unusable_ssl(const char* key, const char* value) {
    bool on = Config.use_ssl;
    const char* cert = Config.ssl_cacert_path;
    const char* private_key = Config.ssl_prvtkey_path;
    if (!strcasecmp(key, "use_ssl")) {
        on = atob(value); // as set_config_value() reads it
    } else if (!strcasecmp(key, "ssl_cacert_path")) {
        cert = value;
    } else if (!strcasecmp(key, "ssl_prvtkey_path")) {
        private_key = value;
    } else {
        return false;
    }
    return http_server_ssl_change(on, cert, private_key) != HTTPS_SETUP_TAKE;
}

/**
 * Write a system configuration value by key.
 *
 * @plugin set_system_config
 * @module config
 * @arg key:string Configuration key path
 * @arg value:string New value to set
 * @returns int 1 if reboot required, 0 otherwise
 */
static int
host_set_system_config(mta_plugin_t* plugin, mta_scope_t* scope, mta_arg_t* args, uint8_t count) {
    static const mta_arg_spec_t specs[] = {
        { "key", MTA_KIND_STRING },
        { "value", MTA_KIND_STRING },
    };

    mta_argv_t v[2];
    int ret = mta_read_args(plugin, scope, args, count, specs, 2, v, "set_system_config");
    if (ret != 0) return ret;

    // Settings that decide what the network may do are changed at the device only: a plugin can
    // be installed over the network (pluginInstall).
    if (config_schema_is_local_only(v[0].val.s)) {
        return mta_raise(
            plugin,
            MTA_RT_ERR_HOST_DISPATCH_FAILED,
            "set_system_config: %s can be changed only on the device",
            v[0].val.s
        );
    }

    // Nor where firmware comes from, for the same reason.
    if (config_schema_is_update_address(v[0].val.s)) {
        return mta_raise(
            plugin, MTA_RT_ERR_HOST_DISPATCH_FAILED, "set_system_config: %s cannot be changed by a plugin",
            v[0].val.s
        );
    }

    // What configSet does not take either: the settings' own check would make it UTC0 and say nothing.
    if (!strcasecmp(v[0].val.s, "time_zone") && !wall_clock_tz_valid(v[1].val.s)) {
        return mta_raise(
            plugin, MTA_RT_ERR_HOST_DISPATCH_FAILED,
            "set_system_config: time_zone must be a POSIX TZ string"
        );
    }
    if (_unusable_ssl(v[0].val.s, v[1].val.s)) {
        return mta_raise(
            plugin, MTA_RT_ERR_HOST_DISPATCH_FAILED,
            "set_system_config: %s: no usable certificate and key on the SD card", v[0].val.s
        );
    }

    bool require_reboot = false;

    if (set_config_value(v[0].val.s, v[1].val.s, &require_reboot)) {
        config_enqueue_save(0);
        return mta_return_int(plugin, scope, require_reboot ? 1 : 0);
    }

    return mta_raise(
        plugin,
        MTA_RT_ERR_HOST_DISPATCH_FAILED,
        "set_system_config: failed to set key: %s",
        v[0].val.s
    );
}

void action_config_init(void) {
    mta_register_system_function("get_system_config", host_get_system_config, PERM_SYSCFG_READ);
    mta_register_system_function("set_system_config", host_set_system_config, PERM_SYSCFG_WRITE);
}
