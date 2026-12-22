#include "util/json_text.h"
#include <stdlib.h>
#include <string.h>

static void put(json_text_t* t, const char* bytes, size_t n) {
    if (t->out != NULL && t->len + n < t->size) memcpy(t->out + t->len, bytes, n);
    t->len += n;
}

static void put_char(json_text_t* t, char c) {
    put(t, &c, 1);
}

static void put_tabs(json_text_t* t, int n) {
    while (n-- > 0) put_char(t, '\t');
}

// As cJSON's print_string_ptr(): the common escapes as two characters, any other control character
// as \u00xx, everything else as it is.
static void put_string(json_text_t* t, const char* s) {
    put_char(t, '"');
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        char escape = 0;
        switch (c) {
        case '"': escape = '"'; break;
        case '\\': escape = '\\'; break;
        case '\b': escape = 'b'; break;
        case '\f': escape = 'f'; break;
        case '\n': escape = 'n'; break;
        case '\r': escape = 'r'; break;
        case '\t': escape = 't'; break;
        default: break;
        }
        if (escape != 0) {
            char two[2] = { '\\', escape };
            put(t, two, 2);
        } else if (c < 0x20) {
            char six[6] = { '\\', 'u', '0', '0', (char)('0' + (c >> 4)), "0123456789abcdef"[c & 0xF] };
            put(t, six, 6);
        } else {
            put_char(t, (char)c);
        }
    }
    put_char(t, '"');
}

void json_text_open(json_text_t* t) {
    put_char(t, '{');
    if (t->pretty) put_char(t, '\n');
    t->depth++;
    t->members = false;
}

void json_text_close(json_text_t* t) {
    t->depth--;
    if (t->pretty) {
        if (t->members) put_char(t, '\n');
        put_tabs(t, t->depth);
    }
    put_char(t, '}');
    t->members = true; // of the object around this one
}

void json_text_name(json_text_t* t, const char* name) {
    if (t->members) {
        put_char(t, ',');
        if (t->pretty) put_char(t, '\n');
    }
    t->members = true;
    if (t->pretty) put_tabs(t, t->depth);
    if (name == NULL) return;
    put_char(t, '"');
    put(t, name, strlen(name));
    put(t, "\":", 2);
    if (t->pretty) put_char(t, '\t');
}

void json_text_string(json_text_t* t, const char* name, const char* value) {
    json_text_name(t, name);
    put_string(t, value);
}

void json_text_int(json_text_t* t, const char* name, int64_t value) {
    // From the last digit. By hand: printf takes about 1 KB of the caller's stack.
    char digits[20];
    size_t at = sizeof(digits);
    uint64_t left = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
    do {
        digits[--at] = (char)('0' + left % 10);
        left /= 10;
    } while (left > 0);
    if (value < 0) digits[--at] = '-';
    json_text_name(t, name);
    put(t, digits + at, sizeof(digits) - at);
}

void json_text_bool(json_text_t* t, const char* name, bool value) {
    json_text_name(t, name);
    put(t, value ? "true" : "false", value ? 4 : 5);
}

char* json_text_build(
    size_t room, bool pretty, void (*write)(json_text_t* text, void* arg), void* arg, size_t* len
) {
    // Three tries: a value that another task changes between the two passes can be longer.
    for (int tries = 0; tries < 3; tries++) {
        json_text_t measure = { .pretty = pretty };
        write(&measure, arg);

        char* block = malloc(room + measure.len + 1);
        if (block == NULL) return NULL;

        json_text_t text = { .out = block + room, .size = measure.len + 1, .pretty = pretty };
        write(&text, arg);
        if (text.len < text.size) {
            text.out[text.len] = '\0';
            if (len != NULL) *len = text.len;
            return block;
        }
        free(block);
    }
    return NULL;
}
