#ifndef __util__ble_bond_purge_h
#define __util__ble_bond_purge_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

/**
 * Bluetooth bond records left by a firmware built on a different ESP-IDF.
 *
 * NimBLE keeps bonds as NVS blobs in the namespace "nimble_bond": peer_sec_N, our_sec_N and
 * cccd_sec_N (N = 1, 2, ...), on ESP-IDF 6 also csfc_sec_N, local_irk_N, rpa_rec_N and ead_sec_N.
 * The bond keys (peer_sec, our_sec) are 80 bytes on ESP-IDF 4.4 and 88 bytes on ESP-IDF 6.1, which
 * added fields. ESP-IDF 4.4 reads a record into a stack buffer of its own size using the size
 * stored in NVS, so an 88-byte record from a 6.1 build overflows it at Bluetooth start. ESP-IDF 6.1
 * checks the size and fails to load the records instead.
 *
 * At every start, before NimBLE starts, each build looks for records whose stored size is not the
 * size this build uses for that key (keys of a kind it does not know never count). If there is
 * one, it erases the whole namespace: every bond is lost and each peer pairs again, but no record
 * of a half-removed bond stays behind. Nothing outside this namespace is touched.
 */

/** One kind of bond record: the key prefix ("peer_sec" for "peer_sec_1") and its size. */
typedef struct {
    const char* prefix;
    size_t size;
} ble_bond_record_kind_t;

/**
 * True if the record under key, holding size bytes, is of a kind in kinds and that kind has a
 * different size here. A key matches a kind only as "<prefix>_<digits>". Pure, host-tested.
 */
bool ble_bond_record_is_stale(
    const char* key, size_t size, const ble_bond_record_kind_t* kinds, size_t kind_count
);

/**
 * Erase all bonds if any record is stale (ble_bond_record_is_stale with this build's record
 * sizes). Call after nvs_flash_init and before NimBLE starts, whether or not Bluetooth is on.
 * Logs the result.
 *
 * @return the number of stale records found (all bonds were then erased), 0 if none, or -1 if the
 *         namespace could not be read or erased.
 */
int ble_bond_purge_run(void);

#ifdef EOM_BOND_PURGE_TEST
/** Builds with -DEOM_BOND_PURGE_TEST only: the result of the boot self-test, for a toast. */
const char* ble_bond_purge_test_result(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
