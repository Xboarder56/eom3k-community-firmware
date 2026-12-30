#ifndef __util__accessory_remote_h
#define __util__accessory_remote_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Searching and connecting accessories for a client (bluetoothScan, bluetoothConnect, accessoryScan,
 * accessoryConnect): what may start when, what was found, how each search and connection ended. The
 * same rules for Bluetooth toys and for the accessory port, one accessory_remote_t each. No device in
 * it, for the native tests (test_accessory_remote.c); system/accessory_link.c does the work.
 *
 * Three tasks: the web server asks (accessory_remote_ask_...), the main task takes what was asked for,
 * does it and says how it ended, and the Bluetooth task adds what it finds. The caller holds one lock
 * around every call.
 */

#define ACCESSORY_FOUND_MAX 16
/** A Bluetooth search ends by itself after this. */
#define ACCESSORY_SEARCH_MS 30000u
/** The main task was held up for longer than this: what was asked for is not done any more. */
#define ACCESSORY_TAKE_MS 3000u
/** What was found is forgotten this long after the search (its memory is given back). */
#define ACCESSORY_KEEP_MS 300000u

#define ACCESSORY_NAME_MAX 31
/** "aa:bb:cc:dd:ee:ff" and its end. */
#define ACCESSORY_ADDRESS_LEN 18

typedef enum {
    ACCESSORY_NONE = 0, // nothing against it; not ended
    // Why something does not start (error codes, and the end of what was accepted before).
    ACCESSORY_UPDATING,
    ACCESSORY_LOCKED,
    ACCESSORY_SESSION_ACTIVE,
    ACCESSORY_BLUETOOTH_OFF,
    ACCESSORY_BUSY,
    ACCESSORY_NOT_FOUND,
    ACCESSORY_PHONE_SLOT,
    ACCESSORY_NO_MEMORY,
    // How a search ended.
    ACCESSORY_DONE,
    ACCESSORY_STOPPED,     // by a client
    ACCESSORY_CONNECTING,  // a connection began
    ACCESSORY_DEVICE_MENU, // a search in the device's menu took its place
    // How a connection ended.
    ACCESSORY_CONNECTED,
    ACCESSORY_NO_DRIVER,
    ACCESSORY_ALREADY_CONNECTED,
    ACCESSORY_STILL_DISCONNECTING,
    ACCESSORY_UNSUPPORTED,
    ACCESSORY_FAILED,
} accessory_code_t;

/** The stable name for clients, "" for ACCESSORY_NONE. */
const char* accessory_code_name(accessory_code_t code);

/** What the device is doing, for accessory_remote_refusal(). */
typedef struct {
    bool updating;
    bool locked;
    bool session; // automatic or plugin mode, or the motor on
    bool bluetooth_running;
    bool phone_slot; // Phone Link keeps the last link
    bool busy; // something else needs the main task or the radio
} accessory_device_t;

typedef enum {
    ACCESSORY_BT_SEARCH,
    ACCESSORY_BT_CONNECT,
    ACCESSORY_PORT_SEARCH,
    ACCESSORY_PORT_CONNECT,
} accessory_action_t;

/** Why `action` may not start now, or ACCESSORY_NONE. Asked by the command, and again by the main task. */
accessory_code_t accessory_remote_refusal(accessory_action_t action, const accessory_device_t* device);

typedef struct {
    char name[ACCESSORY_NAME_MAX + 1];
    // The address in the order it is written: six bytes of a Bluetooth address, or the bytes of an
    // address on the bus, ended by a 0. `type` is the Bluetooth address's.
    uint8_t address[6];
    uint8_t type;
    bool shortened; // only the start of a toy's name; the whole one may follow
} accessory_found_t;

typedef enum {
    ACCESSORY_IDLE = 0,
    ACCESSORY_ASKED, // for the main task
    ACCESSORY_RUNS,
} accessory_step_t;

typedef struct {
    bool wired;
    accessory_step_t search;
    accessory_step_t connect;
    accessory_code_t search_end; // of the last search; ACCESSORY_NONE while one runs or before any
    accessory_code_t result;     // of the last connection, the same
    uint8_t count;
    accessory_found_t* found; // room for ACCESSORY_FOUND_MAX, or NULL
    accessory_found_t target; // of the connection, now or last; name "" before any
    uint32_t search_ms;       // asked for or begun; the list's age counts from the end
    uint32_t connect_ms;
} accessory_remote_t;

/** The address as text. */
void accessory_remote_address(
    const accessory_remote_t* r, const accessory_found_t* item, char out[ACCESSORY_ADDRESS_LEN]
);

/**
 * Web server: a new search, with `list` (room for ACCESSORY_FOUND_MAX) for its results. One that is
 * under way goes on instead, unchanged. Returns the memory to free: `list` then, else the old list.
 */
accessory_found_t* accessory_remote_ask_search(
    accessory_remote_t* r, accessory_found_t* list, uint32_t now_ms
);

/** Web server: connect what the last search found at `address` (as text, any letter case). */
accessory_code_t accessory_remote_ask_connect(accessory_remote_t* r, const char* address, uint32_t now_ms);

typedef enum {
    ACCESSORY_TAKE_NOTHING,
    ACCESSORY_TAKE_IT,
    ACCESSORY_TAKE_LATE, // asked for too long ago; it has ended as ACCESSORY_BUSY
} accessory_take_t;

/** Main task: is there something to begin? */
accessory_take_t accessory_remote_take_search(accessory_remote_t* r, uint32_t now_ms);
accessory_take_t accessory_remote_take_connect(accessory_remote_t* r, uint32_t now_ms);

/**
 * Any task: something was found. False, and nothing changes, if no search runs (a late result), the
 * address is there already, or the list is full.
 */
bool accessory_remote_add(
    accessory_remote_t* r, const char* name, const uint8_t address[6], uint8_t type
);

/**
 * Bluetooth task: a toy was heard, in its advertisement or in its scan response. Each may have the whole
 * name, a shortened one or none (then this is not called). `wanted`: a driver plugin takes this name. A toy
 * is listed once, by the first name that is wanted; a whole name then replaces a shortened one, or takes the
 * toy off the list if no plugin takes it. Whether the list changed.
 */
bool accessory_remote_heard(
    accessory_remote_t* r, const char* name, bool shortened, bool wanted, const uint8_t address[6], uint8_t type
);

/** Main task, on every pass: why the running Bluetooth search must end now, or ACCESSORY_NONE. */
accessory_code_t accessory_remote_search_over(
    const accessory_remote_t* r, const accessory_device_t* device, uint32_t now_ms
);

/** The search, asked for or running, has ended. Nothing if there is none. */
void accessory_remote_end_search(accessory_remote_t* r, accessory_code_t why, uint32_t now_ms);
void accessory_remote_end_connect(accessory_remote_t* r, accessory_code_t result);

/** The list's memory, to free: `now` whatever its age, else once it is old. NULL if it stays. */
accessory_found_t* accessory_remote_forget(accessory_remote_t* r, bool now, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
