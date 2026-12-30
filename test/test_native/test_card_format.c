/** Format SD Card: when it may start, and how a card is formatted (src/util/card_format.c). */
#include "../../src/util/card_format.c"

#include <string.h>
#include <unity.h>

void test_card_format_may_only_in_manual_with_nothing_running(void) {
    const card_format_device_t idle = { .manual = true };
    TEST_ASSERT_EQUAL(CARD_FORMAT_MAY, card_format_may(&idle));

    card_format_device_t d = idle;
    d.manual = false; // automatic mode, or a plugin has the motor, also at speed 0
    TEST_ASSERT_EQUAL(CARD_FORMAT_NO_SESSION, card_format_may(&d));
    d = idle;
    d.motor = 1;
    TEST_ASSERT_EQUAL(CARD_FORMAT_NO_SESSION, card_format_may(&d));
    d = idle;
    d.recording = true;
    TEST_ASSERT_EQUAL(CARD_FORMAT_NO_RECORDING, card_format_may(&d));
    d = idle;
    d.updating = true;
    TEST_ASSERT_EQUAL(CARD_FORMAT_NO_UPDATE, card_format_may(&d));
    d = (card_format_device_t){ .locked = true, .updating = true, .motor = 9, .recording = true };
    TEST_ASSERT_EQUAL(CARD_FORMAT_NO_LOCKED, card_format_may(&d));
}

void test_card_format_plan_by_size(void) {
    static const struct {
        uint32_t sectors, cluster;
    } cards[] = {
        { 125000, 512 },         // 64 MB
        { 3862528, 16384 },      // 2 GB
        { 7744512, 32768 },      // 4 GB
        { 15523840, 32768 },     // 8 GB
        { 62333952, 32768 },     // 32 GB
        { 124735488, 65536 },    // 64 GB
        { 249737216, 65536 },    // 128 GB
        { 1953525168, 65536 },   // 1 TB
    };
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
        card_format_plan_t plan;
        TEST_ASSERT_TRUE(card_format_plan(cards[i].sectors, &plan));
        TEST_ASSERT_EQUAL_UINT32(cards[i].cluster, plan.cluster_bytes);
        uint32_t clusters = (cards[i].sectors - 2 * plan.align_sectors) / (plan.cluster_bytes / 512);
        TEST_ASSERT_TRUE(clusters > 65525 && clusters < 0x0FFFFFF5);
        // What is erased holds two tables and four clusters, behind the partition's first sectors.
        uint32_t area = card_format_area(cards[i].sectors, &plan, 2);
        uint32_t tables = 2 * (cards[i].sectors / (plan.cluster_bytes / 512) / 128 + 1);
        TEST_ASSERT_TRUE(area >= plan.align_sectors + tables + 4 * (plan.cluster_bytes / 512));
        TEST_ASSERT_TRUE(area <= cards[i].sectors);
    }
    card_format_plan_t plan;
    TEST_ASSERT_FALSE(card_format_plan(0, &plan));
    TEST_ASSERT_FALSE(card_format_plan(99999, &plan));
    TEST_ASSERT_FALSE(card_format_plan(0x80000000u, &plan)); // negative in the driver's int
}

void test_card_format_percent_never_says_done(void) {
    TEST_ASSERT_EQUAL_UINT8(0, card_format_percent(0, 1000));
    TEST_ASSERT_EQUAL_UINT8(50, card_format_percent(500, 1000));
    TEST_ASSERT_EQUAL_UINT8(99, card_format_percent(1000, 1000));
    TEST_ASSERT_EQUAL_UINT8(99, card_format_percent(UINT32_MAX, 1000));
    TEST_ASSERT_EQUAL_UINT8(0, card_format_percent(5, 0));
}

void test_card_format_size_as_printed_on_the_card(void) {
    static const struct {
        uint32_t sectors;
        const char* text;
    } cards[] = {
        { 125000, "64 MB" },      { 1984000, "1 GB" },      { 3862528, "2 GB" },
        { 15523840, "8 GB" },     { 62333952, "32 GB" },    { 62521344, "32 GB" },
        { 124735488, "64 GB" },   { 249737216, "128 GB" },  { 390625000, "200 GB" },
        { 1000215216, "512 GB" },
    };
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
        char text[16];
        card_format_size_text(text, sizeof(text), cards[i].sectors);
        TEST_ASSERT_EQUAL_STRING(cards[i].text, text);
    }
}
