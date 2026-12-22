#ifndef __util__phone_lease_h
#define __util__phone_lease_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Phone Link lease (doc/BLE.md section 10): while "the phone drives", silence for the lease time
 * or a lost link stops the device. Pure state, no clock and no locking of its own: the caller
 * passes the time and serialises the calls. The native tests run test/ble_vectors lease cases.
 */

#define PHONE_LEASE_MIN_MS 2000
#define PHONE_LEASE_MAX_MS 10000
#define PHONE_LEASE_DEFAULT_MS 3000
#define PHONE_LEASE_TICK_MS 250

typedef struct {
    bool connected;
    bool drives;
    uint32_t last_write_ms;
} phone_lease_t;

/** A phone connected at now_ms: not driving, the write clock starts. */
void phone_lease_connect(phone_lease_t* l, uint32_t now_ms);

/** Any write from the phone (RX frame, keepalive or empty write, Stop, Live, subscription). */
void phone_lease_write(phone_lease_t* l, uint32_t now_ms);

/** setMotor from the phone: above 0 the phone drives (setMotor enters manual mode), 0 ends it. */
void phone_lease_phone_motor(phone_lease_t* l, int speed);

/** setMode from the phone: manual keeps "the phone drives", anything else ends it. */
void phone_lease_phone_mode(phone_lease_t* l, bool manual);

/**
 * "The phone drives" ends without a stop of the lease's own: any stop, another run mode, a
 * button or knob on the device, a motor or mode command from another client, a plugin.
 */
void phone_lease_end(phone_lease_t* l);

/**
 * The 250 ms check. true: the lease ran out while the phone drove; the caller stops the device
 * with source "link". "The phone drives" has ended.
 */
bool phone_lease_tick(phone_lease_t* l, uint32_t now_ms, uint32_t lease_ms);

/** The link was lost. true: the phone drove; the caller stops at once with source "link". */
bool phone_lease_link_lost(phone_lease_t* l);

/** The lease time in force for a setting: held to 2000..10000. */
uint32_t phone_lease_ms(int setting);

#ifdef __cplusplus
}
#endif

#endif
