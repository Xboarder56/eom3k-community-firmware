/**
 * The HTTPS server's port, what counts as a certificate, and what configSet refuses (src/util/https_setup.c).
 */
#include "../../src/util/https_setup.c"

#include <stddef.h>
#include <unity.h>

void test_https_setup_ports(void) {
    TEST_ASSERT_EQUAL_UINT16(443, https_setup_port(80));
    TEST_ASSERT_EQUAL_UINT16(443, https_setup_port(443));
    TEST_ASSERT_EQUAL_UINT16(8443, https_setup_port(8443));
}

void test_https_setup_knows_a_certificate_and_a_key(void) {
    const char* cert = "-----BEGIN CERTIFICATE-----\nMIIB\n-----END CERTIFICATE-----\n";
    const char* key = "-----BEGIN PRIVATE KEY-----\nMIIB\n-----END PRIVATE KEY-----\n";
    TEST_ASSERT_TRUE(https_setup_is_certificate(cert));
    TEST_ASSERT_TRUE(https_setup_is_private_key(key));
    TEST_ASSERT_TRUE(https_setup_is_private_key("-----BEGIN RSA PRIVATE KEY-----\nMIIB"));
    TEST_ASSERT_TRUE(https_setup_is_private_key("-----BEGIN EC PRIVATE KEY-----\nMIIB"));
    // Swapped, empty, missing, another kind of file, a key with a password.
    TEST_ASSERT_FALSE(https_setup_is_certificate(key));
    TEST_ASSERT_FALSE(https_setup_is_private_key(cert));
    TEST_ASSERT_FALSE(https_setup_is_certificate(""));
    TEST_ASSERT_FALSE(https_setup_is_private_key(""));
    TEST_ASSERT_FALSE(https_setup_is_certificate(NULL));
    TEST_ASSERT_FALSE(https_setup_is_private_key(NULL));
    TEST_ASSERT_FALSE(https_setup_is_certificate("<html>404</html>"));
    TEST_ASSERT_FALSE(https_setup_is_private_key("-----BEGIN ENCRYPTED PRIVATE KEY-----\nMIIB"));
}

void test_https_setup_refuses_ssl_without_its_files(void) {
    // was_on, on, paths_change, files_ok
    TEST_ASSERT_EQUAL(HTTPS_SETUP_DROP_SSL, https_setup_check(false, true, false, false));
    TEST_ASSERT_EQUAL(HTTPS_SETUP_DROP_SSL, https_setup_check(false, true, true, false));
    TEST_ASSERT_EQUAL(HTTPS_SETUP_DROP_PATHS, https_setup_check(true, true, true, false));
    // Nothing that sets HTTPS up anew, or turns it off, is refused, whatever the files.
    for (int ok = 0; ok < 2; ok++) for (int paths = 0; paths < 2; paths++) {
        TEST_ASSERT_EQUAL(HTTPS_SETUP_TAKE, https_setup_check(false, false, paths, ok));
        TEST_ASSERT_EQUAL(HTTPS_SETUP_TAKE, https_setup_check(true, false, paths, ok));
        TEST_ASSERT_FALSE(https_setup_must_check(true, false, paths));
    }
    TEST_ASSERT_EQUAL(HTTPS_SETUP_TAKE, https_setup_check(true, true, false, false)); // sent back
    TEST_ASSERT_FALSE(https_setup_must_check(true, true, false));
    for (int was = 0; was < 2; was++) {
        TEST_ASSERT_EQUAL(HTTPS_SETUP_TAKE, https_setup_check(was, true, true, true));
    }
}
