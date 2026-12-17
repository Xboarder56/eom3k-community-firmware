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
};

bool phone_policy_command_allowed(const char* name) {
    if (name == NULL) return false;
    for (size_t i = 0; i < sizeof(ALLOWED) / sizeof(ALLOWED[0]); i++) {
        if (strcmp(ALLOWED[i], name) == 0) return true;
    }
    return false;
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
    if (!in->had_bond && in->window_open && !in->other_waiting) return PHONE_LINK_WAITING;
    return PHONE_LINK_REFUSED;
}

bool phone_policy_delete_bond(bool created_here, bool allowed_here) {
    return created_here && !allowed_here;
}

bool phone_policy_store_write_ok(
    bool record_exists, const phone_store_writer_t* writers, size_t n
) {
    for (size_t i = 0; i < n; i++) {
        if (writers[i].refused) return false;
    }
    if (!record_exists) return true;
    if (n == 0) return false; // only a pairing writes these: no connection known, keep the record
    for (size_t i = 0; i < n; i++) {
        if (!writers[i].connect_id_same || !writers[i].bonded_at_connect) return false;
    }
    return true;
}
