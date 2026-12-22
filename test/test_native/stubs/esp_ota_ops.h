#ifndef __native_stub_esp_ota_ops_h
#define __native_stub_esp_ota_ops_h

// Native-test stand-in: see README.md in this directory. What src/api/firmware.c names; the pretend
// flash behind it is in test_firmware_update.c.
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t address, size;
    const char* label;
} esp_partition_t;
typedef uint32_t esp_ota_handle_t;
typedef enum { ESP_OTA_IMG_PENDING_VERIFY = 1, ESP_OTA_IMG_VALID = 2 } esp_ota_img_states_t;
#define OTA_WITH_SEQUENTIAL_WRITES 0xFFFFFFFE
#define ESP_ERR_OTA_VALIDATE_FAILED 0x1503

const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t* from);
const esp_partition_t* esp_ota_get_running_partition(void);
esp_err_t esp_ota_get_state_partition(const esp_partition_t* partition, esp_ota_img_states_t* state);
esp_err_t esp_ota_begin(const esp_partition_t* partition, size_t size, esp_ota_handle_t* handle);
esp_err_t esp_ota_write(esp_ota_handle_t handle, const void* data, size_t size);
esp_err_t esp_ota_end(esp_ota_handle_t handle);
esp_err_t esp_ota_abort(esp_ota_handle_t handle);
esp_err_t esp_ota_set_boot_partition(const esp_partition_t* partition);

#endif
