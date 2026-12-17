#include "util/phone_wire.h"

#include <string.h>

// e9f90001-8f0e-417a-b652-5e3dd62d6f63, least significant byte first.
const uint8_t phone_wire_uuid_service[16] = {
    0x63, 0x6f, 0x2d, 0xd6, 0x3d, 0x5e, 0x52, 0xb6, 0x7a, 0x41, 0x0e, 0x8f, 0x01, 0x00, 0xf9, 0xe9,
};

void phone_wire_uuid(uint16_t short_id, uint8_t out[16]) {
    memcpy(out, phone_wire_uuid_service, 16);
    out[12] = (uint8_t)(short_id & 0xFF);
    out[13] = (uint8_t)(short_id >> 8);
}

static void _put16(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void _put32(uint8_t* p, uint32_t v) {
    _put16(p, v & 0xFFFF);
    _put16(p + 2, v >> 16);
}

static uint32_t _hold16(int64_t v) {
    return v < 0 ? 0 : (v > 0xFFFF ? 0xFFFF : (uint32_t)v);
}

void phone_wire_info(uint8_t out[PHONE_INFO_LEN], uint16_t mtu, uint32_t lease_ms, uint8_t link_state) {
    memset(out, 0, PHONE_INFO_LEN);
    out[0] = PHONE_PROTO_MAJOR;
    out[1] = PHONE_PROTO_MINOR;
    _put16(out + 2, mtu);
    _put16(out + 4, 2048);
    _put16(out + 6, 4096);
    out[8] = 0x01; // format 1
    uint32_t units = lease_ms / 100;
    out[9] = (uint8_t)(units > 255 ? 255 : units);
    out[10] = PHONE_LIVE_MAX_HZ;
    out[11] = 0x01; // JSON over RX/TX
    out[12] = link_state;
}

void phone_wire_live(uint8_t out[PHONE_LIVE_LEN], const phone_live_t* r) {
    out[0] = PHONE_LIVE_FORMAT;
    out[1] = r->flags;
    _put16(out + 2, r->seq & 0xFFFF);
    _put32(out + 4, (uint32_t)(r->sample_ms & 0xFFFFFFFFu));
    _put16(out + 8, _hold16(r->pressure));
    _put16(out + 10, _hold16(r->arousal));
    _put16(out + 12, _hold16(r->threshold));
    out[14] = (uint8_t)(r->motor < 0 ? 0 : (r->motor > 255 ? 255 : r->motor));
    out[15] = (uint8_t)((r->run_mode & 0x03) | ((r->ctl & 0x03) << 2));
    _put16(out + 16, _hold16(r->denials));
    _put16(out + 18, _hold16(((uint64_t)r->ctl_left_ms + 99) / 100));
}

int phone_wire_live_write(const uint8_t* data, size_t n, uint8_t* rate_hz) {
    if (n == 0 || n > 2) return 0x0D;
    if (n == 2 && data[1] != PHONE_LIVE_FORMAT) return 0x13;
    uint8_t rate = data[0];
    if (rate == 0) rate = PHONE_LIVE_DEFAULT_HZ;
    if (rate > PHONE_LIVE_MAX_HZ) rate = PHONE_LIVE_MAX_HZ;
    *rate_hz = rate;
    return 0;
}

size_t phone_wire_adv_data(uint8_t* out) {
    out[0] = 0x02;
    out[1] = 0x01; // flags
    out[2] = 0x06; // LE general discoverable, no BR/EDR
    out[3] = 0x11;
    out[4] = 0x07; // complete list of 128-bit UUIDs
    memcpy(out + 5, phone_wire_uuid_service, 16);
    return 21;
}

size_t phone_wire_scan_response(const char* name, uint8_t* out) {
    size_t len = name ? strlen(name) : 0;
    uint8_t type = 0x09; // complete local name
    if (len > 29) {
        type = 0x08; // shortened local name
        len = 29;
        // Never end inside a UTF-8 character: back up over continuation bytes at the cut.
        while (len > 0 && ((uint8_t)name[len] & 0xC0) == 0x80) len--;
    }
    out[0] = (uint8_t)(len + 1);
    out[1] = type;
    if (len) memcpy(out + 2, name, len);
    return len + 2;
}
