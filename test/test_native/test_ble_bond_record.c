/*
 * Bluetooth bond records from a build on another ESP-IDF (src/util/ble_bond_record.c): which NVS
 * records in "nimble_bond" the boot purge deletes. Sizes as measured: struct ble_store_value_sec is
 * 80 bytes on ESP-IDF 4.4 and 88 on 6.1.
 */
#include "../../src/util/ble_bond_record.c"

#include <unity.h>

static const ble_bond_record_kind_t KINDS_44[] = {
    {"peer_sec", 80},
    {"our_sec", 80},
    {"cccd_sec", 16},
};

static const ble_bond_record_kind_t KINDS_61[] = {
    {"peer_sec", 88},
    {"our_sec", 88},
    {"cccd_sec", 16},
};

#define N(kinds) (sizeof(kinds) / sizeof(kinds[0]))

void test_ble_bond_record_other_idf_size_is_stale(void) {
    // 4.4 build, records of a 6.1 build.
    TEST_ASSERT_TRUE(ble_bond_record_is_stale("peer_sec_1", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_TRUE(ble_bond_record_is_stale("our_sec_3", 88, KINDS_44, N(KINDS_44)));
    // 6.1 build, records of a 4.4 build.
    TEST_ASSERT_TRUE(ble_bond_record_is_stale("peer_sec_2", 80, KINDS_61, N(KINDS_61)));
    TEST_ASSERT_TRUE(ble_bond_record_is_stale("our_sec_1", 80, KINDS_61, N(KINDS_61)));
    // Any other size is stale too, larger or smaller.
    TEST_ASSERT_TRUE(ble_bond_record_is_stale("cccd_sec_8", 20, KINDS_61, N(KINDS_61)));
    TEST_ASSERT_TRUE(ble_bond_record_is_stale("peer_sec_10", 0, KINDS_44, N(KINDS_44)));
}

void test_ble_bond_record_own_size_is_kept(void) {
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec_1", 80, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("our_sec_2", 88, KINDS_61, N(KINDS_61)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("cccd_sec_8", 16, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("cccd_sec_8", 16, KINDS_61, N(KINDS_61)));
}

void test_ble_bond_record_unknown_key_is_kept(void) {
    // Kinds this build does not list (6.1-only keys on 4.4, privacy records): never touched.
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("csfc_sec_1", 4, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("p_dev_rec_1", 200, KINDS_61, N(KINDS_61)));
    // Not "<prefix>_<digits>".
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec_", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec1", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec_1a", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec_x", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("xpeer_sec_1", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_secs_1", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("", 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale(NULL, 88, KINDS_44, N(KINDS_44)));
    TEST_ASSERT_FALSE(ble_bond_record_is_stale("peer_sec_1", 88, KINDS_44, 0));
}
