#include "util/ble_name_match.h"

#include <stddef.h>
#include <string.h>

bool ble_name_match(const char* name, const char* names, const char* prefix) {
    if (name == NULL) return false;
    if (prefix != NULL && prefix[0] != '\0' && strncmp(name, prefix, strlen(prefix)) == 0) return true;

    size_t length = strlen(name);
    while (names != NULL) {
        size_t part = strcspn(names, "|");
        if (part > 0 && part == length && memcmp(name, names, part) == 0) return true;
        names = names[part] == '|' ? names + part + 1 : NULL;
    }
    return false;
}
