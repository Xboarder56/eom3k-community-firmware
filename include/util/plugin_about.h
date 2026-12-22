#ifndef __util__plugin_about_h
#define __util__plugin_about_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/plugin_parts.h"
#include "util/transfer.h"
#include <stddef.h>

/** The number of the warning a plugin comes with: 8 hex digits. */
#define PLUGIN_WARNING_ID_LEN 8

/** What a plugin's file says about it and mt-actions does not keep. Each "" if it is not there. */
typedef struct {
    char version[TRANSFER_PLUGIN_VERSION_MAX + 1];
    // "warning_id": the plugin list's number for the warning shown before the install ("" for none),
    // written into the file by the list's own tool. An update with another number has a warning the
    // user has not seen.
    char warning_id[PLUGIN_WARNING_ID_LEN + 1];
} plugin_about_t;

/**
 * Reads it from the file's text through `read`, in small windows: the top-level members of those
 * names, as pluginInstall reads them from an upload. Reads no further than the later of them (the
 * list's files have both near the top) and allocates nothing. A member that is not a plain string,
 * or does not fit, counts as not there.
 */
void plugin_about_read(
    plugin_parts_read_t read, void* user, size_t size, plugin_about_t* about
);

#ifdef __cplusplus
}
#endif

#endif
