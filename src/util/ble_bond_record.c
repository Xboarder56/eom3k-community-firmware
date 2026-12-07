#include "util/ble_bond_purge.h"

#include <string.h>

bool ble_bond_record_is_stale(
    const char* key, size_t size, const ble_bond_record_kind_t* kinds, size_t kind_count
) {
    if (key == NULL) return false;

    for (size_t i = 0; i < kind_count; i++) {
        size_t prefix_len = strlen(kinds[i].prefix);
        if (strncmp(key, kinds[i].prefix, prefix_len) != 0 || key[prefix_len] != '_') continue;

        // NimBLE writes "<prefix>_<index>" (get_nvs_key_string, ble_store_nvs.c).
        const char* digit = key + prefix_len + 1;
        if (*digit == '\0') continue;
        while (*digit >= '0' && *digit <= '9') digit++;
        if (*digit != '\0') continue;

        return size != kinds[i].size;
    }

    return false;
}
