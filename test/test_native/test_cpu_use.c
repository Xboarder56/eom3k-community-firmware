/** How busy the processor is (src/util/cpu_use.c). */
#include "../../src/util/cpu_use.c"
#include <unity.h>

void test_cpu_use(void) {
    cpu_use_t u = CPU_USE_INIT;
    // The first sample only starts it. Everything near the 32-bit wrap.
    uint32_t t = 0xFFFFFF00u;
    uint32_t c[CPU_USE_COUNT] = { 0xFFFFF000u, 100, 200, 300 };
    cpu_use_sample(&u, t, c);
    TEST_ASSERT_FALSE(u.valid);

    // 5 s: core 0 idle for 4.4 s, core 1 for 3.3 s, the control loop 1.4 s, the plugins 0.2 s.
    t += 5000000, c[0] += 4400000, c[1] += 3300000, c[2] += 1400000, c[3] += 200000;
    cpu_use_sample(&u, t, c);
    TEST_ASSERT_TRUE(u.valid);
    TEST_ASSERT_EQUAL(12, u.now[CPU_USE_CORE0]);
    TEST_ASSERT_EQUAL(34, u.now[CPU_USE_CORE1]);
    TEST_ASSERT_EQUAL(28, u.now[CPU_USE_MAIN]);
    TEST_ASSERT_EQUAL(4, u.now[CPU_USE_PLUGIN]);

    // Never idle, then an idle count that catches up: 100 and 0, not beyond.
    t += 5000000, c[2] += 5000000;
    cpu_use_sample(&u, t, c);
    TEST_ASSERT_EQUAL(100, u.now[CPU_USE_CORE0]);
    TEST_ASSERT_EQUAL(100, u.now[CPU_USE_MAIN]);
    TEST_ASSERT_EQUAL(0, u.now[CPU_USE_PLUGIN]);
    t += 5000000, c[0] += 5100000, c[1] += 5000000;
    cpu_use_sample(&u, t, c);
    TEST_ASSERT_EQUAL(0, u.now[CPU_USE_CORE0]);
    TEST_ASSERT_EQUAL(100, u.most[CPU_USE_CORE0]);
    TEST_ASSERT_EQUAL(4, u.most[CPU_USE_PLUGIN]);

    cpu_use_reset(&u);
    TEST_ASSERT_EQUAL(0, u.most[CPU_USE_CORE0]);
    TEST_ASSERT_EQUAL(0, u.most[CPU_USE_PLUGIN]);
    // No time passed: nothing to divide by, nothing changes.
    cpu_use_sample(&u, t, c);
    TEST_ASSERT_EQUAL(0, u.now[CPU_USE_CORE0]);
}
