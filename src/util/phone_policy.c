#include "util/phone_policy.h"

#include <string.h>

#include "util/phone_wire.h"

// Section 11.3. A command added to the API later is not offered here until it is listed.
static const char* const ALLOWED[] = {
    "stop",          "info",          "getState",      "time",           "setTime",
    "setMotor",      "setMode",       "streamEvents",  "streamReadings", "resetDenials",
    "mark",          "calibrate",     "recordingStart", "recordingStop", "logList",
    "configList",    "configSet",     "configSave",    "configSchema",   "pluginList",
    "pluginConfig",  "pluginConfigSet", "pluginEvent", "getDevices",     "getSDStatus",
    "getWiFiStatus", "clientList",    "setLock",       "restart",        "serialCmd",
    "phoneName",
};

bool phone_policy_command_allowed(const char* name) {
    if (name == NULL) return false;
    for (size_t i = 0; i < sizeof(ALLOWED) / sizeof(ALLOWED[0]); i++) {
        if (strcmp(ALLOWED[i], name) == 0) return true;
    }
    return false;
}

// The next character of UTF-8 text; 0 for a byte that is not part of one (skipped).
static uint32_t _next_char(const unsigned char** p) {
    uint32_t c = *(*p)++;
    if (c < 0x80) return c;
    int more = c >= 0xC2 && c <= 0xDF ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0;
    if (more == 0) return 0;
    c &= 0x3Fu >> more;
    for (int i = 0; i < more; i++) {
        if (((*p)[i] & 0xC0) != 0x80) return 0;
        c = c << 6 | ((*p)[i] & 0x3F);
    }
    *p += more;
    return c;
}

// As the screen's font can draw it: ' ' for any white space, 0 for what it does not have.
static uint32_t _drawable(uint32_t c) {
    if ((c >= '\t' && c <= '\r') || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x3000) {
        return ' ';
    }
    if ((c >= 0x2018 && c <= 0x201B) || c == 0x2032) return '\'';
    if ((c >= 0x201C && c <= 0x201F) || c == 0x2033) return '"';
    if ((c >= 0x2010 && c <= 0x2015) || c == 0x2212) return '-';
    if (c == 0xAD) return 0; // a soft hyphen
    return (c >= 0x20 && c <= 0x7E) || (c > 0xA0 && c <= 0xFF) ? c : 0;
}

size_t phone_policy_name(const char* raw, char out[PHONE_NAME_MAX + 1]) {
    size_t n = 0;
    bool space = false; // one waits: written only if something follows it
    const unsigned char* p = (const unsigned char*)raw;
    while (p != NULL && *p != '\0') {
        uint32_t c = _drawable(_next_char(&p));
        if (c == 0) continue;
        if (c == ' ') {
            space = n > 0;
            continue;
        }
        if (n + (space ? 1 : 0) + (c < 0x80 ? 1 : 2) > PHONE_NAME_MAX) break;
        if (space) out[n++] = ' ';
        space = false;
        if (c < 0x80) {
            out[n++] = (char)c;
        } else {
            out[n++] = (char)(0xC0 | c >> 6);
            out[n++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[n] = '\0';
    return n;
}

bool phone_policy_name_generic(const char* name) {
    static const char* const GENERIC[] = { "android", "iphone", "ipad" };
    for (size_t i = 0; i < sizeof(GENERIC) / sizeof(GENERIC[0]); i++) {
        const char* g = GENERIC[i];
        const char* p = name;
        while (*g != '\0' && (*p == *g || (*p >= 'A' && *p <= 'Z' && *p + 32 == *g))) {
            p++;
            g++;
        }
        if (*g == '\0' && *p == '\0') return true;
    }
    return false;
}

#define PHONE_ASK_LOST_MAX 2

bool phone_name_may_ask(const phone_name_t* n, uint32_t number) {
    return n->number != number || n->unanswered < PHONE_ASK_LOST_MAX;
}

// What n held of another entry goes.
static void _name_for(phone_name_t* n, uint32_t number) {
    if (n->number == number) return;
    memset(n, 0, sizeof(*n));
    n->number = number;
}

bool phone_name_asked(phone_name_t* n, uint32_t number, phone_ask_t how) {
    _name_for(n, number);
    uint8_t was = n->unanswered;
    if (how == PHONE_ASK_ANSWERED) {
        n->unanswered = 0;
    } else if (how == PHONE_ASK_TIMEOUT) {
        n->unanswered = PHONE_ASK_LOST_MAX;
    } else if (n->unanswered < PHONE_ASK_LOST_MAX) {
        n->unanswered++;
    }
    return n->unanswered != was;
}

bool phone_name_take(phone_name_t* n, uint32_t number, const char* name, bool read) {
    _name_for(n, number);
    if (read ? name[0] == '\0' || phone_policy_name_generic(name) : n->read) return false;
    if (n->read == read && strcmp(n->name, name) == 0) return false;
    n->read = read;
    memset(n->name, 0, sizeof(n->name));
    strncpy(n->name, name, PHONE_NAME_MAX);
    return true;
}

const char* phone_name_of(const phone_name_t* n, uint32_t number) {
    return n->number == number ? n->name : "";
}

bool phone_name_keep(const phone_name_t* n, uint32_t number) {
    return n->number == number && (n->name[0] != '\0' || n->unanswered != 0);
}

int phone_policy_write_access(uint8_t link_state) {
    if (link_state == PHONE_LINK_ALLOWED) return 0;
    return link_state == PHONE_LINK_WAITING ? PHONE_ATT_ERR_WAITING : PHONE_ATT_ERR_NOT_ALLOWED;
}

bool phone_addr_eq(const phone_addr_t* a, const phone_addr_t* b) {
    return a->type == b->type && memcmp(a->val, b->val, 6) == 0;
}

int phone_policy_toy_trim(size_t n, const bool* is_phone, const bool* connected, size_t keep) {
    size_t toys = 0;
    for (size_t i = 0; i < n; i++) {
        if (!is_phone[i]) toys++;
    }
    if (toys <= keep) return -1;
    for (size_t i = 0; i < n; i++) {
        if (!is_phone[i] && !connected[i]) return (int)i;
    }
    return -1;
}

phone_full_t phone_policy_store_full(phone_role_t role) {
    return role == PHONE_ROLE_CENTRAL ? PHONE_FULL_TRIM_TOY : PHONE_FULL_REFUSE;
}

bool phone_policy_connect_ok(bool window_open, bool on_list) {
    return window_open || on_list;
}

bool phone_policy_security_expired(bool encrypted, bool window_open, uint32_t connected_ms, uint32_t now_ms) {
    if (encrypted || window_open) return false;
    return (uint32_t)(now_ms - connected_ms) >= PHONE_GATE_SECURITY_MS;
}

uint8_t phone_policy_after_encryption(const phone_gate_in_t* in) {
    if (!in->encrypted || in->key_size != 16 || !in->bonded || !in->sc) return PHONE_LINK_REFUSED;
    if (in->had_bond && in->on_list) return PHONE_LINK_ALLOWED;
    // A new pairing that came out with a listed phone's identity: another device claims it.
    if (!in->had_bond && in->on_list) return PHONE_LINK_REFUSED;
    // Not on the list: a new pairing, or an old bond that nobody allowed. Its key is right, but it gives no
    // rights: only the click of the knob does.
    if (in->window_open && !in->other_waiting) return PHONE_LINK_WAITING;
    return PHONE_LINK_REFUSED;
}

bool phone_policy_repeat_pairing_ok(bool window_open, bool on_list, bool encrypted) {
    return window_open && !on_list && !encrypted;
}

bool phone_policy_delete_bond(bool created_here, bool allowed_here) {
    return created_here && !allowed_here;
}

bool phone_policy_store_write_ok(bool record_exists, bool listed, bool writer_refused) {
    return !record_exists && !listed && !writer_refused;
}

bool phone_policy_store_delete_ok(bool listed) {
    return !listed;
}
