#pragma once
/* No NVS on the host: every open fails, so callers take their "nothing stored" path. */
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>
typedef int nvs_handle_t;
typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t;
static inline esp_err_t nvs_open(const char* n, nvs_open_mode_t m, nvs_handle_t* h) { (void)n; (void)m; *h = 0; return ESP_FAIL; }
#define NVS_STUB_GET(T, name) static inline esp_err_t name(nvs_handle_t h, const char* k, T* v) { (void)h; (void)k; (void)v; return ESP_ERR_NVS_NOT_FOUND; }
#define NVS_STUB_SET(T, name) static inline esp_err_t name(nvs_handle_t h, const char* k, T v) { (void)h; (void)k; (void)v; return ESP_OK; }
NVS_STUB_GET(uint8_t, nvs_get_u8) NVS_STUB_GET(uint32_t, nvs_get_u32) NVS_STUB_GET(int32_t, nvs_get_i32)
NVS_STUB_SET(uint8_t, nvs_set_u8) NVS_STUB_SET(uint32_t, nvs_set_u32) NVS_STUB_SET(int32_t, nvs_set_i32)
static inline esp_err_t nvs_get_str(nvs_handle_t h, const char* k, char* v, size_t* n) { return ESP_ERR_NVS_NOT_FOUND; }
static inline esp_err_t nvs_set_str(nvs_handle_t h, const char* k, const char* v) { return ESP_OK; }
static inline esp_err_t nvs_erase_key(nvs_handle_t h, const char* k) { return ESP_OK; }
static inline esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }
static inline void nvs_close(nvs_handle_t h) { (void)h; }
