#include "util/deflate.h"
#include <string.h>

#define MATCH_MIN 3
#define MATCH_MAX 258

typedef struct {
    uint8_t* out;
    size_t at, room; // at > room: it did not fit
    uint32_t bits;   // not written yet, the lowest first
    unsigned count;
} writer_t;

// At most 16 bits.
static void _put(writer_t* w, uint32_t value, unsigned count) {
    w->bits |= value << w->count;
    w->count += count;
    while (w->count >= 8) {
        if (w->at < w->room) w->out[w->at] = (uint8_t)w->bits;
        w->at++;
        w->bits >>= 8;
        w->count -= 8;
    }
}

// Huffman codes go out with their highest bit first. At most 12 bits.
static void _put_code(writer_t* w, uint32_t code, unsigned count) {
    static const uint8_t turned[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    uint32_t all = (uint32_t)turned[code & 15] << 8 | (uint32_t)turned[code >> 4 & 15] << 4 | turned[code >> 8];
    _put(w, all >> (12 - count), count);
}

// A symbol in the fixed code (RFC 1951, 3.2.6): a byte, 256 for the end, from 257 a length.
static void _put_symbol(writer_t* w, unsigned symbol) {
    if (symbol < 144) {
        _put_code(w, 0x30 + symbol, 8);
    } else if (symbol < 256) {
        _put_code(w, 0x190 + symbol - 144, 9);
    } else if (symbol < 280) {
        _put_code(w, symbol - 256, 7);
    } else {
        _put_code(w, 0xC0 + symbol - 280, 8);
    }
}

/*
 * Lengths and distances are coded alike (3.2.5): groups of `per` codes, and each group's codes
 * cover twice as many values as those of the group before, the rest in extra bits.
 * @return the code; *extra: how many extra bits, their value in *rest
 */
static unsigned _grouped(unsigned value, unsigned per_bits, unsigned* extra, unsigned* rest) {
    unsigned bits = 0;
    while (value >> bits >= 2u << per_bits) bits++;
    *extra = bits;
    *rest = value & ((1u << bits) - 1);
    return (bits << per_bits) + (value >> bits);
}

static void _put_match(writer_t* w, unsigned length, unsigned distance) {
    unsigned extra, rest;
    if (length == MATCH_MAX) { // a code of its own
        _put_symbol(w, 285);
    } else {
        unsigned code = _grouped(length - MATCH_MIN, 2, &extra, &rest);
        _put_symbol(w, 257 + code);
        _put(w, rest, extra);
    }
    unsigned code = _grouped(distance - 1, 1, &extra, &rest);
    _put_code(w, code, 5);
    _put(w, rest, extra);
}

static unsigned _slot(const uint8_t* p) {
    uint32_t three = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
    return three * 0x9E3779B1u >> 23; // the top 9 bits
}
_Static_assert(DEFLATE_TABLE == 1 << 9, "_slot gives 9 bits");

size_t deflate_pack(
    const uint8_t* in, size_t len, uint8_t* out, size_t room, uint16_t table[DEFLATE_TABLE]
) {
    writer_t w = { .out = out, .room = room };
    memset(table, 0, DEFLATE_TABLE * sizeof(table[0])); // places are kept plus one: 0 is none

    _put(&w, 1, 1); // the last block
    _put(&w, 1, 2); // the fixed codes
    for (size_t at = 0; at < len && w.at <= room;) {
        size_t length = 0, from = 0;
        if (at + MATCH_MIN <= len) {
            unsigned slot = _slot(in + at);
            size_t most = len - at < MATCH_MAX ? len - at : MATCH_MAX;
            if (table[slot] != 0) {
                from = table[slot] - 1u;
                while (length < most && in[from + length] == in[at + length]) length++;
            }
            table[slot] = (uint16_t)(at + 1);
        }
        if (length < MATCH_MIN) {
            _put_symbol(&w, in[at++]);
            continue;
        }
        _put_match(&w, (unsigned)length, (unsigned)(at - from));
        for (size_t end = at++ + length; at < end; at++) {
            if (at + MATCH_MIN <= len) table[_slot(in + at)] = (uint16_t)(at + 1);
        }
    }
    _put_symbol(&w, 256);
    _put(&w, 0, 7); // fills the last byte
    return w.at <= room ? w.at : 0;
}
