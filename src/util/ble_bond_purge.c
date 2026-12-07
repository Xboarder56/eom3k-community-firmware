#include "util/ble_bond_purge.h"

#include "esp_idf_version.h"
#include "esp_log.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "nvs.h"
#include <stdint.h>
#include <string.h>

// struct ble_hs_dev_records (p_dev_rec_N) is private to NimBLE: host/src next to host/include.
#include "../src/ble_hs_resolv_priv.h"

#ifdef EOM_BOND_PURGE_TEST
// A warning, not an error, under ESP-IDF 6.1's -Werror.
#pragma GCC diagnostic warning "-Wcpp"
#warning "EOM_BOND_PURGE_TEST: test build, not for release"
#endif

// NIMBLE_NVS_NAMESPACE and the key prefixes of NimBLE's NVS store
// (components/bt/host/nimble/nimble/nimble/host/store/config/src/ble_store_nvs.c, ESP-IDF 4.4.6
// and 6.1.x). The sizes are the ones this build's NimBLE writes and reads for each key.
#define BOND_NAMESPACE "nimble_bond"

static const char* TAG = "ble_bond_purge";

static const ble_bond_record_kind_t KINDS[] = {
    {"peer_sec", sizeof(struct ble_store_value_sec)},
    {"our_sec", sizeof(struct ble_store_value_sec)},
    {"cccd_sec", sizeof(struct ble_store_value_cccd)},
#if ESP_IDF_VERSION_MAJOR >= 6
    {"csfc_sec", sizeof(struct ble_store_value_csfc)},
    {"local_irk", sizeof(struct ble_store_value_local_irk)},
    {"rpa_rec", sizeof(struct ble_store_value_rpa_rec)},
#endif
    // Not listed:
    //  - p_dev_rec_N: host-based privacy is on in both builds (esp_nimble_cfg.h sets
    //    MYNEWT_VAL_BLE_HOST_BASED_PRIVACY to 1 on the ESP32), so NimBLE writes these, and 4.4
    //    reads them with the stored size and no check. That is safe only because struct
    //    ble_hs_dev_records is 44 bytes on both ESP-IDF lines (asserted below). A clean-up still
    //    erases them with everything else in the namespace.
    //  - ead_sec_N: only with encrypted advertising data, which is off.
};

// The sizes each ESP-IDF line was measured with (both compilers). A NimBLE layout change must
// fail the build: with a wrong size here every valid bond would look stale and be erased at every
// start.
#if ESP_IDF_VERSION_MAJOR >= 6
_Static_assert(sizeof(struct ble_store_value_sec) == 88, "NimBLE bond record size changed");
_Static_assert(sizeof(struct ble_store_value_csfc) == 8, "NimBLE CSFC record size changed");
_Static_assert(sizeof(struct ble_store_value_local_irk) == 23, "NimBLE IRK record size changed");
_Static_assert(sizeof(struct ble_store_value_rpa_rec) == 14, "NimBLE RPA record size changed");
#elif ESP_IDF_VERSION_MAJOR == 4
_Static_assert(sizeof(struct ble_store_value_sec) == 80, "NimBLE bond record size changed");
#else
#error "ble_bond_purge: record sizes not measured for this ESP-IDF"
#endif
_Static_assert(sizeof(struct ble_store_value_cccd) == 16, "NimBLE CCCD record size changed");
_Static_assert(
    sizeof(struct ble_hs_dev_records) == 44,
    "p_dev_rec_N must stay the same size on ESP-IDF 4.4 and 6.1: the purge leaves it alone"
);

// The NVS iterator API changed in ESP-IDF 5.0: find/next return esp_err_t and take a pointer.
#if ESP_IDF_VERSION_MAJOR >= 5
static bool iter_first(nvs_iterator_t* it) {
    *it = NULL;
    return nvs_entry_find(NVS_DEFAULT_PART_NAME, BOND_NAMESPACE, NVS_TYPE_BLOB, it) == ESP_OK;
}
static bool iter_next(nvs_iterator_t* it) {
    return nvs_entry_next(it) == ESP_OK;
}
#else
static bool iter_first(nvs_iterator_t* it) {
    *it = nvs_entry_find(NVS_DEFAULT_PART_NAME, BOND_NAMESPACE, NVS_TYPE_BLOB);
    return *it != NULL;
}
static bool iter_next(nvs_iterator_t* it) {
    *it = nvs_entry_next(*it);
    return *it != NULL;
}
#endif

// Count the stale records in the namespace, logging each.
static int count_stale(nvs_handle_t handle) {
    nvs_iterator_t it;
    int stale = 0;

    for (bool more = iter_first(&it); more; more = iter_next(&it)) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);

        size_t stored = 0;
        if (nvs_get_blob(handle, info.key, NULL, &stored) != ESP_OK) continue;
        if (ble_bond_record_is_stale(info.key, stored, KINDS, sizeof(KINDS) / sizeof(KINDS[0]))) {
            ESP_LOGW(
                TAG, "Bluetooth bond record %s: %u bytes, written by another ESP-IDF", info.key,
                (unsigned)stored
            );
            stale++;
        }
    }

    if (it != NULL) nvs_release_iterator(it);
    return stale;
}

#ifdef EOM_BOND_PURGE_TEST
// Builds with -DEOM_BOND_PURGE_TEST only, never a release image: plant records before the purge and
// check what it did with them; the result is shown at the end of start-up (main.c). This clears
// every Bluetooth bond on the device. Indexes 99 are beyond what NimBLE reads (1..3 bonds, 1..8
// CCCDs), so NimBLE never loads these even if the purge failed to erase them.
#if ESP_IDF_VERSION_MAJOR >= 5
#define OTHER_SEC_SIZE 80 // struct ble_store_value_sec on ESP-IDF 4.4
#else
#define OTHER_SEC_SIZE 88 // struct ble_store_value_sec on ESP-IDF 6.1
#endif

// Another namespace in the same partition, which the purge must not touch.
#define TEST_CANARY_NAMESPACE "eom_bpt"

static const char* _test_result = "not run";

static void test_plant(void) {
    static const uint8_t zeros[96] = {0};
    nvs_handle_t handle;
    if (nvs_open(BOND_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return;
    // Stale: the other ESP-IDF's size.
    nvs_set_blob(handle, "peer_sec_99", zeros, OTHER_SEC_SIZE);
    nvs_set_blob(handle, "our_sec_99", zeros, OTHER_SEC_SIZE);
    // Not stale (this build's size; a key that is no NimBLE record), erased with the rest.
    nvs_set_blob(handle, "cccd_sec_99", zeros, sizeof(struct ble_store_value_cccd));
    nvs_set_blob(handle, "peer_sec99", zeros, OTHER_SEC_SIZE);
    nvs_commit(handle);
    nvs_close(handle);

    if (nvs_open(TEST_CANARY_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u8(handle, "canary", 1);
    nvs_commit(handle);
    nvs_close(handle);
}

static bool test_exists(nvs_handle_t handle, const char* key) {
    size_t size = 0;
    return nvs_get_blob(handle, key, NULL, &size) == ESP_OK;
}

static void test_check(int stale) {
    bool ok = stale >= 2;

    nvs_handle_t handle;
    if (nvs_open(BOND_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        ok = ok && !test_exists(handle, "peer_sec_99") && !test_exists(handle, "our_sec_99") &&
             !test_exists(handle, "cccd_sec_99") && !test_exists(handle, "peer_sec99");
        nvs_erase_key(handle, "peer_sec_99");
        nvs_erase_key(handle, "our_sec_99");
        nvs_erase_key(handle, "cccd_sec_99");
        nvs_erase_key(handle, "peer_sec99");
        nvs_commit(handle);
        nvs_close(handle);
    } else {
        ok = false;
    }

    uint8_t canary = 0;
    if (nvs_open(TEST_CANARY_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        ok = ok && nvs_get_u8(handle, "canary", &canary) == ESP_OK && canary == 1;
        nvs_erase_all(handle);
        nvs_commit(handle);
        nvs_close(handle);
    } else {
        ok = false;
    }

    _test_result = ok ? "PASS" : "FAIL";
    ESP_LOGW(TAG, "Self-test (%d stale): %s", stale, _test_result);
}

const char* ble_bond_purge_test_result(void) {
    return _test_result;
}
#endif

static int purge(void) {
    nvs_handle_t handle;

    // Read-only first: opening read-write would create the namespace on a device that never bonded.
    esp_err_t err = nvs_open(BOND_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return 0;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to open %s: %s", BOND_NAMESPACE, esp_err_to_name(err));
        return -1;
    }
    int stale = count_stale(handle);
    nvs_close(handle);
    if (stale == 0) return 0;

    // Any stale record clears every bond: a peer's other records (cccd_sec_N, p_dev_rec_N, and on
    // 6.1 csfc_sec_N, local_irk_N, rpa_rec_N) would otherwise stay behind with no bond, and NimBLE
    // never frees them (they can fill the CCCD slots). Only this namespace is erased.
    err = nvs_open(BOND_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_erase_all(handle);
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to clear %s: %s", BOND_NAMESPACE, esp_err_to_name(err));
        return -1;
    }
    return stale;
}

int ble_bond_purge_run(void) {
#ifdef EOM_BOND_PURGE_TEST
    test_plant();
#endif
    int stale = purge();
    if (stale > 0) {
        ESP_LOGW(
            TAG, "%d stale bond records from another ESP-IDF; all Bluetooth bonds cleared", stale
        );
    } else {
        ESP_LOGI(TAG, "Bluetooth bond records from another ESP-IDF: %d", stale);
    }
#ifdef EOM_BOND_PURGE_TEST
    test_check(stale);
#endif
    return stale;
}
