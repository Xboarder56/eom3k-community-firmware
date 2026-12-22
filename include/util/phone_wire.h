#ifndef __util__phone_wire_h
#define __util__phone_wire_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Phone Link byte layouts (doc/BLE.md sections 3, 5 and 9): advertising data, the Info value,
 * Live notifications and Live writes. Plain data, no Bluetooth stack; the native tests compare
 * every case of test/ble_vectors/vectors.json (advertising, info, live, liveWrite).
 */

#define PHONE_PROTO_MAJOR 1
#define PHONE_PROTO_MINOR 0
#define PHONE_PROTO_STR "1.0"

#define PHONE_INFO_LEN 16
#define PHONE_LIVE_LEN 20
#define PHONE_LIVE_FORMAT 1
#define PHONE_LIVE_MAX_HZ 20
#define PHONE_LIVE_DEFAULT_HZ 10

// The service's 128-bit UUID, in the byte order of the air and of NimBLE (least significant first).
extern const uint8_t phone_wire_uuid_service[16];
// The characteristics differ from the service in bytes 12-13 (the "xxxx" of the base UUID).
void phone_wire_uuid(uint16_t short_id, uint8_t out[16]);

// Link states (Info byte 12).
#define PHONE_LINK_ALLOWED 0
#define PHONE_LINK_WAITING 1
#define PHONE_LINK_REFUSED 2

/** The 16-byte Info value. */
void phone_wire_info(uint8_t out[PHONE_INFO_LEN], uint16_t mtu, uint32_t lease_ms, uint8_t link_state);

// Live flag bits (byte 1).
#define PHONE_LIVE_F_STOP_LATCHED 0x01
#define PHONE_LIVE_F_PHONE_DRIVES 0x02
#define PHONE_LIVE_F_RECORDING 0x04
#define PHONE_LIVE_F_LOCKED 0x08
#define PHONE_LIVE_F_RHYTHMIC 0x10
#define PHONE_LIVE_F_BROADCAST_DROPPED 0x20
#define PHONE_LIVE_F_LINK_STOP 0x40
#define PHONE_LIVE_F_SENSOR_FAULT 0x80

// Live state byte: run mode in bits 0-1, automatic mode's state in bits 2-3.
#define PHONE_LIVE_RUN_MANUAL 0
#define PHONE_LIVE_RUN_AUTOMATIC 1
#define PHONE_LIVE_RUN_PLUGIN 2
#define PHONE_LIVE_CTL_RUNNING 0
#define PHONE_LIVE_CTL_COOLDOWN 1
#define PHONE_LIVE_CTL_RESUMING 2

typedef struct {
    uint32_t seq;
    uint64_t sample_ms;
    int32_t pressure;
    int32_t arousal;
    int32_t threshold;
    int32_t motor;
    uint8_t run_mode;
    uint8_t ctl;
    uint32_t denials;
    uint32_t ctl_left_ms;
    uint8_t flags;
} phone_live_t;

/** One Live notification, format 1: wraps seq and sampleMs, holds the rest to their range. */
void phone_wire_live(uint8_t out[PHONE_LIVE_LEN], const phone_live_t* r);

/**
 * A Live write (section 9.2). Returns 0 and sets *rate_hz, or the ATT error to answer: 0x0D for 0
 * or more than 2 bytes, 0x13 for a format other than 1.
 */
int phone_wire_live_write(const uint8_t* data, size_t n, uint8_t* rate_hz);

/** Advertising data: flags and the service UUID. Returns the length (21); out has room for 31. */
size_t phone_wire_adv_data(uint8_t* out);

/**
 * Scan response: the name, complete if it fits in 29 bytes, else shortened to 29 bytes less a
 * UTF-8 character cut in two. Returns the length; out has room for 31.
 */
size_t phone_wire_scan_response(const char* name, uint8_t* out);

#ifdef __cplusplus
}
#endif

#endif
