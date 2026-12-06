#ifndef __util__plugin_parts_h
#define __util__plugin_parts_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/**
 * The largest part mt-actions' part-by-part loader (mta_load_plugin_stream) will hold at once,
 * found without parsing or allocating: one pass over the file's text through `read`, in small
 * windows. The loader reads one member of the top-level object at a time, and the members of
 * the first "functions" and the first "events" (names compared ignoring case) one at a time; a
 * part is a member's key and value. A later member with one of those names is parsed whole, so it
 * counts as one part. Used for the free heap a live load asks for (util/plugin_live.h).
 *
 * Returns the size in bytes of the largest part, or 0 if the text is not a JSON object this scan
 * can walk (the loader then may read the file whole; the caller must count that), a top-level key
 * has a backslash escape (the loader decodes it before comparing; this scan does not), or `read`
 * failed.
 * Strings, escapes and nesting are followed as JSON has them; for any text the loader takes this
 * gives the sizes of its parts, and for one it does not it gives 0 or a size no smaller than a
 * part's (it only ever measures from a key's opening quote to the end of its value).
 */
typedef size_t (*plugin_parts_read_t)(void* user, size_t offset, void* buffer, size_t size);

size_t plugin_largest_part(plugin_parts_read_t read, void* user, size_t size);

#ifdef __cplusplus
}
#endif

#endif
