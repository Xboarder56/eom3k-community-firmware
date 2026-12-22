/** Looking for a text in a file without reading it whole (src/util/file_search.c). */
#include "../../src/util/file_search.c"

#include <stdlib.h>
#include <unistd.h>
#include <unity.h>

void test_file_contains(void) {
    char path[256];
    const char* base = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    snprintf(path, sizeof(path), "%s/eom_file_search_XXXXXX", base);
    int fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);

    const char* text = "\"language\"";
    // The text at every place around the ends of the pieces it is read in, and at both ends.
    for (int before = 0; before <= 800; before++) {
        FILE* f = fopen(path, "w");
        for (int i = 0; i < before; i++) fputc(i % 7 ? 'x' : '"', f);
        fputs(text, f);
        for (int i = 0; i < before % 3; i++) fputc('y', f);
        fclose(f);
        TEST_ASSERT_TRUE_MESSAGE(file_contains(path, text), "not found");

        // One letter missing.
        f = fopen(path, "w");
        for (int i = 0; i < before; i++) fputc(i % 7 ? 'x' : '"', f);
        fputs("\"languag\"e", f);
        fclose(f);
        TEST_ASSERT_FALSE_MESSAGE(file_contains(path, text), "found where there is none");
    }

    FILE* f = fopen(path, "w"); // empty
    fclose(f);
    TEST_ASSERT_FALSE(file_contains(path, text));
    unlink(path);
    TEST_ASSERT_FALSE(file_contains(path, text)); // no file
}
