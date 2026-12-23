#ifndef __native_stub_esp_partition_h
#define __native_stub_esp_partition_h

// Native-test stand-in: see README.md in this directory. What src/api/firmware.c names; the pretend
// flash behind it is in test_firmware_update.c.
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t address, size;
    const char* label;
} esp_partition_t;

esp_err_t esp_partition_erase_range(const esp_partition_t* partition, size_t offset, size_t size);

#endif
