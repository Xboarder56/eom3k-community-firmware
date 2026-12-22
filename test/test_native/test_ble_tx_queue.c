/**
 * A toy's waiting writes (src/util/ble_tx_queue.c): the newest of each kind waits, nothing older of
 * a kind goes out after it, and what a plugin wrote last is the last thing the toy gets.
 */
#include "../../src/util/ble_tx_queue.c"

#include <stdio.h>
#include <stdlib.h>
#include <unity.h>

#define TOY 12 // a characteristic's handle

static bool put(ble_tx_queue_t* q, const char* text) {
    return ble_tx_queue_push(q, text, strlen(text), false, TOY);
}

// The next frame's text, as the toy gets it ("" if none waits); the stack takes it.
static const char* send(ble_tx_queue_t* q) {
    static char text[BLE_TX_FRAME_MAX + 1];
    const ble_tx_frame_t* f = ble_tx_queue_front(q);
    text[0] = '\0';
    if (f == NULL) return text;
    memcpy(text, f->data, f->len);
    text[f->len] = '\0';
    ble_tx_queue_sent(q, f->seq);
    return text;
}

static size_t name_len(const char* text) {
    return ble_tx_name_len(text, strlen(text));
}

void test_ble_tx_queue_command_names(void) {
    TEST_ASSERT_EQUAL(8, name_len("Vibrate:12;"));
    TEST_ASSERT_EQUAL(9, name_len("Vibrate2:0;"));
    TEST_ASSERT_EQUAL(10, name_len("Air:Level:3;"));
    TEST_ASSERT_EQUAL(8, name_len("Vibrate:"));
    TEST_ASSERT_EQUAL(8, name_len("Battery;"));
    // No name: these are values, and the newest replaces a waiting one.
    TEST_ASSERT_EQUAL(0, name_len("a")); // Nobra
    TEST_ASSERT_EQUAL(0, name_len("p"));
    TEST_ASSERT_EQUAL(0, name_len(";"));
    TEST_ASSERT_EQUAL(0, name_len("T00BV128\n")); // M1K
    TEST_ASSERT_EQUAL(0, name_len("S01BV0\n"));
    TEST_ASSERT_EQUAL(0, name_len("Vibrate:5;\n"));
    TEST_ASSERT_EQUAL(0, name_len("Vibrate:5;Rotate:3;")); // the "name" would hold a value
    TEST_ASSERT_EQUAL(0, name_len("{\"a\":1,\"b\":2}"));
    TEST_ASSERT_EQUAL(0, ble_tx_name_len("\xb0\x0f\x3a\x00", 4));
    TEST_ASSERT_EQUAL(0, name_len(""));
}

void test_ble_tx_queue_newest_of_a_kind_waits(void) {
    ble_tx_queue_t q = { 0 };
    TEST_ASSERT_NULL(ble_tx_queue_front(&q));
    TEST_ASSERT_TRUE(put(&q, "Vibrate:18;"));
    TEST_ASSERT_TRUE(put(&q, "Vibrate:19;"));
    TEST_ASSERT_TRUE(put(&q, "Vibrate:0;"));
    TEST_ASSERT_EQUAL_STRING("Vibrate:0;", send(&q));
    TEST_ASSERT_EQUAL_STRING("", send(&q));

    // Nobra's letters and binary frames, as before the queue.
    put(&q, "n");
    put(&q, "o");
    put(&q, "p");
    TEST_ASSERT_EQUAL_STRING("p", send(&q));
    TEST_ASSERT_EQUAL_STRING("", send(&q));
    ble_tx_queue_push(&q, "\xbf\x19\x00", 3, true, TOY);
    ble_tx_queue_push(&q, "\xb0\x0f\x00", 3, true, TOY);
    TEST_ASSERT_EQUAL(1, q.count);
    TEST_ASSERT_EQUAL_HEX8(0xb0, (uint8_t)ble_tx_queue_front(&q)->data[0]);
}

void test_ble_tx_queue_two_motors_both_get_their_stop(void) {
    ble_tx_queue_t q = { 0 };
    put(&q, "Vibrate:20;");
    put(&q, "Rotate:12;");
    TEST_ASSERT_EQUAL_STRING("Vibrate:20;", send(&q));
    put(&q, "Vibrate:0;");
    put(&q, "Rotate:0;");
    // Rotate kept its place, so it goes first, and once more as it was written last.
    TEST_ASSERT_EQUAL_STRING("Rotate:0;", send(&q));
    TEST_ASSERT_EQUAL_STRING("Vibrate:0;", send(&q));
    TEST_ASSERT_EQUAL_STRING("Rotate:0;", send(&q));
    TEST_ASSERT_EQUAL_STRING("", send(&q));
}

void test_ble_tx_queue_every_kind_gets_its_turn(void) {
    // Both written faster than the toy answers: neither is left out.
    ble_tx_queue_t q = { 0 };
    int vibrate = 0, rotate = 0;
    for (int i = 0; i < 100; i++) {
        char text[24];
        snprintf(text, sizeof(text), "Vibrate:%d;", i);
        put(&q, text);
        snprintf(text, sizeof(text), "Rotate:%d;", i);
        put(&q, text);
        if (send(&q)[0] == 'V') vibrate++;
        else rotate++;
    }
    TEST_ASSERT_INT_WITHIN(1, 50, vibrate);
    TEST_ASSERT_INT_WITHIN(1, 50, rotate);
}

void test_ble_tx_queue_last_written_is_last_sent(void) {
    // A plugin that starts a preset and stops the toy with another command.
    ble_tx_queue_t q = { 0 };
    put(&q, "Vibrate:5;");
    put(&q, "Preset:1;");
    put(&q, "Vibrate:0;");
    TEST_ASSERT_EQUAL_STRING("Vibrate:0;", send(&q));
    TEST_ASSERT_EQUAL_STRING("Preset:1;", send(&q));
    TEST_ASSERT_EQUAL_STRING("Vibrate:0;", send(&q));
    TEST_ASSERT_EQUAL_STRING("", send(&q));
}

void test_ble_tx_queue_characteristic_and_response_are_part_of_the_kind(void) {
    ble_tx_queue_t q = { 0 };
    ble_tx_queue_push(&q, "Vibrate:1;", 10, false, TOY);
    ble_tx_queue_push(&q, "Vibrate:2;", 10, true, TOY);
    ble_tx_queue_push(&q, "Vibrate:3;", 10, false, TOY + 2);
    TEST_ASSERT_EQUAL(3, q.count);
    ble_tx_queue_push(&q, "Vibrate:4;", 10, true, TOY);
    TEST_ASSERT_EQUAL(3, q.count);
    TEST_ASSERT_EQUAL_STRING("Vibrate:1;", send(&q));
    TEST_ASSERT_TRUE(ble_tx_queue_front(&q)->no_rsp);
}

void test_ble_tx_queue_full_drops_the_oldest(void) {
    ble_tx_queue_t q = { 0 };
    TEST_ASSERT_TRUE(put(&q, "A:1;"));
    TEST_ASSERT_TRUE(put(&q, "B:1;"));
    TEST_ASSERT_TRUE(put(&q, "C:1;"));
    TEST_ASSERT_TRUE(put(&q, "D:1;"));
    TEST_ASSERT_TRUE(put(&q, "A:2;")); // in A's place, but now the newest: B is the oldest
    TEST_ASSERT_FALSE(put(&q, "E:1;"));
    TEST_ASSERT_EQUAL(BLE_TX_QUEUE_MAX, q.count);
    TEST_ASSERT_EQUAL_STRING("A:2;", send(&q));
    TEST_ASSERT_EQUAL_STRING("C:1;", send(&q));
    TEST_ASSERT_EQUAL_STRING("D:1;", send(&q));
    // A was written after C and D: again after them, before E.
    TEST_ASSERT_EQUAL_STRING("E:1;", send(&q));
    TEST_ASSERT_EQUAL_STRING("A:2;", send(&q));
    TEST_ASSERT_EQUAL_STRING("E:1;", send(&q));
    TEST_ASSERT_EQUAL_STRING("", send(&q));
}

void test_ble_tx_queue_retry_keeps_the_place_and_counts_per_frame(void) {
    ble_tx_queue_t q = { 0 };
    put(&q, "Vibrate:0;");
    put(&q, "Rotate:0;");
    for (int i = 0; i < 5; i++) ble_tx_queue_busy(&q, ble_tx_queue_front(&q)->seq);
    TEST_ASSERT_EQUAL(5, ble_tx_queue_front(&q)->tries);
    TEST_ASSERT_EQUAL_STRING_LEN("Vibrate:0;", ble_tx_queue_front(&q)->data, 10);
    // The other's stop has all its tries left.
    ble_tx_queue_failed(&q, ble_tx_queue_front(&q)->seq);
    TEST_ASSERT_EQUAL(0, ble_tx_queue_front(&q)->tries);
    TEST_ASSERT_EQUAL_STRING("Rotate:0;", send(&q));

    // A count that would wrap stops at its end.
    put(&q, "Vibrate:0;");
    for (int i = 0; i < 300; i++) ble_tx_queue_busy(&q, ble_tx_queue_front(&q)->seq);
    TEST_ASSERT_EQUAL(255, ble_tx_queue_front(&q)->tries);
}

void test_ble_tx_queue_newer_write_while_one_is_being_sent(void) {
    // Written between the copy that goes out and the stack's answer: the answer is about the old
    // one, whatever it is, and the newer one stays, untried.
    void (*const answers[])(ble_tx_queue_t*, uint32_t) = {
        ble_tx_queue_sent, ble_tx_queue_failed, ble_tx_queue_busy
    };
    for (size_t i = 0; i < 3; i++) {
        ble_tx_queue_t q = { 0 };
        put(&q, "Vibrate:20;");
        uint32_t seq = ble_tx_queue_front(&q)->seq;
        put(&q, "Vibrate:0;");
        answers[i](&q, seq);
        TEST_ASSERT_EQUAL(1, q.count);
        TEST_ASSERT_EQUAL(0, ble_tx_queue_front(&q)->tries);
        TEST_ASSERT_EQUAL_STRING("Vibrate:0;", send(&q));
    }
}

void test_ble_tx_queue_lengths(void) {
    ble_tx_queue_t q = { 0 };
    char big[200];
    memset(big, 'x', sizeof(big));
    put(&q, "Vibrate:5;");
    TEST_ASSERT_TRUE(ble_tx_queue_push(&q, "", 0, false, TOY)); // nothing to send, nothing lost
    TEST_ASSERT_EQUAL(1, q.count);
    ble_tx_queue_push(&q, big, sizeof(big), false, TOY);
    send(&q);
    TEST_ASSERT_EQUAL(BLE_TX_FRAME_MAX, ble_tx_queue_front(&q)->len);
}

// Random writes, sends, busy answers and writes that come in the middle of a send, with the write
// count wrapping at some point. Checked against what was written.
void test_ble_tx_queue_random_order(void) {
    static const char* const names[] = { "Vibrate:", "Vibrate2:", "Rotate:", "Air:Level:" };
    srand(1);
    for (int round = 0; round < 3000; round++) {
        ble_tx_queue_t q = { .last_seq = UINT32_MAX - rand() % 150 };
        int kinds = 1 + rand() % 4;
        int written[4] = { 0 }, got[4] = { 0 }, when[4] = { 0 }, arrived[4] = { 0 };
        int clock = 0;
        for (int step = 0; step < 60 || q.count != 0; step++) {
            for (int writes = step < 60 ? rand() % 4 : 0; writes > 0; writes--) {
                int k = rand() % kinds;
                char text[24];
                snprintf(text, sizeof(text), "%s%d;", names[k], ++written[k]);
                TEST_ASSERT_TRUE(put(&q, text));
                when[k] = ++clock;
            }
            const ble_tx_frame_t* f = ble_tx_queue_front(&q);
            if (f == NULL) continue;
            ble_tx_frame_t copy = *f;
            if (step < 60 && rand() % 3 == 0) { // written during the send
                int k = rand() % kinds;
                char text[24];
                snprintf(text, sizeof(text), "%s%d;", names[k], ++written[k]);
                put(&q, text);
                when[k] = ++clock;
            }
            if (rand() % 4 == 0) {
                ble_tx_queue_busy(&q, copy.seq);
                continue;
            }
            ble_tx_queue_sent(&q, copy.seq);
            size_t name = ble_tx_name_len(copy.data, copy.len);
            int k = 0;
            while (strncmp(copy.data, names[k], name) != 0 || strlen(names[k]) != name) k++;
            copy.data[copy.len] = '\0';
            int value = atoi(copy.data + name);
            TEST_ASSERT_TRUE_MESSAGE(value >= got[k], "an older value after a newer one");
            got[k] = value;
            arrived[k] = ++clock;
            TEST_ASSERT_TRUE_MESSAGE(q.count <= kinds, "more than one of a kind waits");
        }
        for (int a = 0; a < kinds; a++) {
            TEST_ASSERT_EQUAL_MESSAGE(written[a], got[a], "the last write of a kind did not go out");
            for (int b = 0; b < kinds; b++) {
                if (when[a] == 0 || when[b] == 0) continue;
                TEST_ASSERT_EQUAL_MESSAGE(when[a] < when[b], arrived[a] < arrived[b], "last order");
            }
        }
    }
}
