#ifndef __util__phone_policy_h
#define __util__phone_policy_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Phone Link decisions with no Bluetooth stack in them (doc/BLE.md sections 11.3, 13.2, 13.5):
 * the command allow-list, the bond store policy and the pairing gate. Host-tested.
 */

/* ---- Commands (section 11.3) ---- */

/** Whether a known API command is offered over Bluetooth. Anything not listed is not. */
bool phone_policy_command_allowed(const char* name);

/* ---- The phone's name (section 13.6) ---- */

// Longest name kept, in bytes of UTF-8. The menu's row has 20 characters; a longer one scrolls.
#define PHONE_NAME_MAX 32

/**
 * A name from the phone (its own, or the page's phoneName) made safe to store and to draw: what the
 * screen's font has (printable ASCII and U+00A1 to U+00FF, as UTF-8). Typographic quotes and dashes become
 * plain ones, white space becomes one space, anything else is left out. No space at either end, at
 * most PHONE_NAME_MAX bytes, whole characters. raw may be NULL. Returns the length; 0: no name.
 */
size_t phone_policy_name(const char* raw, char out[PHONE_NAME_MAX + 1]);

/** A name that says no more than the kind of phone ("Android", "iPhone", "iPad"). */
bool phone_policy_name_generic(const char* name);

/** What is known about one listed phone's name; it belongs to the entry with this pairing number. */
typedef struct {
    uint32_t number;
    uint8_t read;       // the phone's own name, read from it; else what its page said
    uint8_t unanswered; // links that ended with the question for the name open, in a row
    char name[PHONE_NAME_MAX + 1];
} phone_name_t;

/**
 * Whether to ask the phone for its name. An answer that never comes costs the link (NimBLE closes it
 * after 30 s), so a phone that let the question run out, or whose link ended twice with it open, is
 * not asked again until it is forgotten and paired anew.
 */
bool phone_name_may_ask(const phone_name_t* n, uint32_t number);

typedef enum {
    PHONE_ASK_ANSWERED = 0, // with a name or with an error
    PHONE_ASK_LINK_LOST,
    PHONE_ASK_TIMEOUT,
} phone_ask_t;

/** How the question ended. True: n has changed. */
bool phone_name_asked(phone_name_t* n, uint32_t number, phone_ask_t how);

/**
 * A name as phone_policy_name() left it, read from the phone or from its page. The page's never
 * replaces one that was read; an empty or generic one that was read changes nothing. True: n has changed.
 */
bool phone_name_take(phone_name_t* n, uint32_t number, const char* name, bool read);

/** The name for the entry with this number, "" without one. */
const char* phone_name_of(const phone_name_t* n, uint32_t number);

/** Whether n holds anything to store for the entry with this number. */
bool phone_name_keep(const phone_name_t* n, uint32_t number);

/* ---- Errors (sections 6.1, 7, 11.4) ---- */

#define PHONE_ERR_FRAME "{\"error\":\"Bluetooth frame error\",\"code\":\"ble_frame_error\"}"
#define PHONE_ERR_TOO_LARGE "{\"error\":\"Frame too large\",\"code\":\"frame_too_large\"}"
#define PHONE_ERR_BUSY "{\"error\":\"Busy\",\"code\":\"ble_busy\"}"
#define PHONE_ERR_REPLY_TOO_LARGE \
    "{\"error\":\"Reply too large for Bluetooth\",\"code\":\"reply_too_large\"}"
#define PHONE_ERR_NO_MEMORY "{\"error\":\"Out of memory\",\"code\":\"no_memory\"}"
#define PHONE_ERR_STOPPED_TEXT "Stopped before it ran"
#define PHONE_ERR_STOPPED_CODE "stopped"
#define PHONE_ERR_STOPPED \
    "{\"error\":\"" PHONE_ERR_STOPPED_TEXT "\",\"code\":\"" PHONE_ERR_STOPPED_CODE "\"}"
#define PHONE_ERR_NOT_OVER_BLE_TEXT "Not available over Bluetooth"
#define PHONE_ERR_NOT_OVER_BLE_CODE "not_over_ble"
#define PHONE_ERR_ONLY_OVER_BLE_TEXT "Only over Bluetooth Remote"
#define PHONE_ERR_ONLY_OVER_BLE_CODE "only_over_ble"

/* ---- Access (section 4.1) ---- */

#define PHONE_ATT_ERR_WAITING 0x80
#define PHONE_ATT_ERR_NOT_ALLOWED 0x81

/** The ATT answer to an RX, Stop or Live write in a link state: 0 (handle it), 0x80 or 0x81. */
int phone_policy_write_access(uint8_t link_state);

/* ---- Bond store (section 13.5) ---- */

typedef struct {
    uint8_t type;
    uint8_t val[6];
} phone_addr_t;

bool phone_addr_eq(const phone_addr_t* a, const phone_addr_t* b);

typedef enum {
    PHONE_ROLE_NONE = 0, // no such connection
    PHONE_ROLE_CENTRAL,  // we connected: a toy
    PHONE_ROLE_PERIPHERAL, // it connected to us: a phone
} phone_role_t;

// Most toy bonds kept: the other two of the store's five are the phones'.
#define PHONE_POLICY_TOY_BONDS 3

/**
 * The toy bond to delete, or -1. bonds: the store's bonds, oldest first; is_phone[i]: bond i is on
 * the phone list or is the phone waiting for its click; connected[i]: bond i has a connection.
 * keep: the number of toy bonds that may stay (3 before a new toy pairs: one is about to be added;
 * 3 after a toy's ENC_CHANGE). Deletes the oldest toy bond that is not connected while more than
 * keep toy bonds exist; -1 when within the share or when every toy bond is connected.
 */
int phone_policy_toy_trim(size_t n, const bool* is_phone, const bool* connected, size_t keep);

typedef enum {
    PHONE_FULL_REFUSE = 0, // return non-zero: the pairing fails
    PHONE_FULL_TRIM_TOY,   // delete the toy bond phone_policy_toy_trim() picks, then return 0
} phone_full_t;

/** BLE_STORE_EVENT_FULL: a phone (or an unknown connection) is refused; a toy trims. */
phone_full_t phone_policy_store_full(phone_role_t role);

/* ---- Pairing gate (section 13.2) ---- */

#define PHONE_GATE_WINDOW_MS 60000
#define PHONE_GATE_PROMPT_MS 30000
#define PHONE_GATE_SECURITY_MS 10000

/** At BLE_GAP_EVENT_CONNECT: keep the link (true) or disconnect it at once (false). */
bool phone_policy_connect_ok(bool window_open, bool on_list);

/** The security timer: close a link that is still not encrypted. */
bool phone_policy_security_expired(bool encrypted, bool window_open, uint32_t connected_ms, uint32_t now_ms);

typedef struct {
    bool encrypted;
    uint8_t key_size;
    bool bonded;
    bool sc;          // the stored bond came from LE Secure Connections
    bool had_bond;    // a bond existed for this identity at CONNECT
    bool on_list;     // the identity is on the phone list
    bool window_open; // Pair a Phone is open
    bool other_waiting; // another phone already waits for its click
} phone_gate_in_t;

/**
 * A device with a bond asks to pair anew (its system has forgotten the key): may the old bond go? Only with
 * Pair a Phone open, never a listed phone's, and not on a link already encrypted: the question on the device is
 * about the bond that link has.
 */
bool phone_policy_repeat_pairing_ok(bool window_open, bool on_list, bool encrypted);

/** The deferred check after ENC_CHANGE: PHONE_LINK_ALLOWED, _WAITING or _REFUSED. */
uint8_t phone_policy_after_encryption(const phone_gate_in_t* in);

/**
 * On DISCONNECT (13.2 rule 5): delete the bond if this connection created it (the store guard saw
 * it write a record that did not exist) and the phone was not allowed on it (gate or knob). Never
 * decided by the list: a listed identity may have been claimed by another device.
 */
bool phone_policy_delete_bond(bool created_here, bool allowed_here);

/* ---- Store guard (13.2 rule 8) ---- */

/**
 * Whether NimBLE may write a security record (ours or the peer's). Refused: over an existing
 * record (a toy that pairs again has its bond deleted first; a phone never pairs again, rule 4),
 * for an identity on the phone list (a phone is listed only after its keys are stored, so any
 * later write for that identity comes from another device), and for a connection Phone Link
 * turned away (writer_refused, rule 7).
 */
bool phone_policy_store_write_ok(bool record_exists, bool listed, bool writer_refused);

/**
 * Whether a security record may be deleted: never for an identity on the phone list, whoever asks
 * (a toy's repeat pairing or refused key, the toy trim). Forget takes the phone off the list
 * first.
 */
bool phone_policy_store_delete_ok(bool listed);

#ifdef __cplusplus
}
#endif

#endif
