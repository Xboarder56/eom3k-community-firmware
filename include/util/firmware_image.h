#ifndef __util__firmware_image_h
#define __util__firmware_image_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Is a file this device's firmware? (2.1.3, firmware upload from the web page.) No device
 * dependencies, so the native tests run it as it is (test_firmware_image.c).
 *
 * An ESP32 application image (ESP-IDF, esp_app_format.h): a 24-byte header, up to 16 segments, each
 * an 8-byte header (load address, length) and its data, then zeros up to 15 bytes past a multiple of
 * 16, one checksum byte and the SHA-256 of all of it. The first segment starts with the
 * application's description (esp_app_desc_t: magic word, version, project name).
 *
 * The first FIRMWARE_HEAD_BYTES and the lengths of the segments are enough to refuse everything
 * else before a byte of flash is erased: another project, another chip, a bootloader, a partition
 * table, a merged image, an ELF, and a file that is cut short or has something behind it (the
 * lengths add up to the size of the file). That the contents are undamaged is for esp_ota_end(),
 * which computes the SHA-256, once all of it is written.
 */

#define FIRMWARE_HEAD_BYTES 288 // image header, first segment's header, esp_app_desc_t
#define FIRMWARE_SEGMENTS_MAX 16
#define FIRMWARE_VERSION_MAX 31

typedef enum {
    FIRMWARE_OK = 0,
    FIRMWARE_NOT_AN_IMAGE,   // not an ESP32 application image at all, or one without its SHA-256
    FIRMWARE_WRONG_CHIP,     // for another chip of the family
    FIRMWARE_WRONG_FIRMWARE, // a bootloader or another project
    FIRMWARE_WRONG_SIZE,     // cut short, or longer than the image in it
    FIRMWARE_TOO_LARGE,      // does not fit in the partition
} firmware_check_t;

typedef struct {
    uint32_t size;
    uint32_t length[FIRMWARE_SEGMENTS_MAX]; // of each segment's data
    uint8_t segments;
    char version[FIRMWARE_VERSION_MAX + 1];
    uint8_t head[FIRMWARE_HEAD_BYTES];
    // Where the check of the arriving data is (firmware_image_follow).
    uint8_t segment;
    uint32_t segment_at;
} firmware_image_t;

/**
 * Checks a file by its first FIRMWARE_HEAD_BYTES, the lengths of its segments and its size, and
 * fills in `image`. `max_size`: the partition's. `chip_id`: esp_chip_id_t (0 is the ESP32).
 */
firmware_check_t firmware_image_check(
    firmware_image_t* image, const uint8_t* head, size_t head_len, const uint32_t* lengths,
    size_t segments, uint32_t size, uint32_t max_size, uint16_t chip_id, const char* project
);

/**
 * The next bytes of the file, in order, from `offset`: false if they are not the file that was
 * checked (another beginning, or a segment of another length).
 */
bool firmware_image_follow(firmware_image_t* image, uint32_t offset, const uint8_t* data, size_t len);

/** The stable error code for the WebSocket API; NULL for FIRMWARE_OK. */
const char* firmware_check_code(firmware_check_t check);

#ifdef __cplusplus
}
#endif

#endif
