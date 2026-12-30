#include "config_defs.h"
#include "SDHelper.h"
#include "api/broadcast.h"
#include "config.h"
#include "eom-hal.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "polyfill.h"
#include "system/sd_writer.h"
#include "system/config_saver.h"
#include "system/sd_card_watch.h"
#include "system/event_manager.h"
#include "system/sd_display_bus.h"
#include "ui/knob_light.h"
#include "ui/toast.h"
#include "util/arousal_limit.h"
#include "util/config_recovery.h"
#include "util/config_rename.h"
#include "util/i18n.h"
#include "util/inflation.h"
#include "util/motor_speed_range.h"
#include "util/save_report.h"
#include "util/wall_clock.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_FILE_PATH_LEN 120

#define NVS_NAMESPACE "config"
#define NVS_LAST_CONFIG_FILE "_filename"

static const char* TAG = "config_defs";

static StaticSemaphore_t sFileMutexStatic;
static SemaphoreHandle_t sFileMutex = NULL;
// Config came from the card, or was saved to it since (config_is_on_card).
static volatile bool sOnCard = false;

// time_zone as last validated for Config, applied to the C library on the control loop
// (_apply_pending_time_zone): setenv() and tzset() are not for the WebSocket and plugin tasks'
// 4 KB stacks, and the control loop is the one that names recordings by the local time.
static portMUX_TYPE sTzLock = portMUX_INITIALIZER_UNLOCKED;
static char sTzWanted[WALL_CLOCK_TZ_MAX + 1];
static bool sTzPending = false;
static void _apply_pending_time_zone(void);

extern CONFIG_DEFS;

bool cfg_json_string(const cJSON* item, const char* name, char* dst, size_t size) {
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        ESP_LOGW(TAG, "Ignoring %s: expected a string", name);
        return false;
    }
    return cfg_set_string(item->valuestring, name, dst, size);
}

bool cfg_set_string(const char* in, const char* name, char* dst, size_t size) {
    // Reject rather than truncate: a shortened Wi-Fi key or hostname is silently wrong.
    if (strlen(in) >= size) {
        ESP_LOGW(TAG, "Ignoring %s: longer than %u characters", name, (unsigned)(size - 1));
        return false;
    }
    strlcpy(dst, in, size);
    return true;
}

// Texts of the settings kept by pointer (CFG_STRING_PTR: the update address, the paths of the
// certificate and its key). Other tasks read them without a lock (configList, the settings saver, an
// online update, the web server's start), and the menu and the web server change them. So a text is
// never freed: each different one is kept once, until the restart, and used again when it comes back.
#define KEPT_TEXTS_MAX_BYTES 4096 // all together, so that a client cannot fill the memory with them

typedef struct kept_text {
    struct kept_text* next;
    char text[];
} kept_text_t;

static kept_text_t* _kept_texts = NULL; // only ever added to, at the front
static size_t _kept_bytes = 0;

static const char* _keep_text(const char* in) {
    kept_text_t* first = __atomic_load_n(&_kept_texts, __ATOMIC_ACQUIRE);
    for (const kept_text_t* k = first; k != NULL; k = k->next) {
        if (strcmp(k->text, in) == 0) return k->text;
    }
    size_t bytes = sizeof(kept_text_t) + strlen(in) + 1;
    kept_text_t* k = NULL;
    if (__atomic_add_fetch(&_kept_bytes, bytes, __ATOMIC_RELAXED) <= KEPT_TEXTS_MAX_BYTES) {
        k = malloc(bytes);
    }
    if (k == NULL) {
        __atomic_sub_fetch(&_kept_bytes, bytes, __ATOMIC_RELAXED);
        return NULL;
    }
    strcpy(k->text, in);
    k->next = first;
    // Another task may have added one meanwhile: k->next is then set to it, and tried again.
    while (!__atomic_compare_exchange_n(
        &_kept_texts, &k->next, k, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED
    )) {
    }
    return k->text;
}

void cfg_reset_string_ptr(char** dst, const char* default_ptr) {
    __atomic_store_n(dst, (char*)default_ptr, __ATOMIC_RELEASE);
}

bool cfg_set_string_ptr(const char* in, const char* name, char** dst, const char* default_ptr) {
    const char* text =
        default_ptr != NULL && strcmp(in, default_ptr) == 0 ? default_ptr : _keep_text(in);
    if (text == NULL) {
        ESP_LOGW(TAG, "Ignoring %s: out of memory, or too many different texts since the start", name);
        return false;
    }
    __atomic_store_n(dst, (char*)text, __ATOMIC_RELEASE);
    return true;
}

bool cfg_json_string_ptr(const cJSON* item, const char* name, char** dst, const char* default_ptr) {
    if (cJSON_IsNull(item)) {
        cfg_reset_string_ptr(dst, default_ptr);
        return true;
    }
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        ESP_LOGW(TAG, "Ignoring %s: expected a string", name);
        return false;
    }
    return cfg_set_string_ptr(item->valuestring, name, dst, default_ptr);
}

bool cfg_json_int(const cJSON* item, const char* name, int* out) {
    if (!cJSON_IsNumber(item)) {
        ESP_LOGW(TAG, "Ignoring %s: expected a number", name);
        return false;
    }
    if (item->valuedouble < INT_MIN || item->valuedouble > INT_MAX) {
        ESP_LOGW(TAG, "Ignoring %s: number out of range", name);
        return false;
    }
    *out = item->valueint;
    return true;
}

bool cfg_json_bool(const cJSON* item, const char* name, bool* out) {
    if (cJSON_IsBool(item)) {
        *out = cJSON_IsTrue(item);
        return true;
    }
    // Older files and clients may store booleans as 0/1.
    if (cJSON_IsNumber(item)) {
        *out = item->valueint != 0;
        return true;
    }
    ESP_LOGW(TAG, "Ignoring %s: expected true or false", name);
    return false;
}

bool cfg_reject_range(const char* name, int value) {
    ESP_LOGW(TAG, "Ignoring %s: %d is out of range", name, value);
    return false;
}

bool cfg_parse_int(const char* in, const char* name, int* out) {
    char* end = NULL;
    errno = 0;
    long value = strtol(in, &end, 0);
    while (end && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
        end++;
    if (end == in || (end && *end != '\0') || errno == ERANGE || value < INT_MIN ||
        value > INT_MAX) {
        ESP_LOGW(TAG, "Ignoring %s: \"%s\" is not a number", name, in);
        return false;
    }
    *out = (int)value;
    return true;
}

static esp_err_t _store_last_filename(void) {
    esp_err_t err;
    nvs_handle_t nvs;

    err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) goto cleanup;

    err = nvs_set_str(nvs, NVS_LAST_CONFIG_FILE, Config._filename);
    if (err != ESP_OK) goto cleanup;

    err = nvs_commit(nvs);
    if (err != ESP_OK) goto cleanup;

    ESP_LOGI(TAG, "Set last opened filename to: %s\n", Config._filename);
    nvs_close(nvs);
    return ESP_OK;

cleanup:
    ESP_LOGW(TAG, "Trouble storing current config filename: %s\n", esp_err_to_name(err));
    if (nvs) nvs_close(nvs);
    return err;
}

static esp_err_t _load_from_sd(const char* path, config_t* cfg);
static bool sSaveConverted;
static void _save_converted(void);

// What config_load_from_sd()'s answer means for the backup (util/config_recovery.h).
static config_load_result_t _load_result(esp_err_t err) {
    if (err == ESP_OK) return CONFIG_LOAD_OK;
    if (err == ESP_ERR_NOT_FOUND) return CONFIG_LOAD_MISSING;
    // config_deserialize(): not a JSON object (empty, cut short, not JSON).
    if (err == ESP_ERR_INVALID_ARG) return CONFIG_LOAD_CORRUPT;
    return CONFIG_LOAD_ERROR;
}

/**
 * The settings file `file` could not be loaded (err): load its backup, file.bak, if there is one.
 * A save renames the file to .bak before it writes the new one, so a restart or power cut in
 * between leaves only the backup. The settings keep `file` as their file name (_load_from_sd
 * would make it the .bak), so the next save writes config.json again. Returns err if nothing was
 * loaded.
 */
static esp_err_t _load_backup(const char* file, esp_err_t err) {
    char path[CONFIG_PATH_MAX + 1], bak[CONFIG_PATH_MAX + 8], bad[CONFIG_PATH_MAX + 8];
    struct stat st;
    // A copy: loading the backup changes Config._filename, which `file` may be.
    strlcpy(path, file, sizeof(path));
    if (!config_recovery_path(bak, sizeof(bak), path, ".bak") ||
        !config_recovery_path(bad, sizeof(bad), path, ".bad")) {
        return err;
    }
    config_recovery_t plan = config_recovery_plan(_load_result(err), stat(bak, &st) == 0);
    if (!plan.load_bak) return err;

    esp_err_t bak_err = _load_from_sd(bak, &Config);
    if (bak_err != ESP_OK) {
        ESP_LOGE(TAG, "The backup %s cannot be loaded either: %s", bak, esp_err_to_name(bak_err));
        return err;
    }
    ESP_LOGW(TAG, "%s cannot be loaded (%s): loaded its backup %s", path, esp_err_to_name(err), bak);

    if (plan.set_aside) {
        unlink(bad);
        if (rename(path, bad) == 0) {
            ESP_LOGW(TAG, "The unusable settings file is kept as %s", bad);
        } else if (unlink(path) != 0) {
            ESP_LOGE(TAG, "Cannot move %s aside: the next save makes it the backup", path);
        }
    }
    strlcpy(Config._filename, path, CONFIG_PATH_MAX);
    _store_last_filename();
    ui_toast("%s", _("Settings restored from config.json.bak."));
    return ESP_OK;
}

static int _stat_errno(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 ? 0 : errno;
}

// The card has no settings file, nor what is left of one (config_recovery_none_there).
static bool _no_settings_file(const char* path) {
    char bak[CONFIG_PATH_MAX + 8], bad[CONFIG_PATH_MAX + 8];
    return config_recovery_path(bak, sizeof(bak), path, ".bak") &&
           config_recovery_path(bad, sizeof(bad), path, ".bad") &&
           config_recovery_none_there(_stat_errno(path), _stat_errno(bak), _stat_errno(bad));
}

esp_err_t config_init(void) {
    esp_err_t err;
    nvs_handle_t nvs = 0;

    ESP_LOGI(TAG, "Initializing Config access.");

    // Initialize semaphore
    sFileMutex = xSemaphoreCreateMutexStatic(&sFileMutexStatic);

    err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs);
    if (err != ESP_OK) goto defaults;

    size_t len = CONFIG_PATH_MAX;
    err = nvs_get_str(nvs, NVS_LAST_CONFIG_FILE, Config._filename, &len);
    if (err != ESP_OK) goto defaults;

    err = _load_from_sd(Config._filename, &Config);
    if (err != ESP_OK) err = _load_backup(Config._filename, err);
    if (err != ESP_OK) goto defaults;

    nvs_close(nvs);
    _apply_pending_time_zone();
    _save_converted();
    return ESP_OK;

defaults:
    if (nvs) nvs_close(nvs);

    if (err == ESP_ERR_NVS_NOT_FOUND || err == ESP_ERR_NOT_FOUND) {
        char path[CONFIG_PATH_MAX + 1] = { 0 };
        SDHelper_getAbsolutePath(path, CONFIG_PATH_MAX, CONFIG_FILENAME);
        err = _load_from_sd(path, &Config);
        if (err != ESP_OK) err = _load_backup(path, err);
    }

    if (err != ESP_OK) {
        ESP_LOGW(
            TAG,
            "Trouble loading previous config file, falling back to default: %s\n",
            esp_err_to_name(err)
        );

        // A new card gets a settings file, to edit and so that this is said once. Not if the file
        // used last (a name of its own, perhaps) is there and could not be read.
        bool write_new = Config._filename[0] == '\0' || _no_settings_file(Config._filename);
        config_load_default(&Config);
        if (write_new && _no_settings_file(Config._filename)) sSaveConverted = true;

        if (err == ESP_ERR_INVALID_ARG) {
            ui_toast("%s", _("Configuration file corrupt. Default values will be used."));
        } else {
            ui_toast("%s", _("Configuration not found. Default values will be used."));
        }
    }

    _apply_pending_time_zone();
    _save_converted();
    return err;
}

// set_config_from_string
esp_err_t config_deserialize(config_t* cfg, const char* buf) {
    cJSON* root = cJSON_Parse(buf);
    // Unparseable or not a JSON object: leave cfg alone; the caller falls back to defaults.
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return ESP_ERR_INVALID_ARG;
    }
    json_to_config(root, cfg);
    cJSON_Delete(root);
    return ESP_OK;
}

// Keep a numeric setting inside the range the firmware can use, logging any correction.
// quiet: no log line, for config_schema_get(), which only asks what the limits are.
static void _clamp(int* value, int min, int max, const char* name, bool quiet) {
    int clamped = *value < min ? min : (*value > max ? max : *value);
    if (clamped != *value) {
        if (!quiet) {
            ESP_LOGW(TAG, "%s %d out of range (%d-%d), using %d", name, *value, min, max, clamped);
        }
        *value = clamped;
    }
}

#define CLAMP(field, min, max) _clamp(&cfg->field, min, max, #field, quiet)

// Shortest od_auto_rezero_ms other than 0 (off). Anything shorter than 30 s could end DETECTED
// while an orgasm is still going on. With od_auto_rezero_before_orgasm it must also leave the
// sustained fallback time, and a second on top, to pass first.
int config_od_auto_rezero_min_ms(const config_t* cfg) {
    int min_ms = 30000;
    if (cfg->od_auto_rezero_before_orgasm && cfg->od_sustained_fallback_ms > min_ms - 1000) {
        min_ms = cfg->od_sustained_fallback_ms > INT_MAX - 1000
                     ? INT_MAX
                     : cfg->od_sustained_fallback_ms + 1000;
    }
    return min_ms;
}

static void _validate_ranges(config_t* cfg, bool quiet) {
    // Matches orgasm_control_set_arousal_threshold(); arousal is a 16-bit value.
    CLAMP(sensitivity_threshold, 10, 65535);
    CLAMP(update_frequency_hz, UPDATE_FREQUENCY_HZ_MIN, UPDATE_FREQUENCY_HZ_MAX);
    CLAMP(arousal_decay_rate, 0, 100);
    CLAMP(arousal_decay_mode, 0, 1);
    CLAMP(arousal_peak_min_amplitude, 0, 4095);
    CLAMP(calibrate_limit_percent, 25, 300);
    // Sensor counts; the scale itself is held to 0.5-2 where it is used (util/arousal_limit.c).
    CLAMP(cal_ref_clench, 0, 4095);
    CLAMP(cal_clench, 0, 4095);
    CLAMP(cal_rest, 0, 4095);
    // Phone Link lease (doc/BLE.md section 10; Info byte 9 carries it in units of 100 ms).
    CLAMP(phone_link_lease_ms, 2000, 10000);
    CLAMP(cal_noise, 0, 4095);
    // 0 is off; a target below half the range is not a plug that is inflated.
    CLAMP(inflation_target_percent, 0, INFLATION_TARGET_MAX);
    if (cfg->inflation_target_percent != 0)
        CLAMP(inflation_target_percent, INFLATION_TARGET_MIN, INFLATION_TARGET_MAX);
    CLAMP(arousal_limit_floor_percent, 0, AROUSAL_LIMIT_FLOOR_PERCENT_MAX);
    // 0 is off. Below 5 s the low point would follow a squeeze while it is still rising and the
    // squeeze would be counted short.
    CLAMP(arousal_drift_follow_s, 0, 3600);
    if (cfg->arousal_drift_follow_s != 0) CLAMP(arousal_drift_follow_s, 5, 3600);
    CLAMP(cooldown_delay_ms, 0, INT_MAX);
    CLAMP(cooldown_random_ms, 0, INT_MAX);
    CLAMP(arousal_holdoff_ms, 0, AROUSAL_HOLDOFF_MS_MAX);
    CLAMP(motor_ramp_time_s, 0, INT_MAX);
    CLAMP(screen_dim_seconds, 0, INT_MAX);
    CLAMP(screen_timeout_seconds, 0, INT_MAX);
    CLAMP(websocket_port, 0, 65535);

    // pressure_smoothing is a sample count; 0 would leave the running average unallocated.
    if (cfg->pressure_smoothing < 1) {
        if (!quiet) ESP_LOGW(TAG, "pressure_smoothing 0 out of range, using 1");
        cfg->pressure_smoothing = 1;
    }
    if (motor_speed_range_fix(&cfg->motor_min_speed, cfg->motor_max_speed) && !quiet) {
        ESP_LOGW(TAG, "motor_min_speed above motor_max_speed, using %d", cfg->motor_max_speed);
    }

    CLAMP(od_mode, OD_MODE_AUTO, OD_MODE_SERIES);
    CLAMP(vibration_mode, GlobalSync, Surge);
    CLAMP(denial_count_mode, DENIAL_COUNT_DECIMAL, DENIAL_COUNT_HEX);
    CLAMP(od_sustained_threshold, 0, INT_MAX);
    CLAMP(od_sustained_fallback_ms, 0, INT_MAX);
    CLAMP(od_sustained_dropout_ms, 0, INT_MAX);
    CLAMP(od_peak_min_amplitude, 0, INT_MAX);
    CLAMP(od_rhythmic_min_peaks, OD_RHYTHMIC_MIN_PEAKS_MIN, OD_RHYTHMIC_MIN_PEAKS_MAX);
    CLAMP(od_rhythmic_interval_min_ms, 0, INT_MAX);
    CLAMP(od_rhythmic_interval_max_ms, cfg->od_rhythmic_interval_min_ms, INT_MAX);
    CLAMP(od_rhythmic_interval_variance_ms, 0, INT_MAX);
    CLAMP(od_rhythmic_timeout_ms, 0, INT_MAX);
    // The menu's range (Relax Gate Level): far above any level a relaxed pressure comes back to.
    CLAMP(od_relax_gate_counts, 0, 500);
    CLAMP(od_arousal_gate_percent, 0, 100);
    CLAMP(od_recovery_ms, 0, INT_MAX);
    // 0 is off; otherwise at least config_od_auto_rezero_min_ms(). A value raised because of
    // od_auto_rezero_before_orgasm stays raised when that is turned off again: the original value
    // is not kept anywhere, and the longer time is valid and the more cautious of the two.
    CLAMP(od_auto_rezero_ms, 0, INT_MAX);
    if (cfg->od_auto_rezero_ms != 0) {
        CLAMP(od_auto_rezero_ms, config_od_auto_rezero_min_ms(cfg), INT_MAX);
    }
    // Same range as the menu. Larger values turned one clench into an instant denial.
    CLAMP(od_clench_arousal_boost_amount, 0, 50);
    CLAMP(od_series_min_rise, 0, 4095);
    CLAMP(od_series_max_width_ms, 200, 2000);
}

// The setting schema (WebSocket configSchema). CFG_SCHEMA walks the CFG_* list in config.c and
// calls cfg_schema_visit() for every entry, which hands it to the visitor's own function: one
// counts the entries and keeps the one asked for, the other compares restart settings.
typedef struct cfg_visitor cfg_visitor_t;
struct cfg_visitor {
    void (*visit)(cfg_visitor_t* self, const config_schema_item_t* item);
};

void cfg_schema_visit(void* visitor, const config_schema_item_t* item) {
    cfg_visitor_t* v = (cfg_visitor_t*)visitor;
    v->visit(v, item);
}

typedef struct {
    cfg_visitor_t base;
    size_t wanted;
    size_t count;
    config_schema_item_t* item;
    bool found;
} schema_visitor_t;

static void schema_visit(cfg_visitor_t* self, const config_schema_item_t* item) {
    schema_visitor_t* v = (schema_visitor_t*)self;
    // Hidden settings are not counted: the schema's indexes run over the visible ones only.
    if (config_schema_is_hidden(item->key)) return;
    if (v->count++ == v->wanted && v->item != NULL) {
        *v->item = *item;
        v->found = true;
    }
}

// Settings that need a restart: their values are fingerprinted before a change and compared
// after it (config_restart_pass_item), so no copy of a string is held on the stack.
typedef struct {
    cfg_visitor_t base;
    config_restart_pass_t pass;
} restart_visitor_t;

static void restart_visit(cfg_visitor_t* self, const config_schema_item_t* item) {
    config_restart_pass_item(&((restart_visitor_t*)self)->pass, item);
}

void config_restart_snapshot(const config_t* cfg, config_restart_snapshot_t* snap) {
    restart_visitor_t visitor = { .base = { restart_visit }, .pass = { .cfg = cfg, .snap = snap } };
    _config_defs(CFG_SCHEMA, NULL, NULL, NULL, NULL, (char*)&visitor, 0, NULL);
}

size_t config_restart_changes(
    const config_t* cfg, const config_restart_snapshot_t* snap,
    void (*on_change)(const char* key, void* arg), void* arg
) {
    restart_visitor_t visitor = {
        .base = { restart_visit },
        .pass = { .cfg = cfg, .was = snap, .on_change = on_change, .arg = arg },
    };
    _config_defs(CFG_SCHEMA, NULL, NULL, NULL, NULL, (char*)&visitor, 0, NULL);
    return visitor.pass.changed;
}

// The settings as text.
typedef struct {
    cfg_visitor_t base;
    json_text_t* text;
    const config_t* cfg;
} text_visitor_t;

static void text_visit(cfg_visitor_t* self, const config_schema_item_t* item) {
    text_visitor_t* v = (text_visitor_t*)self;
    config_schema_write_value(v->text, v->cfg, item);
}

void config_text_write(json_text_t* text, const config_t* cfg) {
    text_visitor_t visitor = { .base = { text_visit }, .text = text, .cfg = cfg };
    _config_defs(CFG_SCHEMA, NULL, NULL, NULL, NULL, (char*)&visitor, 0, NULL);
    json_text_int(text, "$version", cfg->_version);
}

static void _whole_text(json_text_t* text, void* cfg) {
    json_text_open(text);
    config_text_write(text, cfg);
    json_text_close(text);
}

char* config_to_text(const config_t* cfg) {
    return json_text_build(0, true, _whole_text, (void*)cfg, NULL);
}

// configSet: is there a setting of this name, and would it take this value?
typedef struct {
    cfg_visitor_t base;
    const cJSON* member;
    bool taken;
} accept_visitor_t;

static void accept_visit(cfg_visitor_t* self, const config_schema_item_t* item) {
    accept_visitor_t* v = (accept_visitor_t*)self;
    const cJSON* m = v->member;
    if (strcasecmp(m->string, item->key) != 0) return;
    config_value_kind_t kind = cJSON_IsBool(m)     ? CONFIG_VALUE_BOOL
                               : cJSON_IsNumber(m) ? CONFIG_VALUE_NUMBER
                               : cJSON_IsString(m) ? CONFIG_VALUE_STRING
                               : cJSON_IsNull(m)   ? CONFIG_VALUE_NULL
                                                   : CONFIG_VALUE_OTHER;
    v->taken = config_schema_takes(item, kind, m->valuedouble, m->valuestring);
}

void config_ignored_keys(const cJSON* root, cJSON* ignored) {
    if (ignored == NULL) return; // no memory for it
    const cJSON* member = NULL;
    cJSON_ArrayForEach(member, root) {
        if (config_schema_is_not_a_setting(member->string)) continue;
        accept_visitor_t visitor = { .base = { accept_visit }, .member = member };
        _config_defs(CFG_SCHEMA, NULL, NULL, NULL, NULL, (char*)&visitor, 0, NULL);
        // Of two members with one name (in any letter case) the settings code reads the first.
        if (visitor.taken && cJSON_GetObjectItem(root, member->string) == member) continue;
        cJSON_AddItemToArray(ignored, cJSON_CreateString(member->string));
    }
}

size_t config_schema_count(void) {
    schema_visitor_t visitor = { .base = { schema_visit }, .wanted = SIZE_MAX };
    _config_defs(CFG_SCHEMA, NULL, NULL, NULL, NULL, (char*)&visitor, 0, NULL);
    return visitor.count;
}

// What the range check turns `value` into for one numeric field, the other settings being as they
// are in `cfg`. Works on `scratch`, a buffer the size of a config_t: the range check may also
// adjust a setting that depends on the one being asked about, so every question starts from a
// fresh copy. The copy shares the string pointers of cfg, which the range check does not touch.
static int _probe_range(
    const config_t* cfg, config_t* scratch, const config_schema_item_t* item, int value
) {
    memcpy(scratch, cfg, sizeof(config_t));
    void* field = (char*)scratch + item->offset;

    if (item->size == sizeof(uint8_t)) {
        *(uint8_t*)field = (uint8_t)value;
        _validate_ranges(scratch, true);
        return *(uint8_t*)field;
    }

    *(int*)field = value;
    _validate_ranges(scratch, true);
    return *(int*)field;
}

bool config_schema_get(size_t index, const config_t* cfg, config_schema_item_t* item) {
    schema_visitor_t visitor = { .base = { schema_visit }, .wanted = index, .item = item };
    _config_defs(CFG_SCHEMA, NULL, NULL, NULL, NULL, (char*)&visitor, 0, NULL);
    if (!visitor.found) return false;

    if (item->type != CONFIG_SCHEMA_INT && item->type != CONFIG_SCHEMA_ENUM) return true;
    // CFG_NUMBER fields are uint8_t or int; anything else would need its own case above.
    if (item->size != sizeof(uint8_t) && item->size != sizeof(int)) return true;

    // Ask the range check itself: what it makes of the smallest and largest value the field can
    // hold is the range it enforces.
    config_t* scratch = malloc(sizeof(config_t));
    if (scratch == NULL) return false;

    int type_min = item->min, type_max = item->max;
    item->min = _probe_range(cfg, scratch, item, type_min);
    item->max = _probe_range(cfg, scratch, item, type_max);
    // INT_MIN / INT_MAX mean "no limit of its own".
    item->has_min = item->min != INT_MIN;
    item->has_max = item->max != INT_MAX;

    // "0 is off, otherwise at least N": 1 is then not accepted as it is.
    if (item->min == 0 && item->max > 1) {
        int one = _probe_range(cfg, scratch, item, 1);
        if (one > 1) item->min_nonzero = one;
    }

    free(scratch);
    return true;
}

_Static_assert(
    sizeof(((config_t*)0)->time_zone) == WALL_CLOCK_TZ_MAX + 1, "time_zone holds WALL_CLOCK_TZ_MAX"
);

// The C library reads TZ for localtime(): recording names. Set again only when it changes.
static void _apply_time_zone(const char* tz) {
    const char* current = getenv("TZ");
    if (current != NULL && !strcmp(current, tz)) return;
    setenv("TZ", tz, 1);
    tzset();
    ESP_LOGI(TAG, "Time zone: %s", tz);
}

// Any task: note the time zone to apply.
static void _want_time_zone(const char* tz) {
    portENTER_CRITICAL(&sTzLock);
    strlcpy(sTzWanted, tz, sizeof(sTzWanted));
    sTzPending = true;
    portEXIT_CRITICAL(&sTzLock);
}

// The control loop (and the boot, before it starts): apply a time zone noted since.
static void _apply_pending_time_zone(void) {
    char tz[sizeof(sTzWanted)];
    portENTER_CRITICAL(&sTzLock);
    bool pending = sTzPending;
    if (pending) strlcpy(tz, sTzWanted, sizeof(tz));
    sTzPending = false;
    portEXIT_CRITICAL(&sTzLock);
    if (pending) _apply_time_zone(tz);
}

static void _validate_config(config_t* cfg) {
    _validate_ranges(cfg, false);

    // Junk in TZ makes the C library fall back to UTC without a word; say it, and show it.
    if (!wall_clock_tz_valid(cfg->time_zone)) {
        ESP_LOGW(TAG, "time_zone is not a POSIX TZ string, using %s", WALL_CLOCK_TZ_DEFAULT);
        strlcpy(cfg->time_zone, WALL_CLOCK_TZ_DEFAULT, sizeof(cfg->time_zone));
    }
    if (cfg == &Config) _want_time_zone(cfg->time_zone);

    // One of the two at a time, for a device whose owner turned Bluetooth With WiFi off.
    if (cfg->wifi_on && cfg->bt_on && !cfg->force_bt_coex) {
        ESP_LOGW(TAG, "force_bt_coex is off: WiFi is on, so Bluetooth stays off.");
        cfg->bt_on = false;
    }

    // Update hardware:
    eom_hal_set_sensor_sensitivity(cfg->sensor_sensitivity);
}

// A file of an older version was converted: save it, but only once it is loaded whole, with its
// version and file name set (_save_converted). The saver runs on its own task, on the other core
// too, and writes Config as it is at that moment. Also the first file of a new card (config_init).
static bool sSaveConverted;

static void _save_converted(void) {
    if (!sSaveConverted) return;
    sSaveConverted = false;
    config_enqueue_save(1);
}

// Returns true if the settings were converted from an older version.
static bool _migrate_config(cJSON* root) {
    // Before the versioned migrations, so it applies whatever the file version.
    config_rename_old_keys(root);
    config_move_update_address(root);

    migration_result_t ret = config_system_migrate(root);
    ESP_LOGI(TAG, "Config migrated with status: %d", ret);

    switch (ret) {
    case MIGRATION_COMPLETE:
        ui_toast("%s", _("Your config file has updated to work with this version."));
        return true;

    case MIGRATION_ERR_TOO_NEW:
        ui_toast(
            "%s",
            _("Settings are from a newer firmware: unknown ones are dropped at the next save.")
        );
        break;

    case MIGRATION_ERR_BAD_DATA:
        ui_toast(
            "%s", _("There was an error updating your config file to work with this version.")
        );
        break;

    default: break;
    }
    return false;
}

// set_config_from_json
void json_to_config(cJSON* root, config_t* cfg) {
    bool converted = _migrate_config(root);
    _config_defs(CFG_SET, root, cfg, NULL, NULL, NULL, 0, NULL);
    _validate_config(cfg);

    cJSON* root_version = cJSON_GetObjectItem(root, "$version");
    if (root_version != NULL) cfg->_version = root_version->valueint;
    // A converted file without a version has the present one now, or it would be converted again.
    if (converted) cfg->_version = SYSTEM_CONFIG_FILE_VERSION;
    if (converted && cfg == &Config) sSaveConverted = true;
}

// The knob LED's brightness applied when configSet, `config set` or a plugin changes it. Boot
// applies the loaded value once in app_main; the UI Settings menu applies its own and writes
// Config directly, not through here, so nothing is applied twice. The LEDC duty update is short
// and takes the driver's own lock, so it is safe from the HTTP or plugin task.
static void _apply_led_brightness(const config_t* cfg, uint8_t before) {
    if (cfg == &Config && cfg->led_brightness != before) {
        knob_light_set_brightness(cfg->led_brightness);
    }
}

static void add_restart_key(const char* key, void* arg) {
    cJSON_AddItemToArray((cJSON*)arg, cJSON_CreateString(key));
}

// merge_config_from_json
size_t json_to_config_merge(cJSON* root, config_t* cfg, cJSON* restart_keys) {
    // Compared after the range check: a value it refuses or puts back (bt_on while Wi-Fi is on)
    // is no change.
    config_restart_snapshot_t before;
    config_restart_snapshot(cfg, &before);
    uint8_t led_before = cfg->led_brightness;

    // A merge applies a partial update (WebSocket configSet), not a config file, so file
    // migrations do not apply. Running them here queued a save and showed "Your config file has
    // updated" on every configSet.
    _config_defs(CFG_MERGE, root, cfg, NULL, NULL, NULL, 0, NULL);
    _validate_config(cfg);
    _apply_led_brightness(cfg, led_before);

    return config_restart_changes(
        cfg, &before, restart_keys != NULL ? add_restart_key : NULL, restart_keys
    );
}

bool set_config_value(const char* option, const char* value, bool* require_reboot) {
    config_restart_snapshot_t before;
    config_restart_snapshot(&Config, &before);
    uint8_t led_before = Config.led_brightness;

    if (_config_defs(CFG_SET, NULL, &Config, option, value, NULL, 0, NULL)) {
        _validate_config(&Config);
        _apply_led_brightness(&Config, led_before);
        if (require_reboot != NULL) {
            *require_reboot = config_restart_changes(&Config, &before, NULL, NULL) > 0;
        }
        return true;
    }

    return false;
}

bool get_config_value(const char* option, char* buffer, size_t len) {
    if (_config_defs(CFG_GET, NULL, &Config, option, NULL, buffer, len, NULL)) {
        return true;
    }

    return false;
}

// Main task only.
static save_report_t sSaveReport;

void config_save_promised(void) {
    save_report_promise(&sSaveReport);
}

/**
 * @brief Ask for a save after a particular delay; the control loop passes -1 to tick.
 *
 * The save runs on the settings saver's task (system/config_saver.h), never on the caller's: the
 * control loop, the WebSocket task and the plugin task never wait for the card. A later request
 * replaces the delay of an earlier one, so a burst of changes is saved once.
 *
 * @param delay Delay in ms after which to save, to prevent repeated duplicates. 0 to save as soon
 * as possible, -1 to tick (main loop only).
 */
void config_enqueue_save(long delay) {
    if (delay >= 0) {
        config_saver_request((uint32_t)delay);
        return;
    }
    // The control loop's pass.
    _apply_pending_time_zone();
    config_saver_poll();
    // Messages of finished SD writes (plugin settings, screenshots), and a writer that could not
    // start.
    sd_writer_poll();
    esp_err_t result;
    if (!config_saver_take_changed(&result)) return;
    // Without a card no save can work: that is said at the start and by the menus. The size stays
    // that of the start, so this is a card that was pulled, is full or fails.
    if (save_report_ended(&sSaveReport, result == ESP_OK) && eom_hal_get_sd_size_bytes() > 0) {
        ui_toast("%s", _("Not saved: check the SD card."));
    }
    // Plugins receive events on the task that sends them: this one, as before the save moved.
    event_manager_dispatch(EVT_CONFIG_CHANGED, NULL, 0);
}

// The result of the last save, in the words clients get. Written by the settings saver's task.
static const char* volatile sNotSaved = NULL;

bool config_is_on_card(void) {
    return sOnCard;
}

const char* config_not_saved(void) {
    return sNotSaved;
}

esp_err_t config_saver_write(bool changed) {
    esp_err_t err;
    if (Config._filename[0] == '\0') {
        ESP_LOGW(TAG, "Attempt to save config without a _filename!");
        err = ESP_ERR_INVALID_STATE;
    } else {
        err = config_save_to_sd(Config._filename, &Config);
    }
    sNotSaved = err == ESP_OK                      ? NULL
                : eom_hal_get_sd_size_bytes() <= 0 ? "no_sd"
                                                   : "save_failed";
    // Clients hear of a change even if the card failed, as before the save moved here; the
    // message then has notSaved.
    if (changed) api_broadcast_config();
    return err;
}

// The calling task holds the settings file from config_flush_for_restart() on. Asked of the lock itself:
// two tasks can be about to restart, and the one that gives up must not give the other's lock.
static bool _holds_file(void) {
    return sFileMutex != NULL && xSemaphoreGetMutexHolder(sFileMutex) == xTaskGetCurrentTaskHandle();
}

bool config_flush_for_restart(uint32_t timeout_ms) {
    int64_t begin = esp_timer_get_time();
    bool idle = config_saver_flush(timeout_ms);
    uint32_t spent = (uint32_t)((esp_timer_get_time() - begin) / 1000);
    uint32_t left = spent < timeout_ms ? timeout_ms - spent : 0;

    // Held into the restart: no save starts from here on, so none is cut short by it. Without a
    // card there is no lock (config_init never ran) and nothing to cut short.
    bool held = sFileMutex == NULL || _holds_file();
    if (!held) held = xSemaphoreTake(sFileMutex, pdMS_TO_TICKS(left)) == pdTRUE;
    if (!idle || !held) {
        // The card hangs. The restart goes ahead: config_init() falls back to config.json.bak
        // if config.json was left unwritten.
        ESP_LOGW(TAG, "A settings save had not finished within %u ms", (unsigned)timeout_ms);
    }
    // Then plugin settings and screenshots queued for the card, in the time left: the settings
    // file comes first. One cut short by the restart is safe: a plugin's settings file is
    // replaced, never cut (util/file_replace.h).
    spent = (uint32_t)((esp_timer_get_time() - begin) / 1000);
    left = spent < timeout_ms ? timeout_ms - spent : 0;
    if (!sd_writer_flush(left)) ESP_LOGW(TAG, "SD writes still waiting at the restart");
    return idle && held;
}

void config_restart_dropped(void) {
    if (_holds_file()) xSemaphoreGive(sFileMutex);
}

/**
 * Cast a string to a bool. Accepts "false", "no", "off", "0" to false, all other
 * strings cast to true.
 * @param a
 * @return
 */
bool atob(const char* a) {
    return !(
        strcasecmp(a, "false") == 0 || strcasecmp(a, "no") == 0 || strcasecmp(a, "off") == 0 ||
        strcasecmp(a, "0") == 0
    );
}

// Here There Be Dragons

esp_err_t config_load_from_sd(const char* path, config_t* cfg) {
    esp_err_t err = _load_from_sd(path, cfg);
    _save_converted();
    return err;
}

// Without the save of converted settings: config_init() makes it when the file name is final too
// (_load_backup() loads another file first).
static esp_err_t _load_from_sd(const char* path, config_t* cfg) {
    esp_err_t err = ESP_OK;
    FILE* f = NULL;
    long fsize;
    char* buffer = NULL;
    size_t result;

    if (!xSemaphoreTake(sFileMutex, portMAX_DELAY)) {
        ESP_LOGW(TAG, "Failed to take file lock for config load.");
        err = ESP_ERR_TIMEOUT;
        goto cleanup;
    }

    f = fopen(path, "r");

    // Sometimes the first file read fails:
    if (!f) {
        f = fopen(path, "r");
    }

    if (!f) {
        ESP_LOGW(TAG, "File does not exist: %s", path);
        err = ESP_ERR_NOT_FOUND;
        goto cleanup;
    }

    if (f == NULL) {
        ESP_LOGE(TAG, "Failed to open file for reading: %s", path);
        err = ESP_FAIL;
        goto cleanup;
    }

    fsize = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    switch (config_recovery_size_check(fsize)) {
    case CONFIG_LOAD_OK: break;
    case CONFIG_LOAD_CORRUPT:
        // Empty: a save cut short. The answer config_deserialize() gives an empty file, so the
        // backup is loaded and this file set aside (_load_backup).
        ESP_LOGE(TAG, "Settings file is empty: %s", path);
        err = ESP_ERR_INVALID_ARG;
        goto cleanup;
    default:
        // The size could not be read (a card error): the backup is loaded, the file left alone.
        ESP_LOGE(TAG, "Failed to get the size of: %s", path);
        err = ESP_FAIL;
        goto cleanup;
    }
    rewind(f);

    ESP_LOGD(TAG, "Allocating %ld bytes for file: %s", fsize, path);
    buffer = (char*)malloc(fsize + 1);

    if (!buffer) {
        ESP_LOGE(TAG, "Failed to allocate memory for file: %s", path);
        err = ESP_FAIL;
        goto cleanup;
    }

    result = fread(buffer, 1, fsize, f);
    buffer[fsize] = '\0';

    if (result != fsize) {
        ESP_LOGE(TAG, "Failed to read file: %s", path);
        err = ESP_FAIL;
        goto cleanup;
    }

    ESP_LOGD(TAG, "Loaded %ld bytes from %s\n%s", fsize, path, buffer);

    err = config_deserialize(cfg, buffer);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Error deserializing config file.");
        goto cleanup;
    }

    // Update config path:
    strlcpy(cfg->_filename, path, CONFIG_PATH_MAX);

    if (&Config == cfg) {
        sOnCard = true;
        _store_last_filename();
    }

cleanup:
    if (f) fclose(f);
    if (buffer) free(buffer);
    xSemaphoreGive(sFileMutex);

    return err;
}

// Write the settings text to path, keeping the file there before as path.bak. Under sFileMutex.
static esp_err_t _write_settings_file(const char* path, const char* json) {
    char bak_path[MAX_FILE_PATH_LEN + 1];
    struct stat st;
    if (!config_recovery_path(bak_path, sizeof(bak_path), path, ".bak")) {
        ESP_LOGE(TAG, "Settings file name too long: %s", path);
        return ESP_ERR_INVALID_ARG;
    }

    // The old file becomes the backup, which config_init() loads if the new one is not written.
    bool kept = false;
    if (stat(path, &st) == 0) {
        unlink(bak_path);
        if (rename(path, bak_path) != 0) {
            ESP_LOGE(TAG, "Failed to rename %s to %s", path, bak_path);
            return ESP_FAIL;
        }
        kept = true;
    }

    FILE* f = fopen(path, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Failed to open file for writing: %s", path);
        return ESP_FAIL;
    }
    bool ok = fputs(json, f) >= 0;
    long fsize = ftell(f);
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        // A file cut short would be made the backup by the next save: put the old one back.
        ESP_LOGE(TAG, "Failed to write %s", path);
        if (kept && unlink(path) == 0) rename(bak_path, path);
        return ESP_FAIL;
    }
    ESP_LOGD(TAG, "Wrote %ld bytes:\n%s", fsize, json);
    return ESP_OK;
}

esp_err_t config_save_to_sd(const char* path, config_t* cfg) {
    if (eom_hal_get_sd_size_bytes() <= 0) {
        ESP_LOGW(TAG, "Request to save to SD without SD present.");
        return ESP_ERR_INVALID_STATE;
    }

    // The text first: it needs no card, so the card is held no longer than the write.
    char* json = config_to_text(cfg);
    if (json == NULL) {
        ESP_LOGE(TAG, "Out of memory building the settings file");
        return ESP_ERR_NO_MEM;
    }

    if (!xSemaphoreTake(sFileMutex, portMAX_DELAY)) {
        ESP_LOGW(TAG, "Failed to take file lock for config save.");
        free(json);
        return ESP_ERR_TIMEOUT;
    }

    sd_display_bus_writing(true); // the screen gets its turn between two card commands
    int64_t begin = esp_timer_get_time();
    esp_err_t err = _write_settings_file(path, json);
    ESP_LOGI(
        TAG, "Settings file: %u bytes in %lld ms", (unsigned)strlen(json),
        (long long)((esp_timer_get_time() - begin) / 1000)
    );
    sd_display_bus_writing(false);
    free(json);
    sd_card_watch_used(err == ESP_OK);
    if (err == ESP_OK && &Config == cfg) sOnCard = true;

    // Update config path:
    if (err == ESP_OK && strcmp(path, cfg->_filename)) {
        strlcpy(cfg->_filename, path, CONFIG_PATH_MAX);

        // Update our last active config file:
        if (&Config == cfg) {
            _store_last_filename();
        }
    }

    xSemaphoreGive(sFileMutex);
    return err;
}

void config_load_default(config_t* cfg) {
    ESP_LOGI(TAG, "Loading default config...");
    if (cfg == &Config) sOnCard = false;
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "$version", SYSTEM_CONFIG_FILE_VERSION);
    json_to_config(root, cfg);
    SDHelper_getAbsolutePath(cfg->_filename, CONFIG_PATH_MAX, CONFIG_FILENAME);
    cJSON_Delete(root);
    if (cfg == &Config) _apply_pending_time_zone();
}