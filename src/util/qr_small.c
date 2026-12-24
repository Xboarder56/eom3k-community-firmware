#include "util/qr_small.h"
#include <string.h>

// Versions 1 to 3 at error correction M: one block each, so no interleaving.
static const struct {
    uint8_t size;
    uint8_t data; // data codewords
    uint8_t ecc;  // error correction codewords
} VERSION[3] = {
    { 21, 16, 10 },
    { 25, 28, 16 },
    { 29, 44, 26 },
};
#define MAX_DATA 44
#define MAX_ECC 26

typedef struct {
    qr_small_t* q;
    uint32_t fixed[QR_SMALL_MAX_SIZE]; // modules that carry no data
} work_t;

static void put(work_t* w, int x, int y, bool dark) {
    if (dark) {
        w->q->row[y] |= 1u << x;
    } else {
        w->q->row[y] &= ~(1u << x);
    }
    w->fixed[y] |= 1u << x;
}

/* ---- Reed-Solomon over GF(256), polynomial 0x11D ---- */

static uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t z = 0;
    for (int i = 7; i >= 0; i--) {
        z = (uint8_t)((z << 1) ^ ((z >> 7) * 0x1D));
        z ^= ((b >> i) & 1) * a;
    }
    return z;
}

static void rs_remainder(const uint8_t* data, size_t len, uint8_t* out, size_t ecc) {
    uint8_t gen[MAX_ECC];
    // The generator polynomial, highest power left out: the product of (x - a^i), i < ecc.
    memset(gen, 0, sizeof(gen));
    gen[ecc - 1] = 1;
    uint8_t root = 1;
    for (size_t i = 0; i < ecc; i++) {
        for (size_t j = 0; j < ecc; j++) {
            gen[j] = gf_mul(gen[j], root);
            if (j + 1 < ecc) gen[j] ^= gen[j + 1];
        }
        root = gf_mul(root, 0x02);
    }
    memset(out, 0, ecc);
    for (size_t i = 0; i < len; i++) {
        uint8_t factor = data[i] ^ out[0];
        memmove(out, out + 1, ecc - 1);
        out[ecc - 1] = 0;
        for (size_t j = 0; j < ecc; j++)
            out[j] ^= gf_mul(gen[j], factor);
    }
}

/* ---- the patterns that are the same in every code of a version ---- */

static void finder(work_t* w, int cx, int cy) {
    int size = w->q->size;
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int x = cx + dx, y = cy + dy;
            if (x < 0 || x >= size || y < 0 || y >= size) continue;
            int d = dx < 0 ? -dx : dx;
            int e = dy < 0 ? -dy : dy;
            int ring = d > e ? d : e; // 4: the separator
            put(w, x, y, ring != 2 && ring != 4);
        }
    }
}

static void fixed_patterns(work_t* w, int version) {
    int size = w->q->size;
    for (int i = 0; i < size; i++) {
        put(w, 6, i, i % 2 == 0);
        put(w, i, 6, i % 2 == 0);
    }
    finder(w, 3, 3);
    finder(w, size - 4, 3);
    finder(w, 3, size - 4);
    if (version >= 2) {
        int c = size - 7;
        for (int dy = -2; dy <= 2; dy++) {
            for (int dx = -2; dx <= 2; dx++) {
                int d = dx < 0 ? -dx : dx;
                int e = dy < 0 ? -dy : dy;
                put(w, c + dx, c + dy, (d > e ? d : e) != 1);
            }
        }
    }
}

// The 15 bits that name the error correction level (M) and the mask, twice.
static void format_bits(work_t* w, int mask) {
    int size = w->q->size;
    unsigned data = (0u << 3) | (unsigned)mask; // M is 00
    unsigned rem = data;
    for (int i = 0; i < 10; i++)
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    unsigned bits = ((data << 10) | rem) ^ 0x5412;
#define BIT(i) (((bits >> (i)) & 1) != 0)
    for (int i = 0; i <= 5; i++)
        put(w, 8, i, BIT(i));
    put(w, 8, 7, BIT(6));
    put(w, 8, 8, BIT(7));
    put(w, 7, 8, BIT(8));
    for (int i = 9; i < 15; i++)
        put(w, 14 - i, 8, BIT(i));
    for (int i = 0; i < 8; i++)
        put(w, size - 1 - i, 8, BIT(i));
    for (int i = 8; i < 15; i++)
        put(w, 8, size - 15 + i, BIT(i));
#undef BIT
    put(w, 8, size - 8, true);
}

/* ---- the data ---- */

static void place(work_t* w, const uint8_t* codewords, size_t count) {
    int size = w->q->size;
    size_t i = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < size; vert++) {
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                bool upward = ((right + 1) & 2) == 0;
                int y = upward ? size - 1 - vert : vert;
                if ((w->fixed[y] >> x) & 1u) continue;
                // What is left over after the last codeword stays light.
                bool dark = i < count * 8 && ((codewords[i >> 3] >> (7 - (i & 7))) & 1);
                if (dark) w->q->row[y] |= 1u << x;
                i++;
            }
        }
    }
}

static bool mask_bit(int mask, int x, int y) {
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

// Applying a mask twice takes it off again.
static void apply_mask(work_t* w, int mask) {
    int size = w->q->size;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if (((w->fixed[y] >> x) & 1u) == 0 && mask_bit(mask, x, y)) w->q->row[y] ^= 1u << x;
        }
    }
}

// How hard a code is to read, by the standard's four rules: lower is better.
static int penalty(const qr_small_t* q) {
    int size = q->size;
    int result = 0;
    int dark = 0;
    for (int turn = 0; turn < 2; turn++) { // rows, then columns
        for (int a = 0; a < size; a++) {
            int run = 0;
            bool colour = false;
            unsigned window = 0;
            for (int b = 0; b < size; b++) {
                bool d = turn == 0 ? qr_small_dark(q, b, a) : qr_small_dark(q, a, b);
                if (b > 0 && d == colour) {
                    run++;
                    if (run == 5) {
                        result += 3;
                    } else if (run > 5) {
                        result++;
                    }
                } else {
                    colour = d;
                    run = 1;
                }
                // A finder's 1:1:3:1:1 with four light modules before or after it.
                window = ((window << 1) | (d ? 1u : 0u)) & 0x7ffu;
                if (b >= 10 && (window == 0x5d0u || window == 0x05du)) result += 40;
                if (turn == 0 && d) dark++;
            }
        }
    }
    for (int y = 0; y + 1 < size; y++) {
        for (int x = 0; x + 1 < size; x++) {
            bool d = qr_small_dark(q, x, y);
            if (d == qr_small_dark(q, x + 1, y) && d == qr_small_dark(q, x, y + 1) &&
                d == qr_small_dark(q, x + 1, y + 1)) {
                result += 3;
            }
        }
    }
    int total = size * size;
    int off = dark * 20 - total * 10;
    if (off < 0) off = -off;
    int k = (off + total - 1) / total - 1;
    if (k > 0) result += k * 10;
    return result;
}

bool qr_small_encode(const char* text, size_t len, qr_small_t* out) {
    memset(out, 0, sizeof(*out));
    int version = 0;
    for (int v = 1; v <= 3; v++) {
        // Four bits of mode and eight of length come before the bytes.
        if (len + 2 <= VERSION[v - 1].data) {
            version = v;
            break;
        }
    }
    if (version == 0 || text == NULL) return false;
    size_t data_len = VERSION[version - 1].data;
    size_t ecc_len = VERSION[version - 1].ecc;

    uint8_t codewords[MAX_DATA + MAX_ECC];
    memset(codewords, 0, sizeof(codewords));
    // 0100 (bytes), the length, the bytes, 0000: every byte of the text lands across two codewords.
    codewords[0] = (uint8_t)(0x40 | (len >> 4));
    codewords[1] = (uint8_t)(len << 4);
    for (size_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t)text[i];
        codewords[1 + i] |= c >> 4;
        codewords[2 + i] = (uint8_t)(c << 4);
    }
    uint8_t pad = 0xEC;
    for (size_t i = len + 2; i < data_len; i++) {
        codewords[i] = pad;
        pad ^= 0xEC ^ 0x11;
    }
    rs_remainder(codewords, data_len, codewords + data_len, ecc_len);

    work_t w;
    memset(&w, 0, sizeof(w));
    w.q = out;
    out->size = VERSION[version - 1].size;
    fixed_patterns(&w, version);
    format_bits(&w, 0); // reserves the places
    place(&w, codewords, data_len + ecc_len);

    int best = 0;
    int least = -1;
    for (int mask = 0; mask < 8; mask++) {
        apply_mask(&w, mask);
        format_bits(&w, mask);
        int p = penalty(out);
        if (least < 0 || p < least) {
            least = p;
            best = mask;
        }
        apply_mask(&w, mask);
    }
    apply_mask(&w, best);
    format_bits(&w, best);
    out->mask = (uint8_t)best;
    return true;
}
