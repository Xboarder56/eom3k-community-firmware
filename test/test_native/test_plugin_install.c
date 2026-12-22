/**
 * Putting a plugin's file on the card (src/system/plugin_install.c), on the computer's own disk, and
 * what a power cut leaves: the test ends the install before each of its steps on the card in turn, and
 * in the middle of each write, "starts" again (plugin_install_restore), and looks at what is there: the
 * old plugin or the new one, whole.
 */
#include <dirent.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static jmp_buf power;
static int cut_at, step; // the step the power goes at (0: never)

static void card_step(void) {
    if (++step == cut_at) longjmp(power, 1);
}
static int cut_rename(const char* from, const char* to) {
    card_step();
    // As FAT: never onto a file that is there.
    struct stat st;
    return stat(to, &st) == 0 ? -1 : rename(from, to);
}
static int cut_unlink(const char* path) {
    card_step();
    return unlink(path);
}
static int cut_mkdir(const char* path, mode_t mode) {
    card_step();
    return mkdir(path, mode);
}
static FILE* cut_fopen(const char* path, const char* mode) {
    if (mode[0] != 'r') card_step();
    return fopen(path, mode);
}
static size_t cut_fwrite(const void* data, size_t size, size_t n, FILE* f) {
    if (step + 1 == cut_at) {
        // Half of it reaches the card.
        fwrite(data, size, n / 2, f);
        fclose(f);
    }
    card_step();
    return fwrite(data, size, n, f);
}

#define rename cut_rename
#define unlink cut_unlink
#define mkdir cut_mkdir
#define fopen cut_fopen
#define fwrite cut_fwrite
#include "../../src/system/plugin_install.c"
#undef rename
#undef unlink
#undef mkdir
#undef fopen
#undef fwrite

#include <unity.h>

static char card[200], folder[230], sub[260];

static void path_of(char* out, const char* name) {
    sprintf(out, "%s/%s", card, name);
}

// Removes what the tests make: one card with a few plugins, two levels deep.
static void wipe(const char* path) {
    DIR* d = opendir(path);
    if (d == NULL) {
        unlink(path);
        return;
    }
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        char inner[600];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(inner, sizeof(inner), "%s/%s", path, e->d_name);
        wipe(inner);
    }
    closedir(d);
    rmdir(path);
}

static void new_card(void) {
    const char* base = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    snprintf(card, sizeof(card), "%s/eom-plugin-install-%d", base, (int)getpid());
    wipe(card);
    mkdir(card, 0755);
    snprintf(folder, sizeof(folder), "%s/plugins", card);
    snprintf(sub, sizeof(sub), "%s/foo", folder);
}

static void put(const char* name, const char* text) {
    char path[300];
    path_of(path, name);
    FILE* f = fopen(path, "wb");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, path);
    fputs(text, f);
    fclose(f);
}

static const char* get(const char* name) {
    static char text[8000];
    char path[300];
    path_of(path, name);
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    text[n] = '\0';
    fclose(f);
    return text;
}

static const char OLD[] = "{\"name\":\"foo\",\"version\":\"1.0.0\"}";
static char fresh[6000]; // version 2.0.0, three parts long

static void make_fresh(void) {
    strcpy(fresh, "{\"name\":\"foo\",\"version\":\"2.0.0\",\"permissions\":[\"ui:notify\"],\"x\":\"");
    size_t at = strlen(fresh);
    memset(fresh + at, 'y', 5000);
    strcpy(fresh + at + 5000, "\"}");
}

/** As an updater does it: the whole file, whatever ends it. */
static plugin_install_err_t install_whole(const char* text, const char* loaded, uint32_t crc) {
    size_t size = strlen(text);
    plugin_install_err_t err = plugin_install_begin(card, "foo", loaded, size, true, crc);
    for (size_t at = 0; err == PLUGIN_INSTALL_OK && at < size; at += 2048) {
        size_t n = size - at < 2048 ? size - at : 2048;
        err = plugin_install_add(at, (const uint8_t*)text + at, n);
    }
    if (err == PLUGIN_INSTALL_OK) err = plugin_install_check();
    if (err == PLUGIN_INSTALL_OK && !plugin_install_place()) err = PLUGIN_INSTALL_CARD;
    plugin_install_abandon();
    plugin_install_release();
    return err;
}
static uint32_t crc_of(const char* text) {
    return transfer_crc32(0, (const uint8_t*)text, strlen(text));
}

/** The device is off, and on again: nothing of the install is left in memory. */
static void restart(void) {
    install.active = false;
    plugin_install_release();
    step = 0;
}

static bool exists(const char* name) {
    char path[300];
    struct stat st;
    path_of(path, name);
    return stat(path, &st) == 0;
}

void test_plugin_install_places(void) {
    make_fresh();
    new_card();
    step = cut_at = 0;
    // The first one: its folders are made.
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, install_whole(OLD, NULL, crc_of(OLD)));
    TEST_ASSERT_EQUAL_STRING(OLD, get("plugins/foo/plugin.json"));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, install_whole(fresh, NULL, crc_of(fresh)));
    TEST_ASSERT_EQUAL_STRING(fresh, get("plugins/foo/plugin.json"));
    TEST_ASSERT_FALSE(exists("plugins/foo/plugin.prev") || exists("plugins/foo/plugin.part"));
    // In the place it is loaded from, wherever that is.
    char flat[300];
    path_of(flat, "plugins/other.json");
    put("plugins/other.json", OLD);
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, install_whole(fresh, flat, crc_of(fresh)));
    TEST_ASSERT_EQUAL_STRING(fresh, get("plugins/other.json"));
    TEST_ASSERT_NULL(plugin_install_last());
    wipe(card);
}

void test_plugin_install_failures_keep_the_old_file(void) {
    make_fresh();
    new_card();
    step = cut_at = 0;
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, install_whole(OLD, NULL, crc_of(OLD)));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_CRC, install_whole(fresh, NULL, crc_of(fresh) ^ 1));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_CONTENT, install_whole("<html>", NULL, crc_of("<html>")));
    const char* other = "{\"name\":\"bar\",\"version\":\"2.0.0\"}";
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_NAME, install_whole(other, NULL, crc_of(other)));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_TOO_LARGE, plugin_install_begin(card, "foo", NULL, 49153, false, 0));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_NO_TARGET, plugin_install_begin(card, "foo", "/x/foo.txt", 10, false, 0));
    plugin_install_release();
    // Too few, and too many.
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, plugin_install_begin(card, "foo", NULL, 20, false, 0));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, plugin_install_add(0, (const uint8_t*)"{\"name\"", 7));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OVERFLOW, plugin_install_add(7, (const uint8_t*)":\"foo\"        ", 14));
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OFFSET, plugin_install_add(8, (const uint8_t*)":", 1));
    TEST_ASSERT_NOT_NULL(plugin_install_current());
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_INCOMPLETE, plugin_install_check());
    TEST_ASSERT_NULL(plugin_install_current());
    plugin_install_release();
    TEST_ASSERT_EQUAL_STRING(OLD, get("plugins/foo/plugin.json"));
    TEST_ASSERT_FALSE(exists("plugins/foo/plugin.prev") || exists("plugins/foo/plugin.part"));

    // What the card gives back is not what was written: not placed.
    size_t size = strlen(fresh);
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, plugin_install_begin(card, "foo", NULL, size, true, crc_of(fresh)));
    for (size_t at = 0; at < size; at += 2000) {
        TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, plugin_install_add(at, (const uint8_t*)fresh + at, size - at < 2000 ? size - at : 2000));
    }
    TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, plugin_install_check());
    fresh[900] ^= 1;
    put("plugins/foo/plugin.part", fresh);
    TEST_ASSERT_FALSE(plugin_install_place());
    plugin_install_release();
    TEST_ASSERT_EQUAL_STRING(OLD, get("plugins/foo/plugin.json"));
    wipe(card);
}

/**
 * The power goes at every step in turn. `file`: where the plugin is, `loaded`: does the device know
 * (else it installs it new). Then the start, with the power going once more at each of its steps.
 */
static void power_cuts(const char* file, bool old_there, bool off_there) {
    char loaded[300], prev[300], off[300];
    path_of(loaded, file);
    strcpy(prev, file);
    strcpy(prev + strlen(prev) - 5, ".prev");
    strcpy(off, file);
    strcpy(off + strlen(off) - 5, ".off");
    make_fresh();
    int olds = 0, news = 0, cuts = 0;

    for (int first = 1;; first++) {
        volatile bool finished = false;
        for (volatile int second = 0; second < 12; second++) {
            new_card();
            mkdir(folder, 0755);
            mkdir(sub, 0755);
            put("plugins/bystander.json", "{}");
            if (old_there) put(file, OLD);
            if (off_there) put(off, "{\"name\":\"foo\",\"version\":\"0.1.0\"}");
            step = 0;
            cut_at = first;
            if (setjmp(power) == 0) {
                TEST_ASSERT_EQUAL(PLUGIN_INSTALL_OK, install_whole(fresh, old_there ? loaded : NULL, crc_of(fresh)));
                finished = true;
            }
            cuts += !finished;
            // On again; and off again in the middle of putting things right.
            restart();
            cut_at = second;
            if (setjmp(power) == 0) plugin_install_restore(folder);
            restart();
            cut_at = 0;
            plugin_install_restore(folder);

            const char* text = get(file);
            char what[80];
            snprintf(what, sizeof(what), "%s, cut at %d, then %d", file, first, second);
            if (old_there) TEST_ASSERT_NOT_NULL_MESSAGE(text, what);
            if (text != NULL) {
                bool is_old = !strcmp(text, OLD), is_new = !strcmp(text, fresh);
                TEST_ASSERT_TRUE_MESSAGE(is_new || (old_there && is_old), what);
                olds += is_old;
                news += is_new;
            }
            if (finished) TEST_ASSERT_EQUAL_STRING_MESSAGE(fresh, text, what);
            TEST_ASSERT_EQUAL_STRING("{}", get("plugins/bystander.json"));
            // The next install works, whatever was left.
            step = 0;
            TEST_ASSERT_EQUAL_MESSAGE(PLUGIN_INSTALL_OK, install_whole(fresh, text != NULL ? loaded : NULL, crc_of(fresh)), what);
            TEST_ASSERT_EQUAL_STRING_MESSAGE(fresh, get(file), what);
        }
        if (finished) break;
        TEST_ASSERT_TRUE(first < 60);
    }
    TEST_ASSERT_TRUE(cuts > 60 && news > 0 && (!old_there || olds > 0));
    wipe(card);
}

void test_plugin_install_power_cut_in_a_folder(void) {
    power_cuts("plugins/foo/plugin.json", true, false);
}
void test_plugin_install_power_cut_flat_file(void) {
    power_cuts("plugins/foo.json", true, false);
}
void test_plugin_install_power_cut_new_plugin(void) {
    power_cuts("plugins/foo/plugin.json", false, false);
}
void test_plugin_install_power_cut_beside_an_old_removal(void) {
    // A plugin.off from a removal before the plugin was installed again.
    power_cuts("plugins/foo/plugin.json", true, true);
}

void test_plugin_install_restore_leaves_the_rest(void) {
    new_card();
    mkdir(folder, 0755);
    mkdir(sub, 0755);
    step = cut_at = 0;
    // Removed plugins stay removed; a plugin that is there keeps its file.
    put("plugins/foo/plugin.prev", OLD);
    put("plugins/foo/plugin.off", OLD);
    put("plugins/gone.prev", OLD);
    put("plugins/gone.off", OLD);
    put("plugins/here.json", "{}");
    put("plugins/here.prev", OLD);
    // Several cut short: all come back.
    char name[60];
    for (int i = 0; i < 5; i++) {
        snprintf(name, sizeof(name), "plugins/flat%d.prev", i);
        put(name, OLD);
    }
    plugin_install_restore(folder);
    TEST_ASSERT_FALSE(exists("plugins/foo/plugin.json"));
    TEST_ASSERT_FALSE(exists("plugins/gone.json"));
    TEST_ASSERT_EQUAL_STRING("{}", get("plugins/here.json"));
    for (int i = 0; i < 5; i++) {
        snprintf(name, sizeof(name), "plugins/flat%d.json", i);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(OLD, get(name), name);
    }
    // No plugins folder at all.
    wipe(card);
    plugin_install_restore(folder);
}
