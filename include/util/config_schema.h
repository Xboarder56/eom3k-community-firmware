#ifndef __util__config_schema_h
#define __util__config_schema_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/json_text.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * The description of one setting, as the WebSocket command configSchema reports it, and how that
 * description is written as JSON.
 *
 * Where each part comes from, so that the schema cannot drift from the firmware:
 *  - key, type, default, string length and storage range: the CFG_* list in src/config.c
 *    (config_schema_get in config_defs.c walks it);
 *  - min, max and "0 means off": the range check every config change goes through
 *    (_validate_ranges in config_defs.c), asked what it would do with out-of-range values;
 *  - unit: the key's own suffix (_ms, _s, _seconds, _hz, _percent);
 *  - help: include/assets/config_help.h, the text the device menus show;
 *  - names of enum values: a short table in config_schema.c, used only when it has exactly as
 *    many names as the range check allows values.
 *
 * This file has no dependencies beyond config_help.h and json_text.h, so the native tests build it
 * as it is.
 */

typedef enum {
    CONFIG_SCHEMA_STRING,
    CONFIG_SCHEMA_INT,
    CONFIG_SCHEMA_BOOL,
    CONFIG_SCHEMA_ENUM, // stored and set as a number
} config_schema_type_t;

typedef struct {
    const char* key;
    config_schema_type_t type;
    const char* default_str; // strings: NULL is written as null
    int default_int;         // numbers and enums; booleans as 0 or 1
    bool has_min, has_max;   // numbers and enums
    int min, max;
    int min_nonzero; // above 0: the value is either 0 or at least this
    size_t max_len;  // strings: longest value in bytes; 0 if there is no fixed limit
    bool restart;    // a new value takes effect only after a restart (CFG_RESTART in config.c)
    // Where the value lives in config_t (not part of the JSON).
    size_t offset, size;
} config_schema_item_t;

/** "ms", "s", "Hz" or "%" from the key's suffix, or NULL. */
const char* config_schema_unit(const char* key);

/** The help text for a key (any letter case), or NULL if it has none. */
const char* config_schema_help(const char* key);

/** Number of keys that have a help text, and the key (in capitals) of entry `index`. */
size_t config_schema_help_count(void);
const char* config_schema_help_key(size_t index);

/**
 * A 32-bit fingerprint (FNV-1a) of the value of `item` in the config `cfg` points to: the text of
 * a string (a NULL string pointer has its own value), the bytes of anything else. Two values with
 * the same fingerprint are taken as equal; a different value matches by chance once in 2^32.
 */
uint32_t config_schema_fingerprint(const void* cfg, const config_schema_item_t* item);

/**
 * Write the value of `item` in the config `cfg` points to as the next member of the object being
 * written, under its key. A string pointer that is NULL (not set) is left out.
 */
void config_schema_write_value(json_text_t* text, const void* cfg, const config_schema_item_t* item);

// Most settings marked CFG_RESTART that a snapshot keeps (a native test checks the list stays
// below it). See config_restart_snapshot() in config_defs.h.
#define CONFIG_RESTART_MAX 16
typedef struct {
    uint32_t fingerprint[CONFIG_RESTART_MAX];
} config_restart_snapshot_t;

// One walk over the settings that takes a snapshot (was == NULL) or compares with one.
typedef struct {
    const void* cfg;                      // config_t
    config_restart_snapshot_t* snap;      // filled while taking a snapshot
    const config_restart_snapshot_t* was; // compared with otherwise
    size_t index;                         // restart settings seen so far
    size_t changed;                       // of them, how many differ from `was`
    void (*on_change)(const char* key, void* arg); // may be NULL
    void* arg;
} config_restart_pass_t;

/** Called for every setting, in list order: notes or compares the ones that need a restart. */
void config_restart_pass_item(config_restart_pass_t* pass, const config_schema_item_t* item);

/**
 * Whether configSet takes a value for a setting, or leaves the setting as it is (config_defs.h, the
 * CFG_* macros in a merge). A number out of the setting's range is taken, and then corrected.
 */
typedef enum {
    CONFIG_VALUE_OTHER, // an array or object
    CONFIG_VALUE_NULL,
    CONFIG_VALUE_BOOL,
    CONFIG_VALUE_NUMBER,
    CONFIG_VALUE_STRING,
} config_value_kind_t;
/** number: a number's value. text: a string's text. item: as the CFG_* list gives it, with the
 * limits of the field's type (not those of config_schema_get). */
bool config_schema_takes(
    const config_schema_item_t* item, config_value_kind_t kind, double number, const char* text
);

/**
 * True for a member of configSet that is no setting and is not reported as an unknown one: the
 * command's own nonce, and what else configList gives (_filename, $version, notSaved), so that a
 * client can send all of that back.
 */
bool config_schema_is_not_a_setting(const char* key);

/** True for settings whose value must not be shown or logged (the Wi-Fi password). */
bool config_schema_is_secret(const char* key);

/**
 * True for settings that can be changed only at the device (its menu, the USB console or
 * config.json on the card) and never by a WebSocket client or a plugin: the ones that decide what
 * the network may do. Any letter case, as the settings code reads keys. configSet and the plugin
 * function set_system_config ask this before they change anything.
 */
bool config_schema_is_local_only(const char* key);

/**
 * The address firmware updates come from (remote_update_url), in any letter case. Changing it is part of
 * updating: no web page but the device's own may (configSet), and no plugin (set_system_config).
 */
bool config_schema_is_update_address(const char* key);

/**
 * True for settings left out of the schema (configSchema, the web settings page) because they do
 * nothing in this firmware: store_command_history and console_basic_mode, which only the serial
 * console reads, and this firmware never starts it. They still load from and save to config.json
 * and are still listed by configList and accepted by configSet, so a config file keeps them.
 */
bool config_schema_is_hidden(const char* key);

/**
 * Names of an enum setting's values, as one comma-separated string in value order starting at 0,
 * or NULL. `count` receives the number of names.
 */
const char* config_schema_enum_names(const char* key, int* count);

/**
 * Write one setting as a JSON object.
 *
 * @return the number of characters written (the text is NUL terminated), or -1 if it does not fit
 *         in `size`; the buffer content is then unspecified.
 */
int config_schema_write_item(
    char* buf, size_t size, const config_schema_item_t* item, bool with_help
);

#ifdef __cplusplus
}
#endif

#endif
