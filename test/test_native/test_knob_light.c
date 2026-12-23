/** The knob light wrapper (src/ui/knob_light.c), and that nothing in src/ goes around it. */

#define KNOB_LIGHT_NATIVE_TEST
#include "../../src/ui/knob_light.c"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unity.h>

static uint8_t hal_rgb[3];
static int hal_rgb_calls;
static uint8_t hal_bright;

void eom_hal_set_encoder_rgb(uint8_t r, uint8_t g, uint8_t b) {
    hal_rgb[0] = r, hal_rgb[1] = g, hal_rgb[2] = b;
    hal_rgb_calls++;
}

void eom_hal_set_encoder_brightness(uint8_t level) {
    hal_bright = level;
}

void test_knob_light_set_stores_and_forwards(void) {
    char text[8];
    knob_light_set_brightness(128);
    TEST_ASSERT_EQUAL(128, hal_bright);
    hal_rgb_calls = 0;
    knob_light_set(0x12, 0xAB, 0x00);
    TEST_ASSERT_EQUAL(1, hal_rgb_calls);
    TEST_ASSERT_EQUAL_HEX8(0x12, hal_rgb[0]);
    TEST_ASSERT_EQUAL_HEX8(0xAB, hal_rgb[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00, hal_rgb[2]);
    TEST_ASSERT_EQUAL_HEX32(0x12AB00, knob_light_get());
    knob_light_format(knob_light_get(), text);
    TEST_ASSERT_EQUAL_STRING("#12ab00", text);
    knob_light_format(0xFFFFFF, text);
    TEST_ASSERT_EQUAL_STRING("#ffffff", text);
    knob_light_format(0, text);
    TEST_ASSERT_EQUAL_STRING("#000000", text);
    // Brightness 0: the light is off whatever its colour; the colour comes back with it.
    knob_light_set_brightness(0);
    TEST_ASSERT_EQUAL_HEX32(0, knob_light_get());
    knob_light_set(0, 0, 255);
    TEST_ASSERT_EQUAL_HEX32(0, knob_light_get());
    knob_light_set_brightness(1);
    TEST_ASSERT_EQUAL_HEX32(0x0000FF, knob_light_get());
}

void test_knob_light_report_rate(void) {
    knob_light_report_t r = { 0 };
    TEST_ASSERT_TRUE(knob_light_report_due(&r, 0xFF0000, 1000));  // the first
    TEST_ASSERT_FALSE(knob_light_report_due(&r, 0xFF0000, 5000)); // unchanged
    TEST_ASSERT_FALSE(knob_light_report_due(&r, 0xFE0100, 1100)); // changed, too soon
    TEST_ASSERT_FALSE(knob_light_report_due(&r, 0xFD0200, 1199));
    TEST_ASSERT_TRUE(knob_light_report_due(&r, 0xFD0200, 1200)); // the latest, once due
    TEST_ASSERT_EQUAL_HEX32(0xFD0200, r.sent);
    // Back to the colour sent before a change that was never reported: nothing to send.
    TEST_ASSERT_FALSE(knob_light_report_due(&r, 0xFD0200, 9000));
    // Across the clock's wrap.
    knob_light_report_t w = { .sent_any = true, .sent = 1, .sent_ms = 0xFFFFFFF0u };
    TEST_ASSERT_FALSE(knob_light_report_due(&w, 2, 0x00000010u)); // 32 ms later
    TEST_ASSERT_TRUE(knob_light_report_due(&w, 2, 0x000000B8u));  // 200 ms later
}

static uint32_t hal_colour(void) {
    return ((uint32_t)hal_rgb[0] << 16) | ((uint32_t)hal_rgb[1] << 8) | hal_rgb[2];
}

// The start's colours, a second each; a colour set meanwhile is there afterwards.
void test_knob_light_show_runs_through(void) {
    knob_light_set_brightness(128);
    const uint32_t t = 0xFFFFFE00u; // across the clock's wrap
    knob_light_show_start(t);
    TEST_ASSERT_EQUAL_HEX32(0xFF0000, hal_colour());
    knob_light_set(1, 2, 3); // the start sets the mode's colour
    TEST_ASSERT_EQUAL_HEX32(0xFF0000, hal_colour());
    knob_light_show_yield();
    knob_light_show_tick(t + 999);
    TEST_ASSERT_EQUAL_HEX32(0xFF0000, hal_colour());
    knob_light_show_tick(t + 1000);
    TEST_ASSERT_EQUAL_HEX32(0x00FF00, hal_colour());
    TEST_ASSERT_EQUAL_HEX32(0x00FF00, knob_light_get());
    knob_light_show_tick(t + 2000);
    TEST_ASSERT_EQUAL_HEX32(0x0000FF, hal_colour());
    hal_rgb_calls = 0;
    knob_light_show_tick(t + 2999);
    TEST_ASSERT_EQUAL(0, hal_rgb_calls); // written on a change only
    knob_light_show_tick(t + 3000);
    TEST_ASSERT_EQUAL_HEX32(0x010203, hal_colour());
    TEST_ASSERT_EQUAL_HEX32(0x010203, knob_light_get());
    hal_rgb_calls = 0;
    knob_light_show_tick(t + 60000);
    TEST_ASSERT_EQUAL(0, hal_rgb_calls);
}

// With the main screen there, a colour that is set (AUTO, a mark, a plugin) ends the show for good.
void test_knob_light_show_yields(void) {
    knob_light_set_brightness(128);
    knob_light_show_start(0);
    knob_light_set(0, 0, 255);
    knob_light_show_yield();
    knob_light_show_tick(1200);
    TEST_ASSERT_EQUAL_HEX32(0x00FF00, hal_colour());
    knob_light_set(200, 55, 0);
    TEST_ASSERT_EQUAL_HEX32(0xC83700, hal_colour());
    TEST_ASSERT_EQUAL_HEX32(0xC83700, knob_light_get());
    knob_light_show_tick(2100);
    TEST_ASSERT_EQUAL_HEX32(0xC83700, hal_colour());
}

// ---- nothing in src/ sets the light around the wrapper ----

static char root[512];
static int offenders;

static void scan_file(const char* path) {
    FILE* f = fopen(path, "r");
    if (f == NULL) return;
    char line[1024];
    int n = 0;
    while (fgets(line, sizeof(line), f)) {
        n++;
        if (strstr(line, "eom_hal_set_encoder_rgb") || strstr(line, "eom_hal_set_encoder_brightness") ||
            strstr(line, "eom_hal_set_encoder_color") || strstr(line, "eom_hal_set_rgb_led")) {
            printf("direct knob light call: %s:%d\n", path, n);
            offenders++;
        }
    }
    fclose(f);
}

static void scan_dir(const char* dir, int* files) {
    DIR* d = opendir(dir);
    if (d == NULL) return;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            scan_dir(path, files);
            continue;
        }
        size_t len = strlen(e->d_name);
        bool source = len > 2 && (strcmp(e->d_name + len - 2, ".c") == 0 || strcmp(e->d_name + len - 2, ".h") == 0 ||
                                  (len > 4 && strcmp(e->d_name + len - 4, ".cpp") == 0));
        if (!source || strcmp(path + strlen(path) - strlen("src/ui/knob_light.c"), "src/ui/knob_light.c") == 0) continue;
        (*files)++;
        scan_file(path);
    }
    closedir(d);
}

void test_knob_light_no_direct_hal_calls(void) {
    // The tree's root from this file's path (test/test_native/test_knob_light.c).
    const char* me = __FILE__;
    const char* tail = strstr(me, "test/test_native/test_knob_light.c");
    TEST_ASSERT_NOT_NULL(tail);
    snprintf(root, sizeof(root), "%.*ssrc", (int)(tail - me), me);
    if (root[0] == 's') snprintf(root, sizeof(root), "./src");
    int files = 0;
    offenders = 0;
    scan_dir(root, &files);
    TEST_ASSERT_GREATER_THAN_MESSAGE(100, files, root); // it did look at the tree
    TEST_ASSERT_EQUAL_MESSAGE(0, offenders, "eom_hal LED call outside src/ui/knob_light.c");
}
