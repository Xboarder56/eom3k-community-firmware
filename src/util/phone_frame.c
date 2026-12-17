#include "util/phone_frame.h"

#include <stdlib.h>
#include <string.h>

size_t phone_frame_size(uint16_t mtu, bool inbound) {
    size_t cap = inbound ? PHONE_FRAME_MAX_FRAME_IN : PHONE_FRAME_MAX_FRAME_OUT;
    size_t f = mtu > 3 ? (size_t)mtu - 3 : 0;
    return f < cap ? f : cap;
}

/* ---- Sending ---- */

void phone_frame_tx_begin(phone_frame_tx_t* tx, const uint8_t* msg, size_t len) {
    tx->msg = msg;
    tx->len = len;
    tx->off = 0;
}

bool phone_frame_tx_done(const phone_frame_tx_t* tx) {
    return tx->off >= tx->len;
}

size_t phone_frame_tx_build(const phone_frame_tx_t* tx, uint8_t counter, size_t f, uint8_t* out) {
    if (f < 4 || phone_frame_tx_done(tx) || tx->len > 0xFFFF) return 0;

    bool first = tx->off == 0;
    size_t head = first ? 3 : 1;
    size_t left = tx->len - tx->off;
    size_t take = left < f - head ? left : f - head;
    bool last = take == left;

    out[0] = (uint8_t)((first ? PHONE_FRAME_S : 0) | (last ? PHONE_FRAME_E : 0) |
                       (counter & PHONE_FRAME_COUNTER_MASK));
    if (first) {
        out[1] = (uint8_t)(tx->len & 0xFF);
        out[2] = (uint8_t)(tx->len >> 8);
    }
    memcpy(out + head, tx->msg + tx->off, take);
    return head + take;
}

void phone_frame_tx_commit(phone_frame_tx_t* tx, uint8_t* counter, size_t frame_len) {
    size_t head = tx->off == 0 ? 3 : 1;
    if (frame_len <= head) return;
    tx->off += frame_len - head;
    *counter = (uint8_t)((*counter + 1) & PHONE_FRAME_COUNTER_MASK);
}

/* ---- Receiving ---- */

static void _out(phone_frame_result_t* r, phone_frame_out_t o) {
    if (r->count < sizeof(r->out) / sizeof(r->out[0])) r->out[r->count++] = o;
}

void phone_frame_rx_reset(phone_frame_rx_t* rx) {
    free(rx->buf);
    rx->buf = NULL;
    rx->len = 0;
    rx->got = 0;
    rx->expect = 0;
    rx->last_ms = 0;
}

bool phone_frame_rx_busy(const phone_frame_rx_t* rx) {
    return rx->buf != NULL;
}

// Forgets the message in progress, keeping nothing else (the counter state has no meaning
// without a message: rule 3.1).
static void _drop(phone_frame_rx_t* rx) {
    free(rx->buf);
    rx->buf = NULL;
    rx->len = 0;
    rx->got = 0;
}

bool phone_frame_rx_poll(phone_frame_rx_t* rx, uint32_t now_ms) {
    if (rx->buf == NULL) return false;
    if ((uint32_t)(now_ms - rx->last_ms) < PHONE_FRAME_TIMEOUT_MS) return false;
    _drop(rx);
    return true;
}

static void _complete(phone_frame_rx_t* rx, phone_frame_result_t* r) {
    rx->buf[rx->len] = '\0';
    r->message = rx->buf;
    r->message_len = rx->len;
    rx->buf = NULL;
    rx->len = 0;
    rx->got = 0;
    _out(r, PHONE_FRAME_OUT_MESSAGE);
}

void phone_frame_rx_write(
    phone_frame_rx_t* rx, const uint8_t* data, size_t n, uint32_t now_ms, size_t max_message,
    phone_frame_result_t* r
) {
    memset(r, 0, sizeof(*r));

    // Rule 4 before anything else: a message that timed out is gone whatever this write is.
    if (phone_frame_rx_poll(rx, now_ms)) _out(r, PHONE_FRAME_OUT_FRAME_ERROR);

    // Rule 1.
    if (n == 0) return;
    if (n == 1) {
        _out(r, PHONE_FRAME_OUT_KEEPALIVE);
        return;
    }

    uint8_t h = data[0];
    uint8_t counter = h & PHONE_FRAME_COUNTER_MASK;
    bool last = (h & PHONE_FRAME_E) != 0;

    if (h & PHONE_FRAME_S) {
        // Rule 2.1.
        if (rx->buf != NULL) {
            _drop(rx);
            _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
        }

        // Rule 2.2.
        if (n < 4) {
            _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
            return;
        }
        size_t len = (size_t)data[1] | ((size_t)data[2] << 8);
        if (len == 0) {
            _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
            return;
        }

        // Rule 2.3.
        if (len > max_message) {
            _out(r, PHONE_FRAME_OUT_TOO_LARGE);
            return;
        }

        // Rules 2.4 and 2.5.
        size_t bytes = n - 3;
        if (bytes > len || (last && bytes != len)) {
            _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
            return;
        }

        uint8_t* buf = malloc(len + 1);
        if (buf == NULL) {
            _out(r, PHONE_FRAME_OUT_NO_MEMORY);
            return;
        }
        memcpy(buf, data + 3, bytes);
        rx->buf = buf;
        rx->len = (uint16_t)len;
        rx->got = (uint16_t)bytes;
        rx->last_ms = now_ms;
        rx->expect = (uint8_t)((counter + 1) & PHONE_FRAME_COUNTER_MASK);

        // Rule 2.5 (complete) or 2.6 (in progress).
        if (last) _complete(rx, r);
        return;
    }

    // Rule 3.1.
    if (rx->buf == NULL) return;

    // Rule 3.2.
    if (counter != rx->expect) {
        _drop(rx);
        _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
        return;
    }

    // Rule 3.3.
    size_t bytes = n - 1;
    if ((size_t)rx->got + bytes > rx->len) {
        _drop(rx);
        _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
        return;
    }
    memcpy(rx->buf + rx->got, data + 1, bytes);
    rx->got = (uint16_t)(rx->got + bytes);
    rx->last_ms = now_ms;
    rx->expect = (uint8_t)((counter + 1) & PHONE_FRAME_COUNTER_MASK);

    // Rule 3.4.
    if (last) {
        if (rx->got == rx->len) {
            _complete(rx, r);
        } else {
            _drop(rx);
            _out(r, PHONE_FRAME_OUT_FRAME_ERROR);
        }
    }
}
