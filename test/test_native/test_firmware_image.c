/**
 * Which files the device takes for its own firmware (src/util/firmware_image.c), from the first bytes
 * of real build output (firmware_heads.h).
 */
#include "../../src/util/firmware_image.c"
#include "firmware_heads.h"

#include <stdio.h>
#include <unity.h>

#define PARTITION 0x1E0000u // min_spiffs.csv, app0 and app1
#define PROJECT "edge-o-matic-3000"

static firmware_image_t image;

static firmware_check_t _check(const real_file_t* f) {
    return firmware_image_check(
        &image, f->head, sizeof(f->head), f->length, f->segments, f->size, PARTITION, 0, PROJECT
    );
}

/** The file with one byte of its beginning changed. */
static firmware_check_t _check_byte(size_t at, uint8_t value) {
    real_file_t f = real_app61;
    f.head[at] = value;
    return _check(&f);
}

void test_firmware_image_takes_our_builds(void) {
    const real_file_t* ours[] = { &real_app61, &real_app44, &real_app_dev17 };
    const char* version[] = { "v2.1.2-269-g75fb741-dirty", "v2.1.2-44-g4f4b582", "2.1.1-dev.17+c101f41c" };
    for (size_t i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL_INT_MESSAGE(FIRMWARE_OK, _check(ours[i]), ours[i]->what);
        TEST_ASSERT_EQUAL_STRING(version[i], image.version);
        TEST_ASSERT_EQUAL_UINT32(ours[i]->size, image.size);
    }
}

void test_firmware_image_refuses_other_files(void) {
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check(&real_bootloader61));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check(&real_bootloader44));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check(&real_partitions));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check(&real_elf));

    // A merged image: from address 0 it begins with 4 KB of 0xFF; from 0x1000 with the bootloader.
    real_file_t merged = real_bootloader61;
    merged.size = 4 * 1024 * 1024;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check(&merged));
    memset(merged.head, 0xFF, sizeof(merged.head));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check(&merged));
    memset(merged.head, 0, sizeof(merged.head));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check(&merged));
    memcpy(merged.head, "\x1f\x8b\x08", 3);
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check(&merged));

    // Other chips: ESP32-S2, -C3, -S3.
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_CHIP, _check_byte(12, 2));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_CHIP, _check_byte(12, 5));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_CHIP, _check_byte(12, 9));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_CHIP, _check_byte(13, 1));
}

void test_firmware_image_refuses_other_projects(void) {
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(80, 'E'));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(80 + 17, 'x'));  // longer
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(80 + 16, 0));    // shorter
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(80, 0));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(32, 0));         // no description
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(48, 0));         // no version
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check_byte(49, '\n'));
    real_file_t f = real_app61;
    memset(f.head + 48, '1', 32); // a version that does not end
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check(&f));
    f = real_app61;
    memset(f.head + 80, 'e', 32); // a name that does not end
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_FIRMWARE, _check(&f));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check_byte(23, 0)); // no SHA-256 at its end
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check_byte(1, 0));
    TEST_ASSERT_EQUAL_INT(FIRMWARE_NOT_AN_IMAGE, _check_byte(1, 17));
}

void test_firmware_image_size_must_be_exact(void) {
    const uint32_t whole = real_app61.size;
    const uint32_t sizes[] = { 0, 1, 288, whole / 2, whole - 4096, whole - 32, whole - 16, whole - 1,
                               whole + 1, whole + 16, whole + 4096 };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        real_file_t f = real_app61;
        f.size = sizes[i];
        TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_SIZE, _check(&f));
    }
    // Cut inside its first bytes, or empty.
    for (size_t n = 0; n < FIRMWARE_HEAD_BYTES; n++) {
        TEST_ASSERT_EQUAL_INT(
            FIRMWARE_NOT_AN_IMAGE,
            firmware_image_check(
                &image, real_app61.head, n, real_app61.length, 6, (uint32_t)n, PARTITION, 0, PROJECT
            )
        );
    }
    // Lengths that are not those of the file.
    real_file_t f = real_app61;
    f.segments = 5;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_SIZE, _check(&f));
    f.segments = 0;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_SIZE, _check(&f));
    f = real_app61;
    f.length[0] += 16;
    f.length[1] -= 16;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_SIZE, _check(&f));
    // The sum does not wrap around.
    f = real_app61;
    f.length[1] = f.length[2] = 0xFFFFFFFFu;
    f.length[3] += real_app61.length[1] + real_app61.length[2] + 2;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_WRONG_SIZE, _check(&f));
}

void test_firmware_image_partition_limit(void) {
    const real_file_t* f = &real_app61;
    firmware_check_t at = firmware_image_check(&image, f->head, 288, f->length, 6, f->size, f->size, 0, PROJECT);
    firmware_check_t over = firmware_image_check(&image, f->head, 288, f->length, 6, f->size, f->size - 1, 0, PROJECT);
    TEST_ASSERT_EQUAL_INT(FIRMWARE_OK, at);
    TEST_ASSERT_EQUAL_INT(FIRMWARE_TOO_LARGE, over);
    // An image that fills the partition to its last byte, and one of 16 bytes more.
    real_file_t full = real_app61;
    full.length[1] += PARTITION - full.size;
    full.size = PARTITION;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_OK, _check(&full));
    full.length[1] += 16;
    full.size += 16;
    TEST_ASSERT_EQUAL_INT(FIRMWARE_TOO_LARGE, _check(&full));
}

/** Byte `at` of a file with real_app61's beginning and segment headers; the rest is made up. */
static uint8_t _byte(uint32_t at) {
    if (at < 288) return real_app61.head[at];
    uint32_t header = 24;
    for (int i = 0; i < real_app61.segments; i++) {
        if (at >= header + 4 && at < header + 8) {
            return (uint8_t)(real_app61.length[i] >> (8 * (at - header - 4)));
        }
        header += 8 + real_app61.length[i];
    }
    return (uint8_t)(at * 31);
}

/** Follows the file in pieces of `step`, with byte `wrong` changed; the offset it stopped at, or 0. */
static uint32_t _follow(uint32_t step, uint32_t wrong) {
    static uint8_t piece[4096];
    TEST_ASSERT_EQUAL_INT(FIRMWARE_OK, _check(&real_app61));
    for (uint32_t at = 0; at < real_app61.size; at += step) {
        uint32_t n = real_app61.size - at < step ? real_app61.size - at : step;
        for (uint32_t i = 0; i < n; i++) piece[i] = _byte(at + i) ^ (at + i == wrong ? 0x10 : 0);
        if (!firmware_image_follow(&image, at, piece, n)) return at + 1;
    }
    TEST_ASSERT_EQUAL_INT(real_app61.segments, image.segment);
    return 0;
}

void test_firmware_image_follows_the_file(void) {
    const uint32_t steps[] = { 1, 3, 7, 33, 287, 1021, 4092 };
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        TEST_ASSERT_EQUAL_UINT32(0, _follow(steps[i], UINT32_MAX));
    }
    // Every byte of the beginning, and every byte of each segment's length, wherever pieces end.
    for (size_t s = 0; s < 3; s++) {
        uint32_t step = (const uint32_t[]){ 7, 1021, 4092 }[s];
        for (uint32_t at = 0; at < 288; at += 5) {
            TEST_ASSERT_EQUAL_UINT32(at - at % step + 1, _follow(step, at));
        }
        uint32_t header = 24;
        for (int i = 0; i < real_app61.segments; i++) {
            for (uint32_t at = header + 4; at < header + 8; at++) {
                TEST_ASSERT_EQUAL_UINT32(at - at % step + 1, _follow(step, at));
            }
            header += 8 + real_app61.length[i];
        }
    }
}

void test_firmware_check_codes(void) {
    TEST_ASSERT_NULL(firmware_check_code(FIRMWARE_OK));
    TEST_ASSERT_EQUAL_STRING("not_firmware", firmware_check_code(FIRMWARE_NOT_AN_IMAGE));
    TEST_ASSERT_EQUAL_STRING("wrong_chip", firmware_check_code(FIRMWARE_WRONG_CHIP));
    TEST_ASSERT_EQUAL_STRING("wrong_firmware", firmware_check_code(FIRMWARE_WRONG_FIRMWARE));
    TEST_ASSERT_EQUAL_STRING("wrong_size", firmware_check_code(FIRMWARE_WRONG_SIZE));
    TEST_ASSERT_EQUAL_STRING("too_large", firmware_check_code(FIRMWARE_TOO_LARGE));
}
