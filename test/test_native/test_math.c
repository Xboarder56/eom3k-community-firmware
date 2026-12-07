#include <unity.h>

static int add(int a, int b) {
    return a + b;
}

void setUp(void) {
}
void tearDown(void) {
}

void test_add(void) {
    TEST_ASSERT_EQUAL_INT(3, add(1, 2));
}

// test_ble_bond_record.c
void test_ble_bond_record_other_idf_size_is_stale(void);
void test_ble_bond_record_own_size_is_kept(void);
void test_ble_bond_record_unknown_key_is_kept(void);
// end of test_ble_bond_record.c

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_add);
    RUN_TEST(test_ble_bond_record_other_idf_size_is_stale);
    RUN_TEST(test_ble_bond_record_own_size_is_kept);
    RUN_TEST(test_ble_bond_record_unknown_key_is_kept);
    return UNITY_END();
}
