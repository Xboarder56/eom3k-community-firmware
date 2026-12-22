#ifndef __util__json_print_h
#define __util__json_print_h

#ifdef __cplusplus
extern "C" {
#endif

#include "cJSON.h"
#include <stdbool.h>
#include <stddef.h>

/**
 * About how many bytes `item` takes printed without whitespace, terminator included. Strings and
 * whole numbers are counted exactly, other numbers as the 25 bytes they take at most.
 */
size_t json_print_size_hint(const cJSON* item);

/**
 * Print `item` without whitespace, like cJSON_PrintUnformatted(), into a buffer sized up front.
 *
 * cJSON_PrintUnformatted() starts with 256 bytes and doubles what it needs each time it runs
 * out, then copies the result into a block of the exact size: a 3 KB reply takes about 9 KB of
 * heap while it is printed, in blocks of up to 6 KB. This takes the size of the reply and a
 * little more, in one block. A wrong hint costs memory and nothing else: the buffer still grows
 * as needed.
 *
 * Returns NULL without memory. Free the result with cJSON_free().
 */
char* json_print_compact(const cJSON* item);

/**
 * The same with `room` free bytes in front of the text, for a header that goes out with it. Returns
 * the block, whose text starts at block + room; free the block with cJSON_free().
 */
char* json_print_with_room(const cJSON* item, size_t room);

/**
 * Add `text`, a block from malloc(), to `object` under `name` without copying it: as a string
 * (`raw` false; cJSON escapes it when printing) or as JSON to be printed as it is (`raw` true).
 * The object owns the block from then on and frees it with the reply.
 *
 * Returns false without memory, and then `text` has been freed too: either way the caller must
 * not touch it again.
 */
bool json_add_owned(cJSON* object, const char* name, char* text, bool raw);

#ifdef __cplusplus
}
#endif

#endif
