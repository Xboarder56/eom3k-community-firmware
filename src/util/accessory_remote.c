#include "util/accessory_remote.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

const char* accessory_code_name(accessory_code_t code) {
    switch (code) {
    case ACCESSORY_NONE: return "";
    case ACCESSORY_UPDATING: return "updating";
    case ACCESSORY_LOCKED: return "locked";
    case ACCESSORY_SESSION_ACTIVE: return "session_active";
    case ACCESSORY_BLUETOOTH_OFF: return "bluetooth_off";
    case ACCESSORY_BUSY: return "busy";
    case ACCESSORY_NOT_FOUND: return "not_found";
    case ACCESSORY_PHONE_SLOT: return "phone_slot";
    case ACCESSORY_NO_MEMORY: return "no_memory";
    case ACCESSORY_DONE: return "done";
    case ACCESSORY_STOPPED: return "stopped";
    case ACCESSORY_CONNECTING: return "connecting";
    case ACCESSORY_DEVICE_MENU: return "device_menu";
    case ACCESSORY_CONNECTED: return "connected";
    case ACCESSORY_NO_DRIVER: return "no_driver";
    case ACCESSORY_ALREADY_CONNECTED: return "already_connected";
    case ACCESSORY_STILL_DISCONNECTING: return "still_disconnecting";
    case ACCESSORY_UNSUPPORTED: return "unsupported";
    case ACCESSORY_FAILED: return "failed";
    }
    return "failed";
}

accessory_code_t accessory_remote_refusal(accessory_action_t action, const accessory_device_t* device) {
    bool bluetooth = action == ACCESSORY_BT_SEARCH || action == ACCESSORY_BT_CONNECT;
    if (device->updating) return ACCESSORY_UPDATING;
    if (device->locked) return ACCESSORY_LOCKED;
    if (device->session) return ACCESSORY_SESSION_ACTIVE;
    if (bluetooth && !device->bluetooth_running) return ACCESSORY_BLUETOOTH_OFF;
    if (device->busy) return ACCESSORY_BUSY;
    if (action == ACCESSORY_BT_CONNECT && device->phone_slot) return ACCESSORY_PHONE_SLOT;
    return ACCESSORY_NONE;
}

void accessory_remote_address(
    const accessory_remote_t* r, const accessory_found_t* item, char out[ACCESSORY_ADDRESS_LEN]
) {
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < sizeof(item->address) && (!r->wired || item->address[i] != 0); i++) {
        used += snprintf(
            out + used, ACCESSORY_ADDRESS_LEN - used, i > 0 ? ":%02x" : "%02x", item->address[i]
        );
    }
}

accessory_found_t* accessory_remote_ask_search(
    accessory_remote_t* r, accessory_found_t* list, uint32_t now_ms
) {
    if (r->search != ACCESSORY_IDLE) return list;
    accessory_found_t* old = r->found;
    r->found = list;
    r->count = 0;
    r->search = ACCESSORY_ASKED;
    r->search_end = ACCESSORY_NONE;
    r->search_ms = now_ms;
    return old;
}

// The bytes of an address written as accessory_remote_address() does, in either letter case.
static bool read_address(const char* text, uint8_t out[6]) {
    memset(out, 0, 6);
    for (size_t i = 0; i < 6; i++) {
        for (int k = 0; k < 2; k++, text++) {
            if (!isxdigit((unsigned char)*text)) return false;
            int digit = isdigit((unsigned char)*text) ? *text - '0' : tolower((unsigned char)*text) - 'a' + 10;
            out[i] = (uint8_t)(out[i] << 4 | digit);
        }
        if (*text == '\0') return true;
        if (*text++ != ':') return false;
    }
    return false;
}

accessory_code_t accessory_remote_ask_connect(accessory_remote_t* r, const char* address, uint32_t now_ms) {
    if (r->connect != ACCESSORY_IDLE) return ACCESSORY_BUSY;
    uint8_t wanted[6];
    if (!read_address(address, wanted)) return ACCESSORY_NOT_FOUND;
    for (size_t i = 0; i < r->count; i++) {
        if (memcmp(r->found[i].address, wanted, sizeof(wanted)) != 0) continue;
        r->target = r->found[i];
        r->connect = ACCESSORY_ASKED;
        r->result = ACCESSORY_NONE;
        r->connect_ms = now_ms;
        return ACCESSORY_NONE;
    }
    return ACCESSORY_NOT_FOUND;
}

accessory_take_t accessory_remote_take_search(accessory_remote_t* r, uint32_t now_ms) {
    if (r->search != ACCESSORY_ASKED) return ACCESSORY_TAKE_NOTHING;
    if (now_ms - r->search_ms > ACCESSORY_TAKE_MS) {
        accessory_remote_end_search(r, ACCESSORY_BUSY, now_ms);
        return ACCESSORY_TAKE_LATE;
    }
    r->search = ACCESSORY_RUNS;
    r->search_ms = now_ms;
    return ACCESSORY_TAKE_IT;
}

accessory_take_t accessory_remote_take_connect(accessory_remote_t* r, uint32_t now_ms) {
    if (r->connect != ACCESSORY_ASKED) return ACCESSORY_TAKE_NOTHING;
    if (now_ms - r->connect_ms > ACCESSORY_TAKE_MS) {
        accessory_remote_end_connect(r, ACCESSORY_BUSY);
        return ACCESSORY_TAKE_LATE;
    }
    r->connect = ACCESSORY_RUNS;
    return ACCESSORY_TAKE_IT;
}

bool accessory_remote_add(
    accessory_remote_t* r, const char* name, const uint8_t address[6], uint8_t type
) {
    if (r->search != ACCESSORY_RUNS || r->found == NULL || r->count >= ACCESSORY_FOUND_MAX) return false;
    for (size_t i = 0; i < r->count; i++) {
        if (memcmp(r->found[i].address, address, sizeof(r->found[i].address)) == 0) return false;
    }
    accessory_found_t* item = &r->found[r->count++];
    memset(item, 0, sizeof(*item));
    strncpy(item->name, name, ACCESSORY_NAME_MAX);
    memcpy(item->address, address, sizeof(item->address));
    item->type = type;
    return true;
}

bool accessory_remote_heard(
    accessory_remote_t* r, const char* name, bool shortened, bool wanted, const uint8_t address[6], uint8_t type
) {
    if (r->search != ACCESSORY_RUNS || r->found == NULL) return false;
    for (size_t i = 0; i < r->count; i++) {
        accessory_found_t* item = &r->found[i];
        if (memcmp(item->address, address, sizeof(item->address)) != 0) continue;
        if (shortened || !item->shortened) return false;
        if (wanted) {
            memset(item->name, 0, sizeof(item->name));
            strncpy(item->name, name, ACCESSORY_NAME_MAX);
            item->shortened = false;
        } else {
            r->count--;
            memmove(item, item + 1, (r->count - i) * sizeof(*item));
        }
        return true;
    }
    if (!wanted || !accessory_remote_add(r, name, address, type)) return false;
    r->found[r->count - 1].shortened = shortened;
    return true;
}

accessory_code_t accessory_remote_search_over(
    const accessory_remote_t* r, const accessory_device_t* device, uint32_t now_ms
) {
    if (r->search != ACCESSORY_RUNS) return ACCESSORY_NONE;
    if (device->updating) return ACCESSORY_UPDATING;
    if (!device->bluetooth_running) return ACCESSORY_BLUETOOTH_OFF;
    if (device->session) return ACCESSORY_SESSION_ACTIVE;
    // A lock that comes during a search does not end it: it only listens.
    return now_ms - r->search_ms >= ACCESSORY_SEARCH_MS ? ACCESSORY_DONE : ACCESSORY_NONE;
}

void accessory_remote_end_search(accessory_remote_t* r, accessory_code_t why, uint32_t now_ms) {
    if (r->search == ACCESSORY_IDLE) return;
    r->search = ACCESSORY_IDLE;
    r->search_end = why;
    r->search_ms = now_ms;
}

void accessory_remote_end_connect(accessory_remote_t* r, accessory_code_t result) {
    if (r->connect == ACCESSORY_IDLE) return;
    r->connect = ACCESSORY_IDLE;
    r->result = result;
}

accessory_found_t* accessory_remote_forget(accessory_remote_t* r, bool now, uint32_t now_ms) {
    if (r->search != ACCESSORY_IDLE) return NULL;
    if (!now && now_ms - r->search_ms < ACCESSORY_KEEP_MS) return NULL;
    accessory_found_t* list = r->found;
    r->found = NULL;
    r->count = 0;
    return list;
}
