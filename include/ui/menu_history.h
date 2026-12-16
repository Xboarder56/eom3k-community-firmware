#ifndef __ui__menu_history_h
#define __ui__menu_history_h

#include <stddef.h>

/**
 * Slots of the menu history ring (ui.c). The history wraps around after `depth` menus, so the
 * slot before 0 is depth - 1. Written as (idx + depth - 1) % depth: on an unsigned size_t,
 * (0 - 1) % 10 is SIZE_MAX % 10, which is 5 on the ESP32 (32-bit) and not 9.
 */
static inline size_t menu_history_prev(size_t idx, size_t depth) {
    return (idx % depth + depth - 1) % depth;
}

static inline size_t menu_history_next(size_t idx, size_t depth, size_t steps) {
    return (idx + steps) % depth;
}

#endif
