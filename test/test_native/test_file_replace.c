/**
 * Replacing a small file so that a cut at any moment leaves the old or the new content
 * (src/util/file_replace.c), on the computer's own disk. The states a power cut leaves are made by
 * hand and read back the way the plugin loader reads them.
 */
#include "../../src/util/file_replace.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unity.h>

static char dir[256], path[300], tmp[310];

static void remove_dir(void) {
    unlink(tmp);
    unlink(path);
    char sub[290];
    snprintf(sub, sizeof(sub), "%s/plugincfg", dir);
    rmdir(sub);
    rmdir(dir);
}

static void setup_dir(void) {
    const char* base = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    snprintf(dir, sizeof(dir), "%s/eom-file-replace-%d", base, (int)getpid());
    snprintf(path, sizeof(path), "%s/plugincfg/a.json", dir);
    snprintf(tmp, sizeof(tmp), "%s" FILE_REPLACE_TMP, path);
    remove_dir();
    mkdir(dir, 0755);
}

static void put(const char* p, const char* text) {
    FILE* f = fopen(p, "w");
    TEST_ASSERT_NOT_NULL(f);
    fputs(text, f);
    fclose(f);
}

static const char* read_back(void) {
    static char buf[64];
    FILE* f = file_replace_open_read(path);
    if (f == NULL) return NULL;
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static bool exists(const char* p) {
    struct stat st;
    return stat(p, &st) == 0;
}

void test_file_replace_writes_and_replaces(void) {
    setup_dir();
    // First save: the plugincfg folder is made.
    TEST_ASSERT_EQUAL(FILE_REPLACE_OK, file_replace_text(path, "{\"a\":1}", 7));
    TEST_ASSERT_EQUAL_STRING("{\"a\":1}", read_back());
    TEST_ASSERT_FALSE(exists(tmp));
    TEST_ASSERT_EQUAL(FILE_REPLACE_OK, file_replace_text(path, "{\"a\":22}", 8));
    TEST_ASSERT_EQUAL_STRING("{\"a\":22}", read_back());
    TEST_ASSERT_FALSE(exists(tmp));
}

void test_file_replace_cut_states_read_old_or_new(void) {
    setup_dir();
    TEST_ASSERT_EQUAL(FILE_REPLACE_OK, file_replace_text(path, "old", 3));
    // Cut while path.tmp was written: path is read, the partial copy is not.
    put(tmp, "ne");
    TEST_ASSERT_EQUAL_STRING("old", read_back());
    // The next save writes over the partial copy.
    TEST_ASSERT_EQUAL(FILE_REPLACE_OK, file_replace_text(path, "new", 3));
    TEST_ASSERT_EQUAL_STRING("new", read_back());
    // Cut between the remove and the rename: the complete copy is read.
    put(tmp, "newer");
    unlink(path);
    TEST_ASSERT_EQUAL_STRING("newer", read_back());
    // And the next save puts it in place.
    TEST_ASSERT_EQUAL(FILE_REPLACE_OK, file_replace_text(path, "next", 4));
    TEST_ASSERT_EQUAL_STRING("next", read_back());
    TEST_ASSERT_FALSE(exists(tmp));
    // Neither file: nothing to read.
    unlink(path);
    TEST_ASSERT_NULL(read_back());
}

void test_file_replace_refuses_bad_arguments(void) {
    setup_dir();
    TEST_ASSERT_EQUAL(FILE_REPLACE_NO_PATH, file_replace_text(NULL, "x", 1));
    TEST_ASSERT_EQUAL(FILE_REPLACE_NO_PATH, file_replace_text("", "x", 1));
    TEST_ASSERT_EQUAL(FILE_REPLACE_NO_PATH, file_replace_text(path, NULL, 1));
    // A folder that cannot be made (its parent is missing): nothing written, nothing left.
    char deep[400];
    snprintf(deep, sizeof(deep), "%s/missing/plugincfg/a.json", dir);
    TEST_ASSERT_EQUAL(FILE_REPLACE_OPEN_FAILED, file_replace_text(deep, "x", 1));
    TEST_ASSERT_NULL(file_replace_open_read(NULL));
    TEST_ASSERT_EQUAL_STRING("rename failed", file_replace_name(FILE_REPLACE_RENAME_FAILED));
    remove_dir();
}
