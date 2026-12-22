#ifndef __util__plugin_toast_h
#define __util__plugin_toast_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Is a plugin's error shown on the screen? (2.1.3) Header only, no device dependencies, so the
 * native tests use it as it is.
 *
 * A message takes the next button press, so a plugin that fails on every "tick" left no press for
 * the menu that turns it off. Each plugin's errors are shown at most every PLUGIN_TOAST_MS; the log
 * has them all. Plugins are told apart by a hash of their name: a plugin's memory may be used again
 * for another one. With more than PLUGIN_TOAST_MAX failing at once, the one shown longest ago is
 * forgotten.
 */
#define PLUGIN_TOAST_MS 10000UL
#define PLUGIN_TOAST_MAX 8

typedef struct {
    struct {
        uint32_t name;
        uint32_t shown_ms;
        bool used;
    } last[PLUGIN_TOAST_MAX];
} plugin_toast_t;

/** @param name the plugin's name, or NULL. @return true: show this one. */
static inline bool plugin_toast_due(plugin_toast_t* t, const char* name, uint32_t now_ms) {
    uint32_t hash = 2166136261u; // FNV-1a
    for (const char* c = name ? name : ""; *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;

    size_t at = 0;
    for (size_t i = 0; i < PLUGIN_TOAST_MAX; i++) {
        if (t->last[i].used && t->last[i].name == hash) {
            if (now_ms - t->last[i].shown_ms < PLUGIN_TOAST_MS) return false;
            at = i;
            break;
        }
        if (!t->last[at].used) continue; // a free place, if no entry of its own follows
        if (!t->last[i].used || now_ms - t->last[i].shown_ms > now_ms - t->last[at].shown_ms) at = i;
    }
    t->last[at].name = hash;
    t->last[at].shown_ms = now_ms;
    t->last[at].used = true;
    return true;
}

#ifdef __cplusplus
}
#endif

#endif
