#ifndef __util__dns_catch_h
#define __util__dns_catch_h

/**
 * The name service of the device's own network during WiFi Setup: every name is the device. A
 * phone that has just joined asks a known address for a known answer, to see whether the network
 * leads anywhere; it gets the device instead, which sends it to the setup page, and so the phone
 * opens its sign-in window by itself. Plain C: a question in, an answer out.
 */

#include <stddef.h>
#include <stdint.h>

#define DNS_CATCH_TTL 1 // seconds: nothing of this may be remembered after the setup

/**
 * Write the answer to `query` (`len` bytes, as received) into `out`. A question for an IPv4
 * address is answered with `ip`; any other question with "no such record", so that nothing waits
 * for it. Returns the answer's length; 0 for what is not a question, or not well-formed: no answer.
 */
size_t dns_catch_answer(
    const uint8_t* query, size_t len, const uint8_t ip[4], uint8_t* out, size_t out_size
);

#endif
