#pragma once
/* NimBLE types used in project headers (bluetooth_manager.h, drivers/plugin_driver.h). */
#include <stdint.h>
#include <string.h>
typedef struct { uint8_t type; uint8_t val[6]; } ble_addr_t;
static inline int ble_addr_cmp(const ble_addr_t* a, const ble_addr_t* b) { return memcmp(a, b, sizeof *a); }
typedef struct { uint8_t type; uint8_t value[16]; } ble_uuid_any_t;
struct ble_gatt_chr { uint16_t def_handle, val_handle; uint8_t properties; ble_uuid_any_t uuid; };
struct ble_gatt_svc { uint16_t start_handle, end_handle; ble_uuid_any_t uuid; };
struct ble_gap_event;
struct os_mbuf { uint8_t* om_data; uint16_t om_len; };
#define BLE_HS_ADV_MAX_SZ 31
#define BLE_HS_EDONE 14
#define BLE_HS_CONN_HANDLE_NONE 0xffff
