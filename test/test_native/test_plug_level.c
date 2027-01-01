#include "unity.h"
#include "util/plug_level.h"

// An inflated plug: 78 % of the range. Times in ms, one reading every 30.
#define REST 3200

static uint32_t now;

static uint8_t keep(plug_level_t* p, int pressure, uint32_t ms) {
    uint8_t level = p->level;
    for (uint32_t end = now + ms; now < end; now += 30) level = plug_level_update(p, pressure, now);
    return level;
}

static plug_level_t rested(void) {
    plug_level_t p = { 0 };
    now = 50000;
    TEST_ASSERT_EQUAL_UINT8(0, keep(&p, REST, 12000));
    return p;
}

void test_plug_level_moves_with_a_squeeze_on_an_inflated_plug(void) {
    plug_level_t p = rested();
    uint8_t soft = keep(&p, REST + 120, 300);  // 3 %
    uint8_t firm = keep(&p, REST + 240, 300);  // 6 %
    uint8_t hard = keep(&p, REST + 400, 300);  // 10 %
    TEST_ASSERT_GREATER_THAN_UINT8(2, soft);
    TEST_ASSERT_GREATER_THAN_UINT8(soft, firm);
    TEST_ASSERT_EQUAL_UINT8(PLUG_LEVELS, hard);
    TEST_ASSERT_EQUAL_UINT8(0, keep(&p, REST, 300));
}

void test_plug_level_stands_still_at_rest(void) {
    plug_level_t p = rested();
    for (int i = 0; i < 2000; i++, now += 30) {
        TEST_ASSERT_EQUAL_UINT8(0, plug_level_update(&p, REST + (i * 7) % 30, now));
    }
}

void test_plug_level_does_not_flicker_between_two_pictures(void) {
    plug_level_t p = rested();
    keep(&p, REST + 180, 300);
    int changes = 0;
    for (int i = 0; i < 100; i++, now += 30) {
        uint8_t was = p.level;
        if (plug_level_update(&p, REST + 180 + (i % 2 ? 6 : -6), now) != was) changes++;
    }
    TEST_ASSERT_LESS_OR_EQUAL_INT(1, changes);
}

void test_plug_level_finds_the_new_rest_after_pumping(void) {
    plug_level_t p = { 0 };
    now = 50000;
    keep(&p, 0, 2000);
    for (int pressure = 0; pressure < REST; pressure += 20) keep(&p, pressure, 60);
    TEST_ASSERT_EQUAL_UINT8(PLUG_LEVELS, p.level); // pumping
    TEST_ASSERT_EQUAL_UINT8(0, keep(&p, REST, 11000));
    TEST_ASSERT_GREATER_THAN_UINT8(2, keep(&p, REST + 240, 300)); // and a squeeze shows at once
}

void test_plug_level_follows_air_that_leaves(void) {
    plug_level_t p = rested();
    TEST_ASSERT_EQUAL_UINT8(0, keep(&p, 1000, 90));
    TEST_ASSERT_GREATER_THAN_UINT8(2, keep(&p, 1240, 90));
}

void test_plug_level_hard_squeezes_widen_the_scale_for_a_while(void) {
    plug_level_t p = rested();
    TEST_ASSERT_EQUAL_UINT8(PLUG_LEVELS, keep(&p, REST + 800, 300));
    keep(&p, REST, 1000);
    TEST_ASSERT_LESS_THAN_UINT8(10, keep(&p, REST + 400, 300)); // half as hard: not the burst
    keep(&p, REST, 300000);
    TEST_ASSERT_EQUAL_UINT8(PLUG_LEVELS, keep(&p, REST + 400, 300)); // five minutes later it is
}

void test_plug_level_end_of_the_range_is_the_burst(void) {
    plug_level_t p = { 0 };
    now = 50000;
    TEST_ASSERT_EQUAL_UINT8(PLUG_LEVELS, keep(&p, 4095, 20000));
}

void test_plug_level_sensor_fault_and_a_long_pause_start_anew(void) {
    plug_level_t p = rested();
    keep(&p, REST + 400, 300);
    TEST_ASSERT_EQUAL_UINT8(0, plug_level_update(&p, -1, now));
    TEST_ASSERT_EQUAL_UINT8(0, plug_level_update(&p, REST + 400, now)); // the first reading is the rest
    p = rested();
    now += 60000; // another page was open
    TEST_ASSERT_EQUAL_UINT8(0, plug_level_update(&p, REST + 400, now));
}

void test_plug_level_is_calm_after_a_start(void) {
    // The device starts with an inflated plug: a reading of 0 or a rise to the real pressure at first is no squeeze.
    for (int way = 0; way < 2; way++) {
        plug_level_t p = { 0 };
        now = 3000;
        for (int i = 0; i < 700; i++, now += 30) {
            int pressure = way == 0 ? (i == 0 ? 0 : REST) : (i < 50 ? REST * i / 50 : REST);
            TEST_ASSERT_EQUAL_UINT8(0, plug_level_update(&p, pressure, now));
        }
        TEST_ASSERT_GREATER_THAN_UINT8(2, keep(&p, REST + 240, 300));
    }
}

void test_plug_level_survives_the_clock_running_over(void) {
    plug_level_t p = { 0 };
    for (uint32_t i = 0; i < 1000; i++) {
        uint32_t ms = UINT32_MAX - 15000u + i * 30u;
        TEST_ASSERT_LESS_OR_EQUAL_UINT8(PLUG_LEVELS, plug_level_update(&p, REST, ms));
    }
    TEST_ASSERT_EQUAL_UINT8(0, p.level);
}
