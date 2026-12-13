#include "util/plugin_config.h"

#include <limits.h>
#include <string.h>

void plugin_config_int_range(
    bool has_min, int min, bool has_max, int max, int def, int cur, int* lo, int* hi
) {
    int l = has_min ? min : INT_MIN;
    int h = has_max ? max : INT_MAX;
    if (def < l) l = def;
    if (def > h) h = def;
    if (cur < l) l = cur;
    if (cur > h) h = cur;
    *lo = l;
    *hi = h;
}

bool plugin_config_whole(double value, int* out) {
    // NaN fails both comparisons.
    if (!(value >= (double)INT_MIN && value <= (double)INT_MAX)) return false;
    int whole = (int)value;
    if ((double)whole != value) return false;
    *out = whole;
    return true;
}

bool plugin_config_lock_allows(const char* key, bool is_bool, bool value, bool changed) {
    if (!changed) return true;
    return is_bool && !value && key != NULL && strcmp(key, PLUGIN_CONFIG_ENABLED_KEY) == 0;
}

bool plugin_config_off_stops_motor(const char* name, bool was_on, bool now_on, const char* owner) {
    if (!was_on || now_on || name == NULL || owner == NULL) return false;
    return owner[0] != '\0' && strcmp(name, owner) == 0;
}
