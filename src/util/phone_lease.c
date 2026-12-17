#include "util/phone_lease.h"

void phone_lease_connect(phone_lease_t* l, uint32_t now_ms) {
    l->connected = true;
    l->drives = false;
    l->last_write_ms = now_ms;
}

void phone_lease_write(phone_lease_t* l, uint32_t now_ms) {
    l->last_write_ms = now_ms;
}

void phone_lease_phone_motor(phone_lease_t* l, int speed) {
    if (!l->connected) return;
    l->drives = speed > 0;
}

void phone_lease_phone_mode(phone_lease_t* l, bool manual) {
    if (!manual) l->drives = false;
}

void phone_lease_end(phone_lease_t* l) {
    l->drives = false;
}

bool phone_lease_tick(phone_lease_t* l, uint32_t now_ms, uint32_t lease_ms) {
    if (!l->connected || !l->drives) return false;
    if ((uint32_t)(now_ms - l->last_write_ms) < lease_ms) return false;
    l->drives = false;
    return true;
}

bool phone_lease_link_lost(phone_lease_t* l) {
    bool stop = l->connected && l->drives;
    l->connected = false;
    l->drives = false;
    return stop;
}

uint32_t phone_lease_ms(int setting) {
    if (setting < PHONE_LEASE_MIN_MS) return PHONE_LEASE_MIN_MS;
    if (setting > PHONE_LEASE_MAX_MS) return PHONE_LEASE_MAX_MS;
    return (uint32_t)setting;
}
