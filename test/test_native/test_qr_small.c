/**
 * The QR codes WiFi Setup draws (src/util/qr_small.c). The rows below were made by a second
 * encoder (the Python package qrcode, same mask); tools/wifi-setup/qr_check.py compares more texts
 * with it and reads each code back with a decoder.
 */
#include "../../src/util/qr_small.c"

#include <unity.h>

// "WIFI:T:WPA;S:EOM-7K4Q;P:kmqw-hxtf-cnpa;;": version 3, mask 0
static const uint32_t WIFI_ROWS[29] = {
    0x1fc09e7f, 0x105ab541, 0x175cdc5d, 0x1750545d, 0x175add5d, 0x1059ae41, 0x1fd5557f, 0x000a6a00,
    0x09036655, 0x0ed9488c, 0x1e9678e6, 0x1afff23c, 0x1be3ed4e, 0x0e20491f, 0x18e17252, 0x01877da5,
    0x06fb5bed, 0x08bf161c, 0x1da53d49, 0x12d7972e, 0x1bf2105d, 0x07173700, 0x195b407f, 0x091ef441,
    0x07f6c15d, 0x18816c5d, 0x13c9135d, 0x08de8241, 0x1f73877f,
};
// "http://192.168.1.20": version 2, mask 5
static const uint32_t URL_ROWS[25] = {
    0x01fd367f, 0x01042d41, 0x0175155d, 0x0175fd5d, 0x01744a5d, 0x01051841, 0x01fd557f,
    0x00000900, 0x00e78941, 0x00f3e514, 0x01acf351, 0x0131ad89, 0x010732de, 0x008084b7,
    0x01aa9ddd, 0x01510f85, 0x005f09fd, 0x0051f500, 0x0135087f, 0x00913641, 0x017fd65d,
    0x01ac445d, 0x01421a5d, 0x011dcc41, 0x0125e57f,
};
// "a": version 1, mask 5
static const uint32_t A_ROWS[21] = {
    0x001fda7f, 0x00104d41, 0x00174b5d, 0x00174d5d, 0x0017525d, 0x00104c41, 0x001fd57f,
    0x00000300, 0x000e6d41, 0x0013b819, 0x0000d674, 0x000af9aa, 0x001ffbcb, 0x00141300,
    0x000f2e7f, 0x001c4441, 0x00072e5d, 0x0002fa5d, 0x001bba5d, 0x0002fc41, 0x000c957f,
};

void test_qr_small_is_the_code_a_second_encoder_makes(void) {
    qr_small_t q;
    const char* wifi = "WIFI:T:WPA;S:EOM-7K4Q;P:kmqw-hxtf-cnpa;;";
    TEST_ASSERT_TRUE(qr_small_encode(wifi, strlen(wifi), &q));
    TEST_ASSERT_EQUAL(29, q.size);
    TEST_ASSERT_EQUAL(0, q.mask);
    TEST_ASSERT_EQUAL_HEX32_ARRAY(WIFI_ROWS, q.row, 29);

    const char* url = "http://192.168.1.20";
    TEST_ASSERT_TRUE(qr_small_encode(url, strlen(url), &q));
    TEST_ASSERT_EQUAL(25, q.size);
    TEST_ASSERT_EQUAL(5, q.mask);
    TEST_ASSERT_EQUAL_HEX32_ARRAY(URL_ROWS, q.row, 25);

    TEST_ASSERT_TRUE(qr_small_encode("a", 1, &q));
    TEST_ASSERT_EQUAL(21, q.size);
    TEST_ASSERT_EQUAL_HEX32_ARRAY(A_ROWS, q.row, 21);
    TEST_ASSERT_TRUE(qr_small_dark(&q, 0, 0));
    TEST_ASSERT_FALSE(qr_small_dark(&q, 7, 0)); // beside the corner mark
}

void test_qr_small_takes_the_smallest_size_that_holds_the_text(void) {
    qr_small_t q;
    char text[64];
    memset(text, 'x', sizeof(text));
    for (size_t n = 0; n <= 43; n++) {
        bool ok = qr_small_encode(text, n, &q);
        int want = n <= 14 ? 21 : n <= 26 ? 25 : n <= 42 ? 29 : 0;
        TEST_ASSERT_EQUAL(want != 0, ok);
        TEST_ASSERT_EQUAL(want, q.size);
        // Nothing outside the code's square.
        for (int y = 0; y < QR_SMALL_MAX_SIZE; y++) {
            uint32_t outside = y < q.size ? ~((1u << q.size) - 1u) : 0xffffffffu;
            TEST_ASSERT_EQUAL_HEX32(0, q.row[y] & outside);
        }
    }
    TEST_ASSERT_FALSE(qr_small_encode(NULL, 4, &q));
    TEST_ASSERT_EQUAL(0, q.size);
}
