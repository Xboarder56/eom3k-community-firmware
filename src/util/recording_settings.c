#include "util/recording_settings.h"
#include "util/recording_csv.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const char* key;
    uint16_t offset;
    uint8_t size;
} setting_t;

#define REC_SETTING_ROW(field) { #field, offsetof(config_t, field), REC_SETTING_SIZE(field) },
static const setting_t SETTINGS[] = { RECORDING_SETTINGS(REC_SETTING_ROW) };

_Static_assert(sizeof(SETTINGS) / sizeof(SETTINGS[0]) == REC_SETTINGS_COUNT, "one row per setting");
_Static_assert(REC_SETTINGS_COUNT < REC_CHANGES, "the ring must hold the whole list");
_Static_assert((REC_CHANGES & (REC_CHANGES - 1)) == 0, "REC_CHANGES must be a power of two");
_Static_assert(sizeof(config_t) <= UINT16_MAX, "offset is 16 bits");
_Static_assert(sizeof(bool) == 1 && sizeof(int) == 4, "the sizes of REC_SETTING_SIZE");

// Read once: another task may store a new value at any moment.
static uint32_t value_of(const config_t* cfg, const setting_t* setting) {
    const volatile void* at = (const volatile char*)cfg + setting->offset;
    return setting->size == 1 ? *(const volatile uint8_t*)at : (uint32_t)*(const volatile int*)at;
}

static bool push(recording_settings_t* settings, size_t index, uint32_t value, uint32_t row) {
    uint32_t head = settings->head; // only this side writes it
    uint32_t tail = __atomic_load_n(&settings->tail, __ATOMIC_ACQUIRE);
    if (head - tail >= REC_CHANGES) return false;
    volatile uint32_t* change = settings->store->changes[head % REC_CHANGES];
    change[0] = row << 8 | (uint32_t)index;
    change[1] = value;
    // The change is written before the consumer can see the new head.
    __atomic_store_n(&settings->head, head + 1, __ATOMIC_RELEASE);
    settings->store->said[index] = value;
    return true;
}

void recording_settings_start(
    recording_settings_t* settings, recording_settings_store_t* store, const config_t* cfg,
    recording_plugin_at_t plugin_at
) {
    *settings = (recording_settings_t){ .store = store, .plugin_at = plugin_at };
    for (size_t i = 0; i < REC_SETTINGS_COUNT; i++) {
        push(settings, i, value_of(cfg, &SETTINGS[i]), 0);
    }
}

void recording_settings_step(recording_settings_t* settings, const config_t* cfg, uint32_t row) {
    const volatile uint32_t* said = settings->store->said;
    for (size_t i = 0; i < REC_SETTINGS_COUNT; i++) {
        uint32_t value = value_of(cfg, &SETTINGS[i]);
        if (value != said[i] && !push(settings, i, value, row)) return;
    }
}

// Adds `name` behind a "|". False, and nothing added, if it does not fit.
static bool add_name(char* text, size_t* len, const char* name) {
    size_t more = strlen(name);
    if (*len + (*len > 0) + more > REC_NAMES_MAX) return false;
    if (*len > 0) text[(*len)++] = '|';
    memcpy(text + *len, name, more + 1);
    *len += more;
    return true;
}

size_t recording_settings_names(
    recording_settings_t* settings, uint32_t row, char* text, size_t len, size_t size
) {
    if (size <= REC_NAMES_MAX) return len;
    char name[80]; // "plugin:", 32, "=" and 23 characters at most; a setting's is shorter
    if (!settings->begun) {
        snprintf(name, sizeof(name), "settings=%d", (int)REC_SETTINGS_COUNT);
        add_name(text, &len, name);
        settings->begun = true;
    }

    uint32_t head = __atomic_load_n(&settings->head, __ATOMIC_ACQUIRE);
    uint32_t tail = settings->tail; // only this side writes it
    for (; tail != head; tail++) {
        const volatile uint32_t* change = settings->store->changes[tail % REC_CHANGES];
        uint32_t at = change[0];
        // Not before the row it counts from (row numbers are compared in 24 bits).
        if ((int32_t)((row << 8) - (at & ~0xFFu)) < 0) break;
        snprintf(name, sizeof(name), "set:%s=%d", SETTINGS[at & 0xFFu].key, (int)change[1]);
        if (!add_name(text, &len, name)) break;
        if (settings->listed < REC_SETTINGS_COUNT) settings->listed++;
        // The change is read before the producer may write over it.
        __atomic_store_n(&settings->tail, tail + 1, __ATOMIC_RELEASE);
    }

    while (settings->listed == REC_SETTINGS_COUNT && settings->plugin_at != NULL) {
        char plugin[33] = "", version[24] = "";
        if (!settings->plugin_at(
                settings->plugins, plugin, sizeof(plugin), version, sizeof(version)
            )) {
            settings->plugin_at = NULL;
            break;
        }
        recording_csv_clean(plugin);
        recording_csv_clean(version);
        snprintf(name, sizeof(name), "plugin:%s=%s", plugin, version);
        if (!add_name(text, &len, name)) break;
        settings->plugins++;
    }
    return len;
}

const char* recording_settings_key(size_t index) {
    return index < REC_SETTINGS_COUNT ? SETTINGS[index].key : NULL;
}
