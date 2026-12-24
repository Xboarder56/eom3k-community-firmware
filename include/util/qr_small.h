#ifndef __util__qr_small_h
#define __util__qr_small_h

/**
 * A small QR code, made on the device: versions 1 to 3 (21, 25 or 29 modules a side), error
 * correction M, byte mode. That holds 14, 26 or 42 bytes, which is what WiFi Setup shows: a Wi-Fi
 * network with its password, or a short address. Plain C, tested on a computer against a second
 * encoder and a decoder (tools/qr_small_check.py).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define QR_SMALL_MAX_SIZE 29
#define QR_SMALL_MAX_BYTES 42

typedef struct {
    uint8_t size;                    // modules a side; 0: no code
    uint8_t mask;                    // the mask pattern chosen, 0 to 7
    uint32_t row[QR_SMALL_MAX_SIZE]; // bit x of row[y] set: that module is dark
} qr_small_t;

// The smallest code that holds `len` bytes of `text`. False, and size 0, when it is too long.
bool qr_small_encode(const char* text, size_t len, qr_small_t* out);

static inline bool qr_small_dark(const qr_small_t* q, int x, int y) {
    return (q->row[y] >> x) & 1u;
}

#endif
