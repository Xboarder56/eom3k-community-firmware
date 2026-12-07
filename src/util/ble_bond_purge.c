#include "util/ble_bond_purge.h"

#include "esp_idf_version.h"
#include "esp_log.h"
#include "host/ble_store.h"
#include "nvs.h"
#include <stdint.h>
#include <string.h>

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
    // Left alone: p_dev_rec_N (host-based privacy, off in both builds; its struct is private to
    // NimBLE) and ead_sec_N (only with encrypted advertising data, off).
};

// Each pass deletes one record and starts the walk over: NVS iterators do not survive a change.
// NimBLE keeps at most a few dozen records (3 bonds, 8 CCCDs); this only bounds a failing erase.
#define MAX_DELETES 64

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

// Find one stale record in the namespace: its key and stored size.
static bool find_stale(nvs_handle_t handle, char key[NVS_KEY_NAME_MAX_SIZE], size_t* size) {
    nvs_iterator_t it;
    bool found = false;

    for (bool more = iter_first(&it); more; more = iter_next(&it)) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);

        size_t stored = 0;
        if (nvs_get_blob(handle, info.key, NULL, &stored) != ESP_OK) continue;
        if (!ble_bond_record_is_stale(info.key, stored, KINDS, sizeof(KINDS) / sizeof(KINDS[0]))) {
            continue;
        }

        strncpy(key, info.key, NVS_KEY_NAME_MAX_SIZE - 1);
        key[NVS_KEY_NAME_MAX_SIZE - 1] = '\0';
        *size = stored;
        found = true;
        break;
    }

    if (it != NULL) nvs_release_iterator(it);
    return found;
}

#ifdef EOM_BOND_PURGE_TEST
// Builds with -DEOM_BOND_PURGE_TEST only, never a release image: plant records in the bond
// namespace before the purge and check what it did with them; the result is shown at the end of
// start-up (main.c). Indexes 99 are beyond what NimBLE reads (1..3 bonds, 1..8 CCCDs), so NimBLE
// never loads these even if the purge failed to delete them.
#if ESP_IDF_VERSION_MAJOR >= 5
#define OTHER_SEC_SIZE 80 // struct ble_store_value_sec on ESP-IDF 4.4
#else
#define OTHER_SEC_SIZE 88 // struct ble_store_value_sec on ESP-IDF 6.1
#endif

static const char* _test_result = "not run";

static void test_plant(void) {
    static const uint8_t zeros[96] = {0};
    nvs_handle_t handle;
    if (nvs_open(BOND_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        _test_result = "FAIL: open";
        return;
    }
    // Deleted: the other ESP-IDF's size.
    nvs_set_blob(handle, "peer_sec_99", zeros, OTHER_SEC_SIZE);
    nvs_set_blob(handle, "our_sec_99", zeros, OTHER_SEC_SIZE);
    // Kept: this build's size, and a key that is no NimBLE record.
    nvs_set_blob(handle, "cccd_sec_99", zeros, sizeof(struct ble_store_value_cccd));
    nvs_set_blob(handle, "peer_sec99", zeros, OTHER_SEC_SIZE);
    nvs_commit(handle);
    nvs_close(handle);
}

static bool test_exists(nvs_handle_t handle, const char* key) {
    size_t size = 0;
    return nvs_get_blob(handle, key, NULL, &size) == ESP_OK;
}

static void test_check(int deleted) {
    nvs_handle_t handle;
    if (nvs_open(BOND_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        _test_result = "FAIL: open";
        return;
    }
    bool ok = deleted >= 2 && !test_exists(handle, "peer_sec_99") &&
              !test_exists(handle, "our_sec_99") && test_exists(handle, "cccd_sec_99") &&
              test_exists(handle, "peer_sec99");
    _test_result = ok ? "PASS" : "FAIL";
    nvs_erase_key(handle, "peer_sec_99");
    nvs_erase_key(handle, "our_sec_99");
    nvs_erase_key(handle, "cccd_sec_99");
    nvs_erase_key(handle, "peer_sec99");
    nvs_commit(handle);
    nvs_close(handle);
    ESP_LOGW(TAG, "Self-test (%d deleted): %s", deleted, _test_result);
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
    nvs_close(handle);

    err = nvs_open(BOND_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to open %s: %s", BOND_NAMESPACE, esp_err_to_name(err));
        return -1;
    }

    int deleted = 0;
    char key[NVS_KEY_NAME_MAX_SIZE];
    size_t size;
    while (deleted < MAX_DELETES && find_stale(handle, key, &size)) {
        err = nvs_erase_key(handle, key);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Unable to delete %s: %s", key, esp_err_to_name(err));
            break;
        }
        ESP_LOGW(
            TAG, "Deleted Bluetooth bond record %s: %u bytes, written by another ESP-IDF", key,
            (unsigned)size
        );
        deleted++;
    }

    if (deleted > 0) nvs_commit(handle);
    nvs_close(handle);
    return deleted;
}

int ble_bond_purge_run(void) {
#ifdef EOM_BOND_PURGE_TEST
    test_plant();
#endif
    int deleted = purge();
    ESP_LOGI(TAG, "Bluetooth bond records from another ESP-IDF deleted: %d", deleted);
#ifdef EOM_BOND_PURGE_TEST
    test_check(deleted);
#endif
    return deleted;
}
