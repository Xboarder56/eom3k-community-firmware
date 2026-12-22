#include "util/plugin_list.h"
#include "util/transfer.h"
#include <stdio.h>
#include <string.h>

#define LIST_TITLE "eom-plugins "
#define LIST_FORMAT "1"
#define LIST_END "end "
#define FIELDS 7
#define ID_LEN 8

void plugin_list_begin(
    plugin_list_t* list, void (*on_entry)(const plugin_list_entry_t* entry, void* arg), void* arg
) {
    memset(list, 0, sizeof(*list));
    list->on_entry = on_entry;
    list->arg = arg;
}

static bool _digit(char c) {
    return c >= '0' && c <= '9';
}

/** A whole number of 1 to 9 digits. */
static bool _number(const char* text, uint32_t* out) {
    size_t len = strlen(text);
    if (len == 0 || len > 9) return false;
    *out = 0;
    for (; *text != '\0'; text++) {
        if (!_digit(*text)) return false;
        *out = *out * 10 + (uint32_t)(*text - '0');
    }
    return true;
}

/** Eight lower-case hex digits. */
static bool _hex32(const char* text, uint32_t* out) {
    if (strlen(text) != ID_LEN) return false;
    *out = 0;
    for (; *text != '\0'; text++) {
        if (!_digit(*text) && !(*text >= 'a' && *text <= 'f')) return false;
        *out = *out << 4 | (uint32_t)(_digit(*text) ? *text - '0' : *text - 'a' + 10);
    }
    return true;
}

static bool _has_none(const void* arg, const char* permission) {
    (void)arg;
    (void)permission;
    return true;
}

static plugin_list_state_t _line(plugin_list_t* list) {
    char* line = list->line;

    if (!list->begun) {
        if (strncmp(line, LIST_TITLE, strlen(LIST_TITLE))) return PLUGIN_LIST_BROKEN;
        uint32_t format;
        if (!_number(line + strlen(LIST_TITLE), &format)) return PLUGIN_LIST_BROKEN;
        list->begun = true;
        return strcmp(line + strlen(LIST_TITLE), LIST_FORMAT) ? PLUGIN_LIST_NEWER
                                                              : PLUGIN_LIST_READING;
    }

    uint32_t count;
    if (!strncmp(line, LIST_END, strlen(LIST_END))) {
        return _number(line + strlen(LIST_END), &count) && count == list->count
                   ? PLUGIN_LIST_ENDED
                   : PLUGIN_LIST_BROKEN;
    }

    char* field[FIELDS];
    size_t n = 0;
    for (char* at = line; at != NULL;) {
        if (n == FIELDS) return PLUGIN_LIST_BROKEN;
        field[n++] = at;
        at = strchr(at, '\t');
        if (at != NULL) *at++ = '\0';
    }
    if (n != FIELDS || list->count == PLUGIN_LIST_PLUGINS_MAX) return PLUGIN_LIST_BROKEN;

    plugin_list_entry_t entry = {
        .name = field[0],
        .version = field[1],
        .firmware = field[2],
        .warning_id = field[5],
        .permissions = field[6],
    };
    uint32_t id;
    char unread[2];
    if (!transfer_valid_plugin_name(entry.name) || !plugin_version_valid(entry.version) ||
        !plugin_version_valid(entry.firmware) || !_number(field[3], &entry.size) ||
        entry.size == 0 || entry.size > TRANSFER_PLUGIN_MAX_BYTES ||
        !_hex32(field[4], &entry.crc32) ||
        (entry.warning_id[0] != '\0' && !_hex32(entry.warning_id, &id)) ||
        // A list it can read: nothing in it is new to one who has everything.
        plugin_permissions_new(entry.permissions, _has_none, NULL, unread, sizeof(unread))) {
        return PLUGIN_LIST_BROKEN;
    }
    list->count++;
    list->on_entry(&entry, list->arg);
    return PLUGIN_LIST_READING;
}

bool plugin_list_feed(plugin_list_t* list, const char* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        // Nothing comes after the last line.
        if (list->state != PLUGIN_LIST_READING) {
            if (list->state == PLUGIN_LIST_ENDED) list->state = PLUGIN_LIST_BROKEN;
            return false;
        }
        char c = data[i];
        if (c == '\n') {
            list->line[list->len] = '\0';
            list->state = _line(list);
            list->len = 0;
        } else if ((c < ' ' && c != '\t') || c > '~' || list->len == PLUGIN_LIST_LINE_MAX) {
            list->state = PLUGIN_LIST_BROKEN;
        } else {
            list->line[list->len++] = c;
        }
    }
    return list->state == PLUGIN_LIST_READING || list->state == PLUGIN_LIST_ENDED;
}

// ---- versions ----

static bool _identifier_char(char c) {
    return _digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
}

bool plugin_version_valid(const char* text) {
    if (strlen(text) > TRANSFER_PLUGIN_VERSION_MAX) return false;
    for (int part = 0; part < 3; part++) {
        if (part > 0 && *text++ != '.') return false;
        if (!_digit(*text)) return false;
        while (_digit(*text)) text++;
    }
    if (*text == '\0') return true;
    if (*text != '-') return false;
    // Identifiers, none of them empty.
    do {
        text++;
        if (!_identifier_char(*text)) return false;
        while (_identifier_char(*text)) text++;
    } while (*text == '.');
    return *text == '\0';
}

/** The end of the part that starts at `text`: at the next '.', '-' (in the core), '+' or the end. */
static size_t _part_len(const char* text, bool core) {
    size_t n = 0;
    while (text[n] != '\0' && text[n] != '.' && text[n] != '+' && !(core && text[n] == '-')) n++;
    return n;
}

static bool _all_digits(const char* text, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (!_digit(text[i])) return false;
    }
    return len > 0;
}

static int _compare_numbers(const char* a, size_t a_len, const char* b, size_t b_len) {
    // Of any length: without their leading zeros, the longer one is the larger.
    while (a_len > 1 && *a == '0') a++, a_len--;
    while (b_len > 1 && *b == '0') b++, b_len--;
    if (a_len != b_len) return a_len < b_len ? -1 : 1;
    return strncmp(a, b, a_len);
}

static int _compare_identifiers(const char* a, size_t a_len, const char* b, size_t b_len) {
    bool a_number = _all_digits(a, a_len), b_number = _all_digits(b, b_len);
    if (a_number && b_number) return _compare_numbers(a, a_len, b, b_len);
    if (a_number != b_number) return a_number ? -1 : 1;
    int order = strncmp(a, b, a_len < b_len ? a_len : b_len);
    return order != 0 ? order : (int)a_len - (int)b_len;
}

int plugin_version_compare(const char* a, const char* b) {
    for (int part = 0; part < 3; part++) {
        size_t a_len = _part_len(a, true), b_len = _part_len(b, true);
        int order = _compare_numbers(a, a_len, b, b_len);
        if (order != 0) return order;
        a += a_len + (a[a_len] == '.');
        b += b_len + (b[b_len] == '.');
    }
    // A version without identifiers is above one with them.
    if (*a != '-' || *b != '-') return (*b == '-') - (*a == '-');
    a++;
    b++;
    for (;;) {
        size_t a_len = _part_len(a, false), b_len = _part_len(b, false);
        // Equal so far: the one with more identifiers is above.
        if (a_len == 0 || b_len == 0) return (a_len > 0) - (b_len > 0);
        int order = _compare_identifiers(a, a_len, b, b_len);
        if (order != 0) return order;
        a += a_len + (a[a_len] == '.');
        b += b_len + (b[b_len] == '.');
    }
}

plugin_firmware_t plugin_firmware_fits(const char* needed, const char* running) {
    if (plugin_version_compare(running, needed) >= 0) return PLUGIN_FIRMWARE_OK;
    // Older, but by its "-rc.1" alone, and the plugin names no test version.
    size_t core = strcspn(running, "-+");
    bool early = running[core] == '-' && strlen(needed) == core && !strncmp(needed, running, core);
    return early ? PLUGIN_FIRMWARE_EARLY : PLUGIN_FIRMWARE_OLD;
}

// ---- permissions ----

bool plugin_permissions_new(
    const char* wanted, bool (*has)(const void* arg, const char* permission), const void* arg,
    char* out, size_t out_size
) {
    const char* at = wanted;
    char permission[48];

    if (*at == '\0') return false;
    while (*at == ' ') at++;
    if (*at++ != '[') goto unread;
    while (*at == ' ') at++;
    if (*at == ']') {
        at++;
        goto end;
    }
    for (;;) {
        // A plain string: no escapes, which no permission has.
        if (*at++ != '"') goto unread;
        size_t len = strcspn(at, "\"\\");
        if (at[len] != '"' || len >= sizeof(permission)) goto unread;
        memcpy(permission, at, len);
        permission[len] = '\0';
        if (!has(arg, permission)) {
            snprintf(out, out_size, "%s", permission);
            return true;
        }
        at += len + 1;
        while (*at == ' ') at++;
        if (*at == ']') {
            at++;
            break;
        }
        if (*at++ != ',') goto unread;
        while (*at == ' ') at++;
    }
end:
    if (*at == '\0') return false;
unread:
    snprintf(out, out_size, "?");
    return true;
}
