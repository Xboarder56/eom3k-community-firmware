/**
 * The HTTPS server's port, its fallback, and what counts as a certificate (src/util/https_setup.c).
 */
#include "../../src/util/https_setup.c"

#include <stddef.h>
#include <unity.h>

void test_https_setup_ports(void) {
    TEST_ASSERT_EQUAL_UINT16(443, https_setup_port(80));
    TEST_ASSERT_EQUAL_UINT16(443, https_setup_port(443));
    TEST_ASSERT_EQUAL_UINT16(8443, https_setup_port(8443));
    TEST_ASSERT_EQUAL_UINT16(80, https_setup_fallback_port(80));
    TEST_ASSERT_EQUAL_UINT16(80, https_setup_fallback_port(443));
    TEST_ASSERT_EQUAL_UINT16(8443, https_setup_fallback_port(8443));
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
