#ifndef __util__plugin_version_h
#define __util__plugin_version_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/plugin_parts.h"
#include <stddef.h>

/**
 * The "version" of a plugin, from its file's text through `read`, in small windows: the top-level
 * member of that name, as pluginInstall reads it from an upload. Reads no further than it (a
 * compiled plugin has it near the top) and allocates nothing. mt-actions keeps no version.
 *
 * `out` is "" if there is none, it is not a plain string, or it does not fit `out_size`.
 */
void plugin_version_read(
    plugin_parts_read_t read, void* user, size_t size, char* out, size_t out_size
);

#ifdef __cplusplus
}
#endif

#endif
