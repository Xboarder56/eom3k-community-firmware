#ifndef __util__phone_frame_h
#define __util__phone_frame_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Phone Link frames (doc/BLE.md section 6): one JSON message cut into ATT writes (RX, phone to
 * device) or notifications (TX, device to phone). Plain data and arithmetic, no Bluetooth stack,
 * so the native tests run every case of test/ble_vectors/vectors.json (framing.encode,
 * framing.decode).
 *
 *  byte 0      bit 7 S (first frame), bit 6 E (last frame), bits 0-5 counter (mod 64)
 *  bytes 1-2   message length, uint16 little endian; only in a first frame
 *  then        message bytes, at least one
 */

#define PHONE_FRAME_S 0x80
#define PHONE_FRAME_E 0x40
#define PHONE_FRAME_COUNTER_MASK 0x3F
// Bytes before the message in a first frame.
#define PHONE_FRAME_FIRST_HEADER 3

// Largest message each way (Info bytes 4-7).
#define PHONE_FRAME_MAX_MESSAGE_IN 2048
#define PHONE_FRAME_MAX_MESSAGE_OUT 4096
// Largest frame each way, whatever the MTU.
#define PHONE_FRAME_MAX_FRAME_IN 512
#define PHONE_FRAME_MAX_FRAME_OUT 244
// A message in progress that gets no data frame for this long is dropped (rule 4).
#define PHONE_FRAME_TIMEOUT_MS 5000

/** F: the largest frame for an ATT MTU, phone to device (inbound) or device to phone. */
size_t phone_frame_size(uint16_t mtu, bool inbound);

/* ---- Sending ---- */

typedef struct {
    const uint8_t* msg;
    size_t len;
    size_t off; // message bytes already sent
} phone_frame_tx_t;

void phone_frame_tx_begin(phone_frame_tx_t* tx, const uint8_t* msg, size_t len);

/** Every byte of the message has gone out. */
bool phone_frame_tx_done(const phone_frame_tx_t* tx);

/**
 * Builds the next frame (with frame size f, at least 4, and the direction's counter) into out,
 * which has room for f bytes. Nothing changes: phone_frame_tx_commit() only once the frame was
 * handed to the stack, so a frame that could not be sent is built again the same way. Returns
 * the frame's length, 0 when done or when f is below 4.
 */
size_t phone_frame_tx_build(const phone_frame_tx_t* tx, uint8_t counter, size_t f, uint8_t* out);

/** The frame of length frame_len built last went out: advances the message and the counter. */
void phone_frame_tx_commit(phone_frame_tx_t* tx, uint8_t* counter, size_t frame_len);

/* ---- Receiving ---- */

typedef enum {
    PHONE_FRAME_OUT_MESSAGE,    // a complete message (phone_frame_result_t.message)
    PHONE_FRAME_OUT_KEEPALIVE,  // a one-byte write
    PHONE_FRAME_OUT_FRAME_ERROR, // drop: send ble_frame_error
    PHONE_FRAME_OUT_TOO_LARGE,  // drop: send frame_too_large
    PHONE_FRAME_OUT_NO_MEMORY,  // the message's buffer could not be had: send no_memory
} phone_frame_out_t;

typedef struct {
    uint8_t count;
    phone_frame_out_t out[3];
    // With PHONE_FRAME_OUT_MESSAGE: the message, zero-terminated (one byte more than its
    // length), allocated with malloc. The caller owns it from now on and frees it.
    uint8_t* message;
    size_t message_len;
} phone_frame_result_t;

typedef struct {
    uint8_t* buf; // the message in progress, NULL if none
    uint16_t len; // its announced length
    uint16_t got; // bytes received so far
    uint8_t expect; // counter expected next
    uint32_t last_ms; // time of its last data frame
} phone_frame_rx_t;

#define PHONE_FRAME_RX_INIT { NULL, 0, 0, 0, 0 }

/**
 * One write to RX at now_ms (section 6.1). max_message is the inbound limit (2048). Drops a
 * message in progress that timed out first (rule 4). At most three outputs.
 */
void phone_frame_rx_write(
    phone_frame_rx_t* rx, const uint8_t* data, size_t n, uint32_t now_ms, size_t max_message,
    phone_frame_result_t* result
);

/** Rule 4 on its own: true if a message in progress timed out and was dropped. */
bool phone_frame_rx_poll(phone_frame_rx_t* rx, uint32_t now_ms);

/** Whether a message is being received. */
bool phone_frame_rx_busy(const phone_frame_rx_t* rx);

/** Forgets (and frees) a message in progress: a new connection. */
void phone_frame_rx_reset(phone_frame_rx_t* rx);

#ifdef __cplusplus
}
#endif

#endif
