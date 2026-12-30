/**
 * Searching and connecting accessories for a client (src/util/accessory_remote.c): the rules alone.
 * What the device does with them: test_accessory_link.c.
 */
#include "../../src/util/accessory_remote.c"
#include "util/toy_leave.h"

#include <unity.h>

static accessory_found_t room[2][ACCESSORY_FOUND_MAX];
static const uint8_t A[6] = { 0xC0, 0x11, 0x22, 0x33, 0x44, 0x5E }, B[6] = { 0xC0, 0x11, 0x22, 0x33, 0x44, 0x5F };

static accessory_remote_t searching(bool wired, uint32_t now) {
    accessory_remote_t r = { .wired = wired };
    TEST_ASSERT_NULL(accessory_remote_ask_search(&r, room[wired], now));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_IT, accessory_remote_take_search(&r, now));
    return r;
}

void test_accessory_remote_refusals(void) {
    const accessory_device_t free_device = { .bluetooth_running = true };
    for (int a = ACCESSORY_BT_SEARCH; a <= ACCESSORY_PORT_CONNECT; a++) {
        bool bluetooth = a == ACCESSORY_BT_SEARCH || a == ACCESSORY_BT_CONNECT;
        accessory_device_t d = free_device;
        TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_refusal(a, &d));
        // Each alone, from the last in the order to the first: the earlier one is what is said.
        d.phone_slot = true;
        TEST_ASSERT_EQUAL_INT(
            a == ACCESSORY_BT_CONNECT ? ACCESSORY_PHONE_SLOT : ACCESSORY_NONE, accessory_remote_refusal(a, &d)
        );
        d.busy = true;
        TEST_ASSERT_EQUAL_INT(ACCESSORY_BUSY, accessory_remote_refusal(a, &d));
        d.bluetooth_running = false; // the port needs no Bluetooth
        TEST_ASSERT_EQUAL_INT(
            bluetooth ? ACCESSORY_BLUETOOTH_OFF : ACCESSORY_BUSY, accessory_remote_refusal(a, &d)
        );
        d.session = true;
        TEST_ASSERT_EQUAL_INT(ACCESSORY_SESSION_ACTIVE, accessory_remote_refusal(a, &d));
        d.locked = true;
        TEST_ASSERT_EQUAL_INT(ACCESSORY_LOCKED, accessory_remote_refusal(a, &d));
        d.updating = true;
        TEST_ASSERT_EQUAL_INT(ACCESSORY_UPDATING, accessory_remote_refusal(a, &d));
    }
}

void test_accessory_remote_code_names(void) {
    // Clients compare these.
    static const char* const names[] = {
        "", "updating", "locked", "session_active", "bluetooth_off", "busy", "not_found", "phone_slot",
        "no_memory", "done", "stopped", "connecting", "device_menu", "connected", "no_driver",
        "already_connected", "still_disconnecting", "unsupported", "failed",
    };
    for (int i = 0; i <= ACCESSORY_FAILED; i++) {
        TEST_ASSERT_EQUAL_STRING(names[i], accessory_code_name((accessory_code_t)i));
    }
}

void test_accessory_remote_addresses(void) {
    char text[ACCESSORY_ADDRESS_LEN];
    accessory_remote_t bt = searching(false, 0);
    TEST_ASSERT_TRUE(accessory_remote_add(&bt, "Toy", A, 1));
    accessory_remote_address(&bt, &bt.found[0], text);
    TEST_ASSERT_EQUAL_STRING("c0:11:22:33:44:5e", text);

    const uint8_t zeros[6] = { 0x00, 0x11, 0, 0, 0, 0 }; // a 0 ends nothing here
    accessory_remote_add(&bt, "Zeros", zeros, 0);
    accessory_remote_address(&bt, &bt.found[1], text);
    TEST_ASSERT_EQUAL_STRING("00:11:00:00:00:00", text);

    accessory_remote_t port = searching(true, 0);
    const uint8_t direct[6] = { 0x69 }, behind[6] = { 0x50, 0x69 };
    accessory_remote_add(&port, "One", direct, 0);
    accessory_remote_add(&port, "Two", behind, 0);
    accessory_remote_address(&port, &port.found[0], text);
    TEST_ASSERT_EQUAL_STRING("69", text);
    accessory_remote_address(&port, &port.found[1], text);
    TEST_ASSERT_EQUAL_STRING("50:69", text);

    // Only whole addresses that were found, in either letter case.
    static const char* const wrong[] = {
        "", "c", "c0", "c0:11:22:33:44", "c0:11:22:33:44:5", "c0:11:22:33:44:5e:", "c0:11:22:33:44:5e:00",
        "c0-11-22-33-44-5e", " c0:11:22:33:44:5e", "c0:11:22:33:44:5g", "c0:11:22:33:44:60", "Toy",
    };
    for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
        TEST_ASSERT_EQUAL_INT_MESSAGE(ACCESSORY_NOT_FOUND, accessory_remote_ask_connect(&bt, wrong[i], 0), wrong[i]);
        TEST_ASSERT_EQUAL_INT(ACCESSORY_IDLE, bt.connect);
    }
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_ask_connect(&bt, "C0:11:22:33:44:5E", 0));
    TEST_ASSERT_EQUAL_STRING("Toy", bt.target.name);
    TEST_ASSERT_EQUAL_UINT8(1, bt.target.type);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_ask_connect(&port, "50:69", 0));
    TEST_ASSERT_EQUAL_STRING("Two", port.target.name);
}

void test_accessory_remote_found_once_and_sixteen_at_most(void) {
    accessory_remote_t r = searching(false, 0);
    char longest[60];
    memset(longest, 'x', sizeof(longest));
    longest[sizeof(longest) - 1] = '\0';
    TEST_ASSERT_TRUE(accessory_remote_add(&r, longest, A, 0));
    TEST_ASSERT_EQUAL_size_t(ACCESSORY_NAME_MAX, strlen(r.found[0].name));
    TEST_ASSERT_FALSE(accessory_remote_add(&r, "Again", A, 0));
    TEST_ASSERT_FALSE(accessory_remote_add(&r, "Again", A, 1)); // its text would be the same
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    for (int i = 0; i < 40; i++) {
        const uint8_t more[6] = { 1, 2, 3, 4, 5, (uint8_t)i };
        TEST_ASSERT_EQUAL_INT(i < ACCESSORY_FOUND_MAX - 1, accessory_remote_add(&r, "More", more, 0));
    }
    TEST_ASSERT_EQUAL_UINT8(ACCESSORY_FOUND_MAX, r.count);
}

void test_accessory_remote_heard_twice(void) {
    static const uint8_t C[6] = { 1, 2, 3, 4, 5, 6 };
    accessory_remote_t r = searching(false, 0);
    // Not wanted: never listed, whole or shortened.
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "Lamp", false, false, A, 0));
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "Lam", true, false, A, 0));
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
    // A shortened name that no plugin takes, then the whole one.
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "The Handy", false, true, A, 1));
    TEST_ASSERT_EQUAL_UINT8(1, r.found[0].type);
    // A whole name stays, whatever comes after it.
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "The H", true, true, A, 1));
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "Other", false, true, A, 1));
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "Other", false, false, A, 1));
    TEST_ASSERT_EQUAL_STRING("The Handy", r.found[0].name);
    // A shortened one is replaced by the whole one, in its place in the list.
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "Nova", true, true, B, 0));
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "Wand", false, true, C, 0));
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "No", true, true, B, 0));
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "Nova 2", false, true, B, 0));
    TEST_ASSERT_EQUAL_UINT8(3, r.count);
    TEST_ASSERT_EQUAL_STRING("Nova 2", r.found[1].name);
    TEST_ASSERT_EQUAL_STRING("Wand", r.found[2].name);
    // Or it is taken off, from the middle and from the end.
    r = searching(false, 0);
    accessory_remote_heard(&r, "Nova", true, true, B, 0);
    accessory_remote_heard(&r, "Wand", true, true, C, 0);
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "Novation", false, false, B, 0));
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    TEST_ASSERT_EQUAL_STRING("Wand", r.found[0].name);
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "Wander", false, false, C, 0));
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
    // Also in a full list, and not once the search is over.
    for (int i = 0; i < ACCESSORY_FOUND_MAX; i++) {
        const uint8_t more[6] = { 1, 2, 3, 4, 5, (uint8_t)i };
        TEST_ASSERT_TRUE(accessory_remote_heard(&r, "More", true, true, more, 0));
    }
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "Nova", false, true, B, 0));
    TEST_ASSERT_TRUE(accessory_remote_heard(&r, "More 2", false, true, C, 0)); // C is one of them
    accessory_remote_end_search(&r, ACCESSORY_DONE, 0);
    TEST_ASSERT_FALSE(accessory_remote_heard(&r, "More 1", false, true, (const uint8_t[]){ 1, 2, 3, 4, 5, 1 }, 0));
    TEST_ASSERT_EQUAL_STRING("More", r.found[1].name);
}

void test_accessory_remote_a_search_from_start_to_end(void) {
    accessory_device_t d = { .bluetooth_running = true };
    accessory_remote_t r = { 0 };
    TEST_ASSERT_FALSE(accessory_remote_add(&r, "Early", A, 0)); // no search, and no list
    accessory_remote_ask_search(&r, room[0], 1000);
    TEST_ASSERT_FALSE(accessory_remote_add(&r, "Late from the one before", A, 0));
    // A second client: the search goes on, with its list and its time.
    TEST_ASSERT_EQUAL_PTR(room[1], accessory_remote_ask_search(&r, room[1], 1500));
    TEST_ASSERT_EQUAL_PTR(room[0], r.found);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_IT, accessory_remote_take_search(&r, 2000));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_NOTHING, accessory_remote_take_search(&r, 2000));
    TEST_ASSERT_TRUE(accessory_remote_add(&r, "Toy", A, 0));
    TEST_ASSERT_EQUAL_PTR(room[1], accessory_remote_ask_search(&r, room[1], 20000));
    TEST_ASSERT_EQUAL_UINT8(1, r.count);

    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_search_over(&r, &d, 2000 + ACCESSORY_SEARCH_MS - 1));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_DONE, accessory_remote_search_over(&r, &d, 2000 + ACCESSORY_SEARCH_MS));
    d.locked = true; // it only listens
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_search_over(&r, &d, 3000));
    d.session = true;
    TEST_ASSERT_EQUAL_INT(ACCESSORY_SESSION_ACTIVE, accessory_remote_search_over(&r, &d, 3000));
    d.bluetooth_running = false;
    TEST_ASSERT_EQUAL_INT(ACCESSORY_BLUETOOTH_OFF, accessory_remote_search_over(&r, &d, 3000));
    d.updating = true;
    TEST_ASSERT_EQUAL_INT(ACCESSORY_UPDATING, accessory_remote_search_over(&r, &d, 3000));

    accessory_remote_end_search(&r, ACCESSORY_STOPPED, 4000);
    accessory_remote_end_search(&r, ACCESSORY_DONE, 5000); // it has ended already: the first counts
    TEST_ASSERT_EQUAL_INT(ACCESSORY_STOPPED, r.search_end);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_search_over(&r, &d, 900000));
    TEST_ASSERT_FALSE(accessory_remote_add(&r, "Late", B, 0));
    TEST_ASSERT_EQUAL_UINT8(1, r.count); // what was found stays

    // A new one begins empty and gives the old list back.
    TEST_ASSERT_EQUAL_PTR(room[0], accessory_remote_ask_search(&r, room[1], 6000));
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, r.search_end);
    // Stopped before the main task took it: never begun.
    accessory_remote_end_search(&r, ACCESSORY_STOPPED, 6000);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_NOTHING, accessory_remote_take_search(&r, 6001));
}

void test_accessory_remote_asked_too_long_ago(void) {
    // Over the wrap of the 32-bit time.
    const uint32_t asked = UINT32_MAX - 1000;
    accessory_remote_t r = searching(false, asked);
    accessory_remote_add(&r, "Toy", A, 0);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_ask_connect(&r, "c0:11:22:33:44:5e", asked));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_BUSY, accessory_remote_ask_connect(&r, "c0:11:22:33:44:5e", asked));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_LATE, accessory_remote_take_connect(&r, asked + ACCESSORY_TAKE_MS + 1));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_IDLE, r.connect);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_BUSY, r.result);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, accessory_remote_ask_connect(&r, "c0:11:22:33:44:5e", asked));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NONE, r.result);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_IT, accessory_remote_take_connect(&r, asked + ACCESSORY_TAKE_MS));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_NOTHING, accessory_remote_take_connect(&r, asked));
    accessory_remote_end_connect(&r, ACCESSORY_CONNECTED);
    accessory_remote_end_connect(&r, ACCESSORY_FAILED);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_CONNECTED, r.result);

    accessory_remote_t s = { 0 };
    accessory_remote_ask_search(&s, room[1], asked);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_TAKE_LATE, accessory_remote_take_search(&s, asked + ACCESSORY_TAKE_MS + 1));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_BUSY, s.search_end);
}

void test_accessory_remote_the_list_is_forgotten(void) {
    accessory_remote_t r = searching(false, 0);
    accessory_remote_add(&r, "Toy", A, 0);
    TEST_ASSERT_NULL(accessory_remote_forget(&r, true, 10000000)); // a search writes into it
    accessory_remote_end_search(&r, ACCESSORY_DONE, 30000);
    TEST_ASSERT_NULL(accessory_remote_forget(&r, false, 30000 + ACCESSORY_KEEP_MS - 1));
    TEST_ASSERT_EQUAL_PTR(room[0], accessory_remote_forget(&r, false, 30000 + ACCESSORY_KEEP_MS));
    TEST_ASSERT_NULL(accessory_remote_forget(&r, true, 0)); // once
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
    TEST_ASSERT_EQUAL_INT(ACCESSORY_NOT_FOUND, accessory_remote_ask_connect(&r, "c0:11:22:33:44:5e", 0));
    TEST_ASSERT_EQUAL_INT(ACCESSORY_DONE, r.search_end);
}

// A toy gets speed 0 before it is disconnected (plugin_driver.c): when its link may end.
void test_toy_leave(void) {
    TEST_ASSERT_FALSE(toy_leave_due(0, 0, false)); // its plugin may not have written the 0 yet
    TEST_ASSERT_FALSE(toy_leave_due(599, 50, false));
    TEST_ASSERT_FALSE(toy_leave_due(700, 2, false));
    TEST_ASSERT_FALSE(toy_leave_due(999, 50, true));
    TEST_ASSERT_TRUE(toy_leave_due(600, 3, false));
    TEST_ASSERT_TRUE(toy_leave_due(1000, 0, true)); // out of reach

    // No speed any more, but every stop's 0.
    TEST_ASSERT_TRUE(toy_leave_drops(true, 1));
    TEST_ASSERT_TRUE(toy_leave_drops(true, 255));
    TEST_ASSERT_FALSE(toy_leave_drops(true, 0));
    TEST_ASSERT_FALSE(toy_leave_drops(false, 255));
}
