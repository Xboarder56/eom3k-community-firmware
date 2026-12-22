#ifndef __util__ble_tx_queue_h
#define __util__ble_tx_queue_h

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The writes a toy's plugin has made and that have not gone out yet, one queue per connection
 * (drivers/plugin_driver.c). No NimBLE and no locking in here, so the native tests build it as it
 * is; the caller holds the connection's tx_mutex around every call.
 *
 * Only the newest write of each kind waits. A toy with one motor so never gets outdated speeds
 * before its stop, and one with two ("Vibrate:0;" and "Rotate:0;" written in one handler) gets
 * both. The same kind is: the same characteristic, both with or both without response, and the same
 * command name (ble_tx_name_len()). Everything without a name is one kind.
 *
 * Order. A write takes the place of the waiting one of its kind, else it goes to the end. It keeps
 * the place because a kind sent back to the end at every write could wait for ever: while the
 * speed changes faster than the toy answers, the first command of the handler would always be in
 * front and the second never sent. But taking a place lets a write pass others that were written
 * before it, and what a plugin writes last (a stop) must be the last thing the toy gets. So a frame
 * that goes out while an older one still waits is kept and sent once more after that one. The toy
 * may get a value twice, never an older value of a kind after a newer one.
 */
#define BLE_TX_QUEUE_MAX 4
#define BLE_TX_FRAME_MAX 63 // bytes of one write

typedef struct {
    uint32_t seq;    // when it was written, counted; names the frame while it waits
    uint16_t handle; // the characteristic's value handle
    bool no_rsp;     // write without response
    uint8_t tries;   // times the Bluetooth stack did not take it
    uint8_t len;
    char data[BLE_TX_FRAME_MAX];
} ble_tx_frame_t;

typedef struct {
    uint32_t last_seq;
    uint8_t count;
    ble_tx_frame_t frames[BLE_TX_QUEUE_MAX]; // the next to go out first
} ble_tx_queue_t;

/**
 * Length of the command name a frame starts with, 0 if it has none.
 *
 * "Vibrate:12;" -> "Vibrate:", "Air:Level:3;" -> "Air:Level:": up to and including the last ':'.
 * "Battery;" -> the whole frame: a command without a value. A name is made of letters, digits, '_'
 * and ':', and the frame is printable text. Everything else has no name: binary data, text with a
 * line end, several commands in one frame, and single letters such as Nobra's 'a' to 'p', which
 * are values and must replace each other.
 */
size_t ble_tx_name_len(const char* data, size_t len);

/**
 * Adds a write. More than BLE_TX_FRAME_MAX bytes are cut; an empty write is ignored.
 * @return false if the queue was full and the oldest waiting write was dropped for this one.
 */
bool ble_tx_queue_push(
    ble_tx_queue_t* q, const void* data, size_t len, bool no_rsp, uint16_t handle
);

/** The next frame to go out, NULL if none. It stays in the queue: a copy is needed to send it. */
const ble_tx_frame_t* ble_tx_queue_front(const ble_tx_queue_t* q);

/**
 * What became of the frame `seq` (from ble_tx_queue_front()). All do nothing if it is no longer
 * there because a newer write has taken its place meanwhile: that one is waiting, untried.
 *
 * sent:   the stack took it. Gone, or kept at the end if an older write still waits.
 * failed: it will never be taken. Gone.
 * busy:   the stack did not take it now. It stays in front, with one more try counted.
 */
void ble_tx_queue_sent(ble_tx_queue_t* q, uint32_t seq);
void ble_tx_queue_failed(ble_tx_queue_t* q, uint32_t seq);
void ble_tx_queue_busy(ble_tx_queue_t* q, uint32_t seq);

#ifdef __cplusplus
}
#endif

#endif
