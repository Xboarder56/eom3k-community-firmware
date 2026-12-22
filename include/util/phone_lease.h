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

/** Who has done something to the motor: the counters of orgasm_control.h, read by the caller. */
typedef struct {
    bool manual;     // manual mode
    uint32_t stops;  // stops so far (orgasm_control_stop_count)
    uint32_t speeds; // speeds set by hand so far (orgasm_control_hand_speed_count)
} phone_motor_t;

typedef struct {
    bool connected;
    bool drives;
    uint32_t last_write_ms;
    phone_motor_t mine; // as the phone's own setMotor left it
} phone_lease_t;

/** A phone connected at now_ms: not driving, the write clock starts. */
void phone_lease_connect(phone_lease_t* l, uint32_t now_ms);

/** Any write from the phone (RX frame, keepalive or empty write, Stop, Live, subscription). */
void phone_lease_write(phone_lease_t* l, uint32_t now_ms);

/**
 * setMotor from the phone, after it has set the speed: above 0 the phone drives (setMotor enters
 * manual mode), 0 ends it.
 */
void phone_lease_phone_motor(phone_lease_t* l, int speed, const phone_motor_t* now);

/**
 * Compare with the present, often, and before phone_lease_link_lost(): "the phone drives" ends if
 * anything else has changed the motor or the mode since the phone's setMotor. That is any stop,
 * another run mode, and a speed set at the device, by another client or by a menu. A button or a
 * turn of the knob that does neither (it closes a message, moves in a menu) changes nothing here:
 * nobody at the device has taken over the motor.
 *
 * `now` may be older than the phone's last setMotor, made on another task meanwhile: it must then not
 * end that one's lease, or the motor would run on without the phone. So the caller reads `manual`
 * last, and counts that are behind the phone's are ignored.
 */
void phone_lease_seen(phone_lease_t* l, const phone_motor_t* now);

/** setMode from the phone: manual keeps "the phone drives", anything else ends it. */
void phone_lease_phone_mode(phone_lease_t* l, bool manual);

/** "The phone drives" ends without a stop of the lease's own. */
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
