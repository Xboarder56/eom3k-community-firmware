#include "util/dns_catch.h"
#include <string.h>

#define HEADER 12
#define TYPE_A 1
#define CLASS_IN 1

size_t dns_catch_answer(
    const uint8_t* query, size_t len, const uint8_t ip[4], uint8_t* out, size_t out_size
) {
    if (query == NULL || len < HEADER) return 0;
    uint8_t flags_hi = query[2];
    if (flags_hi & 0x80) return 0; // an answer, not a question
    unsigned opcode = (flags_hi >> 3) & 0x0f;
    unsigned questions = ((unsigned)query[4] << 8) | query[5];

    // The first question: a name of labels, then type and class. No pointers in a question.
    size_t i = HEADER;
    size_t name_len = 0;
    if (opcode == 0 && questions == 1) {
        for (;;) {
            if (i >= len) return 0;
            uint8_t label = query[i];
            if (label == 0) {
                i++;
                break;
            }
            if (label > 63) return 0;
            name_len += (size_t)label + 1;
            if (name_len > 254) return 0;
            i += (size_t)label + 1;
        }
        if (i + 4 > len) return 0;
        i += 4;
    }
    int rcode = opcode != 0 ? 4 : questions != 1 ? 1 : 0; // not implemented; format error
    size_t question_len = rcode == 0 ? i - HEADER : 0;
    unsigned qtype = 0, qclass = 0;
    if (rcode == 0) {
        qtype = ((unsigned)query[i - 4] << 8) | query[i - 3];
        qclass = ((unsigned)query[i - 2] << 8) | query[i - 1];
    }
    int answers = rcode == 0 && qtype == TYPE_A && qclass == CLASS_IN ? 1 : 0;
    size_t need = HEADER + question_len + (answers ? 16 : 0);
    if (out == NULL || out_size < need) return 0;

    memset(out, 0, HEADER);
    out[0] = query[0];
    out[1] = query[1];
    // An answer, with the question's opcode and its "recursion desired"; authoritative.
    out[2] = (uint8_t)(0x80 | (flags_hi & 0x78) | 0x04 | (flags_hi & 0x01));
    out[3] = (uint8_t)(0x80 | rcode); // recursion available: some phones ask nobody who says no
    out[5] = rcode == 0 ? 1 : 0;
    out[7] = (uint8_t)answers;
    memcpy(out + HEADER, query + HEADER, question_len);
    if (answers) {
        uint8_t* a = out + HEADER + question_len;
        a[0] = 0xc0; // the name: as in the question
        a[1] = HEADER;
        a[2] = 0;
        a[3] = TYPE_A;
        a[4] = 0;
        a[5] = CLASS_IN;
        a[6] = (uint8_t)(DNS_CATCH_TTL >> 24);
        a[7] = (uint8_t)(DNS_CATCH_TTL >> 16);
        a[8] = (uint8_t)(DNS_CATCH_TTL >> 8);
        a[9] = (uint8_t)DNS_CATCH_TTL;
        a[10] = 0;
        a[11] = 4;
        memcpy(a + 12, ip, 4);
    }
    return need;
}
