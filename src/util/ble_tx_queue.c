#include "util/ble_tx_queue.h"
#include <string.h>

static bool name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == ':';
}

size_t ble_tx_name_len(const char* data, size_t len) {
    size_t colon = 0; // length up to and including the last ':'
    size_t plain = 0; // length of the name characters at the start

    for (size_t i = 0; i < len; i++) {
        if (data[i] < 0x20 || data[i] > 0x7e) return 0;
        if (plain == i && name_char(data[i])) plain = i + 1;
        if (data[i] == ':') colon = i + 1;
    }

    if (colon != 0) return colon <= plain ? colon : 0;
    return len > 1 && plain == len - 1 && data[len - 1] == ';' ? len : 0;
}

static bool same_kind(const ble_tx_frame_t* a, const ble_tx_frame_t* b) {
    if (a->handle != b->handle || a->no_rsp != b->no_rsp) return false;
    size_t name = ble_tx_name_len(a->data, a->len);
    return name == ble_tx_name_len(b->data, b->len) && memcmp(a->data, b->data, name) == 0;
}

// a was written before b. The count may wrap.
static bool older(const ble_tx_frame_t* a, const ble_tx_frame_t* b) {
    return (int32_t)(a->seq - b->seq) < 0;
}

static void remove_at(ble_tx_queue_t* q, int i) {
    q->count--;
    memmove(&q->frames[i], &q->frames[i + 1], (q->count - i) * sizeof(q->frames[0]));
}

static int find(const ble_tx_queue_t* q, uint32_t seq) {
    for (int i = 0; i < q->count; i++) {
        if (q->frames[i].seq == seq) return i;
    }
    return -1;
}

bool ble_tx_queue_push(
    ble_tx_queue_t* q, const void* data, size_t len, bool no_rsp, uint16_t handle
) {
    if (len == 0) return true;
    if (len > BLE_TX_FRAME_MAX) len = BLE_TX_FRAME_MAX;

    ble_tx_frame_t frame = {
        .seq = ++q->last_seq, .handle = handle, .no_rsp = no_rsp, .tries = 0, .len = (uint8_t)len
    };
    memcpy(frame.data, data, len);

    for (int i = 0; i < q->count; i++) {
        if (!same_kind(&q->frames[i], &frame)) continue;
        q->frames[i] = frame;
        return true;
    }

    bool room = q->count < BLE_TX_QUEUE_MAX;
    if (!room) {
        int oldest = 0;
        for (int i = 1; i < q->count; i++) {
            if (older(&q->frames[i], &q->frames[oldest])) oldest = i;
        }
        remove_at(q, oldest);
    }

    q->frames[q->count++] = frame;
    return room;
}

const ble_tx_frame_t* ble_tx_queue_front(const ble_tx_queue_t* q) {
    return q->count != 0 ? &q->frames[0] : NULL;
}

void ble_tx_queue_sent(ble_tx_queue_t* q, uint32_t seq) {
    int i = find(q, seq);
    if (i < 0) return;

    ble_tx_frame_t frame = q->frames[i];
    remove_at(q, i);

    for (int k = 0; k < q->count; k++) {
        if (!older(&q->frames[k], &frame)) continue;
        frame.tries = 0;
        q->frames[q->count++] = frame;
        return;
    }
}

void ble_tx_queue_failed(ble_tx_queue_t* q, uint32_t seq) {
    int i = find(q, seq);
    if (i >= 0) remove_at(q, i);
}

void ble_tx_queue_busy(ble_tx_queue_t* q, uint32_t seq) {
    int i = find(q, seq);
    if (i >= 0 && q->frames[i].tries < UINT8_MAX) q->frames[i].tries++;
}
