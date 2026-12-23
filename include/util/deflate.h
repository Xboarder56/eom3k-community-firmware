#ifndef __util__deflate_h
#define __util__deflate_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/**
 * A small packer in the "deflate" format (RFC 1951), which browsers and zlib unpack: for pieces of
 * a recording, whose rows look like the row before. They come to about a third of their size. One
 * block with the format's fixed codes; matches are looked for at one place, the last one with the
 * same three bytes. No memory but the caller's, and no state between calls.
 */
#define DEFLATE_TABLE 512 // entries

/**
 * Packs len bytes (at most 32768) into out.
 * @param table memory for the time of the call, whatever is in it
 * @return the packed size, or 0 if that is more than `room`
 */
size_t deflate_pack(
    const uint8_t* in, size_t len, uint8_t* out, size_t room, uint16_t table[DEFLATE_TABLE]
);

#ifdef __cplusplus
}
#endif

#endif
