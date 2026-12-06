#include "util/plugin_parts.h"

#include <stdbool.h>
#include <strings.h>

#define WINDOW 256
#define KEY_MAX 12 // long enough for "functions" and "events"

typedef struct {
    plugin_parts_read_t read;
    void* user;
    size_t size;
    size_t at; // offset of window[0]
    size_t got;
    bool failed;
    bool key_escaped; // the last key read had a backslash escape or a raw control byte
    unsigned char window[WINDOW];
} scan_t;

// The byte at `pos`, or -1 at the end or on a failed read. Positions only go forward.
static int byte_at(scan_t* s, size_t pos) {
    if (pos >= s->size || s->failed) return -1;
    if (pos < s->at || pos >= s->at + s->got) {
        size_t want = s->size - pos < WINDOW ? s->size - pos : WINDOW;
        size_t got = s->read(s->user, pos, s->window, want);
        if (got != want) {
            s->failed = true;
            return -1;
        }
        s->at = pos;
        s->got = got;
    }
    return s->window[pos - s->at];
}

static size_t skip_ws(scan_t* s, size_t pos) {
    int c;
    while ((c = byte_at(s, pos)) >= 0 && c <= 32) pos++;
    return pos;
}

// From an opening quote to just past the closing one; copies up to KEY_MAX-1 bytes of the content
// to key (NUL-terminated, if key). 0 if it never closes.
static size_t skip_string(scan_t* s, size_t pos, char* key) {
    size_t n = 0;
    pos++;
    for (;;) {
        int c = byte_at(s, pos++);
        if (c < 0) return 0;
        if (c == '"') break;
        if (key && c < 0x20) {
            // A raw control byte (NUL too): the loader's key is a C string, so "functions\0zz"
            // is "functions" to it, but not to a compare of the bytes here.
            s->key_escaped = true;
            key[0] = '\0', key = NULL;
            continue;
        }
        if (c == '\\') {
            if (byte_at(s, pos++) < 0) return 0;
            if (key) {
                s->key_escaped = true;
                key[0] = '\0', key = NULL;
            }
            continue;
        }
        if (key && n < KEY_MAX - 1) key[n++] = (char)c;
        else if (key) key[0] = '\0', key = NULL;
    }
    if (key) key[n] = '\0';
    return pos;
}

// Past one value; 0 if malformed. Objects and arrays are matched by bracket, strings followed.
static size_t skip_value(scan_t* s, size_t pos) {
    int c = byte_at(s, pos);
    if (c == '"') return skip_string(s, pos, NULL);
    if (c == '{' || c == '[') {
        unsigned depth = 0;
        for (;;) {
            c = byte_at(s, pos);
            if (c < 0) return 0;
            if (c == '"') {
                pos = skip_string(s, pos, NULL);
                if (pos == 0) return 0;
                continue;
            }
            if (c == '{' || c == '[') depth++;
            else if (c == '}' || c == ']') {
                if (depth == 0) return 0;
                if (--depth == 0) return pos + 1;
            }
            pos++;
        }
    }
    // A number, true, false or null: up to the next delimiter.
    size_t start = pos;
    while ((c = byte_at(s, pos)) >= 0 && c > 32 && c != ',' && c != '}' && c != ']') pos++;
    return pos > start ? pos : 0;
}

// Walks the object at `pos` ('{'); for each member, the size from its key's quote to the end of
// its value, or, with split, the largest part inside "functions" and "events". 0 if malformed.
// As the loader (mta_stream.c): only the first member of each section name (case ignored) is
// read part by part; a later one with the same name is parsed whole, so it counts whole here.
// With split, a key with a backslash escape or a raw byte below 0x20 gives 0: the loader decodes
// escapes before it compares names and stops a name at a NUL, this scan does neither, and real
// plugins have neither in their keys.
static size_t walk_object(scan_t* s, size_t pos, bool split, size_t* largest) {
    bool seen_functions = false, seen_events = false;
    if (byte_at(s, pos) != '{') return 0;
    pos = skip_ws(s, pos + 1);
    if (byte_at(s, pos) == '}') return pos + 1;
    for (;;) {
        if (byte_at(s, pos) != '"') return 0;
        size_t key_at = pos;
        char key[KEY_MAX];
        s->key_escaped = false;
        pos = skip_string(s, pos, key);
        if (pos == 0) return 0;
        if (split && s->key_escaped) return 0;
        pos = skip_ws(s, pos);
        if (byte_at(s, pos) != ':') return 0;
        pos = skip_ws(s, pos + 1);
        size_t end;
        bool first_section = false;
        if (split && strcasecmp(key, "functions") == 0) {
            first_section = !seen_functions;
            seen_functions = true;
        } else if (split && strcasecmp(key, "events") == 0) {
            first_section = !seen_events;
            seen_events = true;
        }
        if (first_section && byte_at(s, pos) == '{') {
            end = walk_object(s, pos, false, largest);
        } else {
            end = skip_value(s, pos);
            if (end != 0 && end - key_at > *largest) *largest = end - key_at;
        }
        if (end == 0) return 0;
        pos = skip_ws(s, end);
        int c = byte_at(s, pos);
        if (c == '}') return pos + 1;
        if (c != ',') return 0;
        pos = skip_ws(s, pos + 1);
    }
}

size_t plugin_largest_part(plugin_parts_read_t read, void* user, size_t size) {
    scan_t s = {
        .read = read, .user = user, .size = size, .at = 0, .got = 0, .failed = false,
        .key_escaped = false,
    };
    size_t largest = 0;
    size_t pos = skip_ws(&s, 0);
    size_t end = walk_object(&s, pos, true, &largest);
    if (end == 0 || s.failed) return 0;
    return largest;
}
