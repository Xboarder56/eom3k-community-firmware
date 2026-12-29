/**
 * When a wired accessory that watches the cable gets a sign of life (include/util/accessory_alive.h).
 */
#include "util/accessory_alive.h"

#include <unity.h>

void test_accessory_alive(void) {
    accessory_alive_t a = { 0 };
    uint32_t t = UINT32_MAX - 1500; // the clock wraps on the way
    TEST_ASSERT_FALSE(accessory_alive_due(&a, 0, t));
    TEST_ASSERT_TRUE_MESSAGE(accessory_alive_due(&a, 1, t), "at the start");
    TEST_ASSERT_FALSE(accessory_alive_due(&a, 200, t + 999));

    // Steps of 28 ms for a minute, the speed changing all the time.
    uint32_t last = t, longest = 0;
    int said = 0;
    for (uint32_t ms = 28; ms < 60000; ms += 28) {
        if (!accessory_alive_due(&a, (uint8_t)(1 + ms % 255), t + ms)) continue;
        if (t + ms - last > longest) longest = t + ms - last;
        last = t + ms;
        said++;
    }
    TEST_ASSERT_INT_WITHIN(2, 59, said);
    TEST_ASSERT_TRUE(longest <= 1028);

    // Nothing at 0, and at once with the next start.
    t = last + 10;
    TEST_ASSERT_FALSE(accessory_alive_due(&a, 0, t));
    TEST_ASSERT_TRUE(accessory_alive_due(&a, 5, t + 1));

    // A bus that hangs is left alone for a while; a normal transfer changes nothing.
    accessory_alive_took(&a, 3);
    TEST_ASSERT_TRUE(accessory_alive_due(&a, 5, t + 1001));
    accessory_alive_took(&a, 1000);
    TEST_ASSERT_FALSE(accessory_alive_due(&a, 5, t + 11000));
    TEST_ASSERT_TRUE(accessory_alive_due(&a, 5, t + 11001));
    TEST_ASSERT_TRUE_MESSAGE(accessory_alive_due(&a, 5, t + 12001), "once a second again");
}
