#include "util/firmware_image.h"
#include <string.h>

#define IMAGE_MAGIC 0xE9
#define IMAGE_HEADER 24
#define SEGMENT_HEADER 8
#define HASH_BYTES 32
#define DESC_AT (IMAGE_HEADER + SEGMENT_HEADER)
#define DESC_MAGIC 0xABCD5432u
#define DESC_VERSION_AT (DESC_AT + 16)
#define DESC_PROJECT_AT (DESC_AT + 48)
#define DESC_TEXT 32

static uint32_t _u32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/** A text of the description: ends inside its field, not empty, printable ASCII. */
static bool _text_ok(const uint8_t* text) {
    size_t n = 0;
    while (n < DESC_TEXT && text[n] != 0) {
        if (text[n] <= ' ' || text[n] > '~') return false;
        n++;
    }
    return n > 0 && n < DESC_TEXT;
}

firmware_check_t firmware_image_check(
    firmware_image_t* image, const uint8_t* head, size_t head_len, const uint32_t* lengths,
    size_t segments, uint32_t size, uint32_t max_size, uint16_t chip_id, const char* project
) {
    memset(image, 0, sizeof(*image));
    if (head_len < FIRMWARE_HEAD_BYTES || head[0] != IMAGE_MAGIC || head[1] == 0 ||
        head[1] > FIRMWARE_SEGMENTS_MAX) {
        return FIRMWARE_NOT_AN_IMAGE;
    }
    if ((head[12] | head[13] << 8) != chip_id) return FIRMWARE_WRONG_CHIP;
    if (_u32(head + DESC_AT) != DESC_MAGIC || !_text_ok(head + DESC_PROJECT_AT) ||
        strcmp((const char*)head + DESC_PROJECT_AT, project) != 0 ||
        !_text_ok(head + DESC_VERSION_AT)) {
        return FIRMWARE_WRONG_FIRMWARE;
    }
    // Without its SHA-256 only a one-byte checksum would stand between a damaged file and the start.
    if (head[23] != 1) return FIRMWARE_NOT_AN_IMAGE;
    if (size > max_size) return FIRMWARE_TOO_LARGE;

    if (segments != head[1] || lengths[0] != _u32(head + IMAGE_HEADER + 4)) return FIRMWARE_WRONG_SIZE;
    uint64_t end = IMAGE_HEADER;
    for (size_t i = 0; i < segments; i++) end += SEGMENT_HEADER + (uint64_t)lengths[i];
    if (((end + 16) & ~(uint64_t)15) + HASH_BYTES != size) return FIRMWARE_WRONG_SIZE;

    image->size = size;
    image->segments = (uint8_t)segments;
    memcpy(image->length, lengths, segments * sizeof(lengths[0]));
    memcpy(image->head, head, FIRMWARE_HEAD_BYTES);
    memcpy(image->version, head + DESC_VERSION_AT, FIRMWARE_VERSION_MAX);
    image->segment_at = IMAGE_HEADER;
    return FIRMWARE_OK;
}

bool firmware_image_follow(firmware_image_t* image, uint32_t offset, const uint8_t* data, size_t len) {
    if (offset < FIRMWARE_HEAD_BYTES) {
        size_t n = FIRMWARE_HEAD_BYTES - offset;
        if (memcmp(image->head + offset, data, n < len ? n : len) != 0) return false;
    }
    uint32_t end = offset + (uint32_t)len;
    while (image->segment < image->segments) {
        // The length stands in the last four bytes of the segment's header, which may come in
        // two pieces.
        uint32_t want = image->length[image->segment];
        for (uint32_t i = 0; i < 4; i++) {
            uint32_t at = image->segment_at + 4 + i;
            if (at >= offset && at < end && data[at - offset] != (uint8_t)(want >> (8 * i))) return false;
        }
        if (image->segment_at + SEGMENT_HEADER > end) break;
        image->segment_at += SEGMENT_HEADER + want;
        image->segment++;
    }
    return true;
}

const char* firmware_check_code(firmware_check_t check) {
    switch (check) {
    case FIRMWARE_OK: return NULL;
    case FIRMWARE_WRONG_CHIP: return "wrong_chip";
    case FIRMWARE_WRONG_FIRMWARE: return "wrong_firmware";
    case FIRMWARE_WRONG_SIZE: return "wrong_size";
    case FIRMWARE_TOO_LARGE: return "too_large";
    default: return "not_firmware";
    }
}
