#ifndef __util__json_text_h
#define __util__json_text_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * JSON written straight as text, for what is made of many plain values: the settings (file and
 * messages) and the readings. A cJSON tree of them takes a block of 44 bytes and another for the
 * name for every value, three times the text it is then printed to. The text is the same as
 * cJSON's, byte for byte (test/test_native/test_json_text.c compares them).
 *
 * The writer counts what it is given and keeps what fits, so the same function first measures
 * (out NULL) and then writes: json_text_build() does both and returns one block of the right size.
 */
typedef struct {
    char* out;    // NULL: only counting
    size_t size;  // room at `out`, terminator included
    size_t len;   // bytes of text so far, also of those that did not fit
    bool pretty;  // as cJSON_Print(): one member a line, for a file people edit
    bool members; // the object being written has members already
    int depth;
} json_text_t;

void json_text_open(json_text_t* text);  // {
void json_text_close(json_text_t* text); // }

/**
 * The name of the next member, with the comma before it. A value or json_text_open() follows.
 * `name` needs no escapes; NULL: the value stands alone, as the first of a list of members whose
 * name is written elsewhere. The functions below begin with this.
 */
void json_text_name(json_text_t* text, const char* name);

void json_text_string(json_text_t* text, const char* name, const char* value);
void json_text_int(json_text_t* text, const char* name, int64_t value);
void json_text_bool(json_text_t* text, const char* name, bool value);

/**
 * Runs `write` twice, to measure and to write, and returns the text in one block from malloc():
 * `room` free bytes, then the text with its terminator. `len` (may be NULL) gets the text's length.
 * NULL without memory, or if what `write` reads kept growing meanwhile (another task changes a
 * setting). Free the block, not the text.
 */
char* json_text_build(
    size_t room, bool pretty, void (*write)(json_text_t* text, void* arg), void* arg, size_t* len
);

#ifdef __cplusplus
}
#endif

#endif
