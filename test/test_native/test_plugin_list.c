/**
 * The published plugins as the device reads them (src/util/plugin_list.c): the list from the network,
 * whole, in pieces, damaged and hostile; versions; permissions.
 */
#include "../../src/util/plugin_list.c"

#include <stdlib.h>
#include <unity.h>

#define HEAD "eom-plugins 1\n"
#define TOY "toy\t1.2.0\t2.1.0-rc.4\t967\td2387a69\t\t[\"ble:write\"]\n"
#define LOCK "lock\t0.3.0-beta.2\t2.1.3\t49152\t00000000\ta5c25a3e\t[\"net:http\", \"ui:notify\"]\n"

static int entries;
static char seen[4000];

static void on_entry(const plugin_list_entry_t* e, void* arg) {
    TEST_ASSERT_EQUAL_PTR(seen, arg);
    entries++;
    size_t at = strlen(seen);
    snprintf(
        seen + at, sizeof(seen) - at, "%s %s %s %u %08x %s %s;", e->name, e->version, e->firmware,
        (unsigned)e->size, (unsigned)e->crc32, e->warning_id, e->permissions
    );
}

static plugin_list_t list;

static plugin_list_state_t read_n(const char* text, size_t len, size_t piece) {
    entries = 0;
    seen[0] = '\0';
    plugin_list_begin(&list, on_entry, seen);
    for (size_t at = 0; at < len; at += piece) {
        if (!plugin_list_feed(&list, text + at, len - at < piece ? len - at : piece)) break;
    }
    return list.state;
}

static plugin_list_state_t read_text(const char* text) {
    return read_n(text, strlen(text), 7);
}

void test_plugin_list_reads(void) {
    const char* text = HEAD TOY LOCK "end 2\n";
    for (size_t piece = 1; piece <= strlen(text); piece++) {
        TEST_ASSERT_EQUAL(PLUGIN_LIST_ENDED, read_n(text, strlen(text), piece));
        TEST_ASSERT_EQUAL(2, entries);
        TEST_ASSERT_EQUAL_STRING(
            "toy 1.2.0 2.1.0-rc.4 967 d2387a69  [\"ble:write\"];"
            "lock 0.3.0-beta.2 2.1.3 49152 00000000 a5c25a3e [\"net:http\", \"ui:notify\"];",
            seen
        );
    }
    TEST_ASSERT_EQUAL(PLUGIN_LIST_ENDED, read_text(HEAD "end 0\n"));
    // No permissions at all.
    TEST_ASSERT_EQUAL(PLUGIN_LIST_ENDED, read_text(HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\t\nend 1\n"));
    // Of a later format: said so, whatever else it holds.
    TEST_ASSERT_EQUAL(PLUGIN_LIST_NEWER, read_text("eom-plugins 2\nwhatever\n"));
}

void test_plugin_list_cut_short(void) {
    // At every length but the whole: not ended.
    const char* text = HEAD TOY LOCK "end 2\n";
    for (size_t len = 0; len < strlen(text); len++) {
        TEST_ASSERT_NOT_EQUAL(PLUGIN_LIST_ENDED, read_n(text, len, 64));
    }
    TEST_ASSERT_EQUAL(PLUGIN_LIST_BROKEN, read_text(HEAD TOY "end 2\n"));
    TEST_ASSERT_EQUAL(PLUGIN_LIST_BROKEN, read_text(HEAD TOY "end 1\n\n"));
    TEST_ASSERT_EQUAL(PLUGIN_LIST_BROKEN, read_text(HEAD TOY "end 1\n" TOY));
}

void test_plugin_list_broken(void) {
    static const char* const bad[] = {
        "<!DOCTYPE html>\n<title>Hotel Wi-Fi</title>\n",
        "\n",
        "eom-plugins \n",
        "eom-plugins 1x\n",
        "eom-plugins 1\r\n",
        "{\"format\":1}\n",
        HEAD "\n",
        HEAD "end\n",
        HEAD "end -1\n",
        HEAD "end 00000000000\n",
        // Fields: one missing, one too many.
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\tx\n",
        // Names that are none, or lead elsewhere.
        HEAD "\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n",
        HEAD "../evil\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n",
        HEAD "a/b\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n",
        HEAD "abcdefghijklmnopqrstuvwxyz1234567\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n",
        // Versions.
        HEAD "toy\t1.2\t2.1.0\t967\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\tlatest\t967\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\t\t967\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0-123456789012345678901\t2.1.0\t967\td2387a69\t\t[]\n",
        // Sizes and checksums.
        HEAD "toy\t1.2.0\t2.1.0\t0\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t49153\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t4294967297\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t-1\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t 967\td2387a69\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a6\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\tD2387A69\t\t[]\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\tx\t[]\n",
        // Permissions that cannot be read.
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\tnet:http\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\t[\"net:http\"\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\t[\"net\\u003ahttp\"]\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\t[[\"net:http\"]]\n",
        HEAD "toy\t1.2.0\t2.1.0\t967\td2387a69\t\t[\"a\",]\n",
        // Bytes that are no plain text.
        HEAD "toy\x01\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n",
        HEAD "t\xC3\xB6y\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_EQUAL_MESSAGE(PLUGIN_LIST_BROKEN, read_text(bad[i]), bad[i]);
        TEST_ASSERT_EQUAL_MESSAGE(0, entries, bad[i]);
    }
    // A NUL in it.
    static const char nul[] = HEAD "toy\0\t1.2.0\t2.1.0\t967\td2387a69\t\t[]\n";
    TEST_ASSERT_EQUAL(PLUGIN_LIST_BROKEN, read_n(nul, sizeof(nul) - 1, 5));
}

void test_plugin_list_limits(void) {
    // A line that never ends.
    static char big[70000];
    memset(big, 'a', sizeof(big));
    memcpy(big, HEAD, strlen(HEAD));
    TEST_ASSERT_EQUAL(PLUGIN_LIST_BROKEN, read_n(big, sizeof(big), 2048));
    TEST_ASSERT_TRUE(list.len <= PLUGIN_LIST_LINE_MAX);
    // As many plugins as it takes, and one more.
    for (int more = 0; more < 2; more++) {
        strcpy(big, HEAD);
        size_t at = strlen(big);
        for (int i = 0; i < PLUGIN_LIST_PLUGINS_MAX + more; i++) {
            at += sprintf(big + at, "p%d\t1.0.0\t2.0.0\t1\t00000000\t\t[]\n", i);
        }
        sprintf(big + at, "end %d\n", PLUGIN_LIST_PLUGINS_MAX + more);
        seen[0] = '\0';
        TEST_ASSERT_EQUAL(more ? PLUGIN_LIST_BROKEN : PLUGIN_LIST_ENDED, read_n(big, strlen(big), 900));
    }
}

void test_plugin_list_random_damage(void) {
    // A byte changed, dropped or doubled anywhere: never taken as something it did not say. (A
    // changed digit can still be a digit: what is read then has the form of an entry.)
    const char* text = HEAD TOY LOCK "end 2\n";
    char copy[400];
    unsigned rng = 12345;
    for (int round = 0; round < 20000; round++) {
        rng = rng * 1103515245u + 12345u;
        size_t at = (rng >> 8) % strlen(text);
        int how = (int)((rng >> 4) % 3);
        strcpy(copy, text);
        if (how == 0) copy[at] = (char)(rng >> 16);
        if (how == 1) memmove(copy + at, copy + at + 1, strlen(copy + at));
        if (how == 2) memmove(copy + at + 1, copy + at, strlen(copy + at) + 1);
        plugin_list_state_t state = read_text(copy);
        TEST_ASSERT_TRUE(entries <= 2);
        if (state == PLUGIN_LIST_ENDED) TEST_ASSERT_EQUAL(2, entries);
    }
}

void test_plugin_version_order(void) {
    static const char* const order[] = {
        "0.9.0",  "0.10.0",       "1.0.0-1",      "1.0.0-2",     "1.0.0-10",  "1.0.0-alpha",
        "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta.2", "1.0.0-beta.10", "1.0.0-rc.1", "1.0.0",
        "1.0.1-dev.3", "1.0.1",   "1.2.0",        "1.10.0",      "2.0.0",     "99999999999.0.0",
    };
    int n = sizeof(order) / sizeof(order[0]);
    for (int i = 0; i < n; i++) {
        TEST_ASSERT_TRUE_MESSAGE(plugin_version_valid(order[i]), order[i]);
        for (int j = 0; j < n; j++) {
            int got = plugin_version_compare(order[i], order[j]);
            TEST_ASSERT_EQUAL_MESSAGE((i > j) - (i < j), (got > 0) - (got < 0), order[i]);
        }
    }
    // The firmware's own version may say which build it is.
    TEST_ASSERT_EQUAL(0, plugin_version_compare("2.1.3+ab12cd34.branch", "2.1.3"));
    TEST_ASSERT_TRUE(plugin_version_compare("2.1.3-rc.1+ab12cd34", "2.1.3") < 0);
    TEST_ASSERT_EQUAL(0, plugin_version_compare("01.0.0", "1.0.0"));
    static const char* const none[] = {
        "", "1", "1.2", "1.2.3.4", "v1.2.3", "1.2.3-", "1.2.3-a..b", "1.2.3-a.", "1.2.3 ", "1.2.x",
        ".1.2", "1..2", "1.2.3-a_b", "1.2.3+x", "latest", "1.2.3-12345678901234567890",
    };
    for (size_t i = 0; i < sizeof(none) / sizeof(none[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(plugin_version_valid(none[i]), none[i]);
        // Compared all the same (the firmware's own version is not checked): it ends.
        plugin_version_compare(none[i], "1.2.3-rc.1");
        plugin_version_compare("1.2.3-rc.1", none[i]);
    }
}

void test_plugin_firmware_fits(void) {
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OK, plugin_firmware_fits("2.1.3", "2.1.3"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OK, plugin_firmware_fits("2.1.0-rc.4", "2.1.3+ab.HEAD"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OK, plugin_firmware_fits("2.1.3", "2.1.4-dev.1"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_EARLY, plugin_firmware_fits("2.1.3", "2.1.3-rc.2"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_EARLY, plugin_firmware_fits("2.1.3", "2.1.3-dev.7+ab12cd34"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OLD, plugin_firmware_fits("2.1.4", "2.1.3"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OLD, plugin_firmware_fits("2.1.4", "2.1.3+ab12cd34.feature"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OLD, plugin_firmware_fits("2.1.3-rc.10", "2.1.3-rc.9"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OLD, plugin_firmware_fits("2.1.30", "2.1.3-rc.9"));
    TEST_ASSERT_EQUAL(PLUGIN_FIRMWARE_OLD, plugin_firmware_fits("2.1.3", "0.0.0"));
}

static bool has(const void* arg, const char* permission) {
    // `arg` is the installed plugin's list, one permission a comma.
    char want[60];
    snprintf(want, sizeof(want), ",%s,", permission);
    return strstr((const char*)arg, want) != NULL;
}

void test_plugin_permissions_new(void) {
    const char* had = ",ble:write,ui:notify,";
    char out[12];
    TEST_ASSERT_FALSE(plugin_permissions_new("", has, had, out, sizeof(out)));
    TEST_ASSERT_FALSE(plugin_permissions_new("[]", has, had, out, sizeof(out)));
    TEST_ASSERT_FALSE(plugin_permissions_new("[ \"ui:notify\" , \"ble:write\" ]", has, had, out, sizeof(out)));
    TEST_ASSERT_TRUE(plugin_permissions_new("[\"ui:notify\",\"net:http\",\"x\"]", has, had, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("net:http", out);
    // A long one is shown shortened, and one too long to hold is new.
    TEST_ASSERT_TRUE(plugin_permissions_new("[\"arousal:write\"]", has, had, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("arousal:wri", out);
    static const char* const unread[] = {
        "[", "]", "?", "[\"ble:write\"", "[\"ble:write\",]", "[\"ble:write\"]x", "[1]", "{}", "[\"ble:write]",
        "[\"ble\\u003awrite\"]", "\"ble:write\"", "[\"0123456789012345678901234567890123456789012345678\"]",
    };
    for (size_t i = 0; i < sizeof(unread) / sizeof(unread[0]); i++) {
        TEST_ASSERT_TRUE_MESSAGE(plugin_permissions_new(unread[i], has, had, out, sizeof(out)), unread[i]);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("?", out, unread[i]);
    }
}
