#ifndef __util__plugin_title_h
#define __util__plugin_title_h

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What to call a plugin: its display_name, or its name if it gives none. The plugin runtime then
 * has "<untitled>" as the display name (mta_parse.c). "" if there is no name either.
 */
static inline const char* plugin_title(const char* display_name, const char* name) {
    if (display_name != NULL && display_name[0] != '\0' && strcmp(display_name, "<untitled>") != 0) {
        return display_name;
    }
    return name != NULL ? name : "";
}

#ifdef __cplusplus
}
#endif

#endif
