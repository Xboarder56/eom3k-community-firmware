/**
 * Formats card images with the firmware's own code (src/system/card_format_fat.c) and ESP-IDF's FatFs, and
 * looks at the result as the device does at its next start. See run.sh.
 *
 *   test DIR      images go to DIR (sparse files)
 */
#include "diskio_impl.h"
#include "ff.h"
#include "system/card_format_fat.h"
#include "util/card_format.h"
#include <assert.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SETTINGS "/config.json"
#define OLD_SETTINGS "{\"old\": true}"
static char settings[5000];
static uint8_t work[32768];
static int problems;
#define CHECK(c, ...)                                                                                        \
    do {                                                                                                     \
        if (!(c)) {                                                                                          \
            problems++;                                                                                      \
            printf("PROBLEM line %d: ", __LINE__);                                                           \
            printf(__VA_ARGS__);                                                                             \
            printf("\n");                                                                                    \
        }                                                                                                    \
    } while (0)

/* ---- a card: a sparse file, or for the power cuts a file and a number of writes that still work ---- */

typedef enum { ERASE_NONE, ERASE_TO_0, ERASE_TO_1, ERASE_REFUSED, ERASE_LIES, ERASE_HALF, ERASE_WAYS } erase_t;
static const char* const erase_names[] = { "no erase", "erases to 0", "erases to 1", "refuses", "says yes, does nothing", "leaves the last quarter" };

typedef struct {
    int fd;
    erase_t erase;
    uint32_t sectors;
    long left;       // writes until the power goes, or the card refuses; -1: never
    bool lies;       // says yes to every write and keeps nothing
    long lie_at;     // says yes to this one write (counted from 1) and keeps the old data; 0: none
    uint32_t real;   // a false size: this many sectors are there; 0: all
    bool folds;      // and behind them it starts again from the beginning; else it drops what is written
    long writes;
    uint64_t written;
    uint8_t percent;
} card_t;

static bool card_read(void* ctx, uint8_t* data, uint32_t sector, uint32_t count) {
    card_t* c = ctx;
    if ((uint64_t)sector + count > c->sectors) return false; // junk that is taken for a partition table
    if (c->real != 0 && c->folds) {
        for (uint32_t i = 0; i < count; i++)
            if (pread(c->fd, data + i * 512, 512, (off_t)((sector + i) % c->real) * 512) != 512) return false;
        return true;
    }
    return pread(c->fd, data, (size_t)count * 512, (off_t)sector * 512) == (ssize_t)count * 512;
}

static bool card_write(void* ctx, const uint8_t* data, uint32_t sector, uint32_t count) {
    card_t* c = ctx;
    assert((uint64_t)sector + count <= c->sectors);
    if (c->left == 0) return false;
    if (c->left > 0) c->left--;
    c->writes++;
    c->written += count;
    if (c->lies || c->writes == c->lie_at) return true;
    if (c->real != 0) {
        for (uint32_t i = 0; i < count; i++) {
            if (sector + i >= c->real && !c->folds) continue;
            if (pwrite(c->fd, data + i * 512, 512, (off_t)((sector + i) % c->real) * 512) != 512) return false;
        }
        return true;
    }
    return pwrite(c->fd, data, (size_t)count * 512, (off_t)sector * 512) == (ssize_t)count * 512;
}

static bool card_erase(void* ctx, uint32_t sector, uint32_t count) {
    card_t* c = ctx;
    static uint8_t fill[1 << 20];
    assert((uint64_t)sector + count <= c->sectors && sector > 0);
    if (c->left == 0 || c->erase == ERASE_REFUSED) return false;
    if (c->left > 0) c->left--;
    c->writes++;
    if (c->erase == ERASE_LIES || c->writes == c->lie_at) return true;
    if (c->erase == ERASE_HALF) count -= count / 4;
    memset(fill, c->erase == ERASE_TO_1 ? 0xFF : 0, sizeof(fill));
    for (uint32_t at = 0, n; at < count; at += n) {
        n = count - at < sizeof(fill) / 512 ? count - at : sizeof(fill) / 512;
        if (pwrite(c->fd, fill, (size_t)n * 512, (off_t)(sector + at) * 512) != (ssize_t)n * 512) return false;
    }
    return true;
}

static void card_progress(void* ctx, uint8_t percent) {
    card_t* c = ctx;
    CHECK(percent >= c->percent && percent < 100, "progress goes from %d to %d", c->percent, percent);
    c->percent = percent;
}

static card_t card_new(const char* dir, const char* name, uint32_t sectors) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    assert(fd >= 0);
    int cut = ftruncate(fd, (off_t)sectors * 512);
    assert(cut == 0);
    return (card_t){ .fd = fd, .sectors = sectors, .left = -1 };
}

static card_format_report_t report;

static card_format_result_t format(card_t* c, size_t work_len) {
    const card_format_media_t media = {
        .read = card_read, .write = card_write, .erase = c->erase == ERASE_NONE ? NULL : card_erase,
        .progress = card_progress, .ctx = c, .sectors = c->sectors
    };
    c->percent = 0;
    return card_format_fat(&media, SETTINGS, settings, strlen(settings), work, work_len, &report);
}

/* ---- the device's next start: ESP-IDF's mount, on the drive the HAL's card has ---- */

static card_t* mounted;
static DSTATUS d_status(unsigned char n) { return 0; }
static DRESULT d_read(unsigned char n, unsigned char* p, uint32_t s, UINT k) { return card_read(mounted, p, s, k) ? RES_OK : RES_ERROR; }
static DRESULT d_write(unsigned char n, const unsigned char* p, uint32_t s, UINT k) { return card_write(mounted, p, s, k) ? RES_OK : RES_ERROR; }
static DRESULT d_ioctl(unsigned char n, unsigned char cmd, void* v) {
    if (cmd == GET_SECTOR_SIZE) *(WORD*)v = 512;
    if (cmd == GET_SECTOR_COUNT) *(DWORD*)v = mounted->sectors;
    return cmd == GET_BLOCK_SIZE ? RES_ERROR : RES_OK;
}

typedef enum { START_UNREADABLE, START_COMPLETE, START_OLD, START_OTHER } start_t;

static start_t next_start(card_t* c, FATFS* fs) {
    static const ff_diskio_impl_t disk = { d_status, d_status, d_read, d_write, d_ioctl };
    static char text[sizeof(settings)];
    mounted = c;
    ff_diskio_register(0, &disk);
    memset(fs, 0, sizeof(*fs));
    if (f_mount(fs, "0:", 1) != FR_OK) {
        f_mount(NULL, "0:", 0);
        return START_UNREADABLE;
    }
    FIL f;
    UINT n = 0;
    memset(&f, 0, sizeof(f));
    memset(text, 0, sizeof(text));
    if (f_open(&f, "0:" SETTINGS, FA_READ) != FR_OK) return START_OTHER;
    f_read(&f, text, sizeof(text) - 1, &n);
    f_close(&f);
    if (strcmp(text, OLD_SETTINGS) == 0) return START_OLD;
    return strcmp(text, settings) == 0 ? START_COMPLETE : START_OTHER;
}

static void stop(void) {
    f_mount(NULL, "0:", 0);
    ff_diskio_register(0, NULL);
}

/* ---- the tests ---- */

// What stands on a new card, or came from elsewhere: garbage where its file system begins.
static void dirty(card_t* c) {
    static uint8_t junk[64 * 512];
    for (size_t i = 0; i < sizeof(junk); i++)
        junk[i] = (uint8_t)(i * 31 + i / 512);
    for (uint32_t at = 0; at < 70000 && at + 64 <= c->sectors; at += 64)
        card_write(c, junk, at, 64);
    memcpy(junk, "\xEB\x76\x90" "EXFAT   ", 11); // an exFAT volume without a partition
    junk[510] = 0x55;
    junk[511] = 0xAA;
    card_write(c, junk, 0, 1);
    c->writes = 0;
    c->written = 0;
}

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void test_size(const char* dir, const char* name, uint32_t sectors, uint32_t cluster, erase_t erase) {
    card_t c = card_new(dir, name, sectors);
    c.erase = erase;
    dirty(&c);
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK, "%s: not formatted", name);
    long writes = c.writes;
    uint64_t written = c.written;
    int percent = c.percent;
    FATFS fs;
    CHECK(next_start(&c, &fs) == START_COMPLETE, "%s: not complete at the next start", name);
    CHECK(fs.fs_type == FS_FAT32 && fs.csize * 512u == cluster, "%s: type %d, cluster %u", name, fs.fs_type, fs.csize * 512u);
    FILINFO info;
    CHECK(f_stat("0:/plugins", &info) == FR_OK && (info.fattrib & AM_DIR), "%s: no plugins folder", name);
    CHECK(f_stat("0:/plugincfg", &info) == FR_OK && (info.fattrib & AM_DIR), "%s: no plugincfg folder", name);

    uint8_t first[512];
    card_read(&c, first, 0, 1);
    uint32_t begin = rd32(first + 446 + 8), size = rd32(first + 446 + 12);
    CHECK(first[446 + 4] == 0x0C && first[510] == 0x55 && first[511] == 0xAA, "%s: partition type %02x", name, first[446 + 4]);
    CHECK(begin + size <= sectors && (uint64_t)size * 100 > (uint64_t)sectors * 99, "%s: partition %u + %u of %u", name, begin, size, sectors);
    CHECK(fs.database % 8192 == 0, "%s: the files begin at %u", name, (unsigned)fs.database);

    // A recording: 100 bytes 50 times a second for an hour.
    static char row[100];
    memset(row, 'x', sizeof(row));
    FIL f;
    UINT n;
    memset(&f, 0, sizeof(f));
    bool ok = f_open(&f, "0:/log-20261229-120000.csv", FA_WRITE | FA_CREATE_NEW) == FR_OK;
    for (int i = 0; ok && i < 50 * 3600; i++)
        ok = f_write(&f, row, sizeof(row), &n) == FR_OK && n == sizeof(row);
    ok = f_close(&f) == FR_OK && ok;
    CHECK(ok && f_stat("0:/log-20261229-120000.csv", &info) == FR_OK && info.fsize == 18000000, "%s: no recording", name);
    FATFS* same;
    DWORD free_clusters = 0;
    CHECK(f_getfree("0:", &free_clusters, &same) == FR_OK, "%s: no free space", name);
    double free_gb = (double)free_clusters * cluster / 1e9, card_gb = sectors * 512.0 / 1e9;
    CHECK(free_gb + 0.018 > card_gb * 0.89, "%s: only %.2f GB free of %.2f", name, free_gb, card_gb);
    stop();
    char text[16];
    card_format_size_text(text, sizeof(text), sectors);
    printf("%-11s %-11s \"%s\": clusters of %g KB, partition at %u, files at %u, %ld writes, %.1f MB, progress to %d %%, %.2f GB free\n",
           name, erase_names[erase], text, cluster / 1024.0, begin, (unsigned)fs.database, writes, written * 512 / 1e6, percent, free_gb);
    close(c.fd);
}

// The writes before anything is erased: the mark at the card's end, and what was there.
#define PROBE_WRITES 2

static void test_every_write(const char* dir, bool lie, erase_t erase) {
    // At every single write, on a card that was good before, with settings of its own: the power goes, or
    // the card says yes and keeps the old data.
    const char* what = lie ? "lie at" : "cut after";
    card_t c = card_new(dir, lie ? "lie.img" : "cut.img", 400000);
    c.erase = erase;
    static char new[sizeof(settings)];
    memcpy(new, settings, sizeof(new));
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK, "the whole run");
    long whole = c.writes;
    int counts[4] = { 0 }, passed = 0;
    for (long i = lie ? 1 : 0; i <= whole; i++) {
        strcpy(settings, OLD_SETTINGS);
        CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK, "the good card before");
        memcpy(settings, new, sizeof(new));
        c.writes = 0;
        if (lie) c.lie_at = i; else c.left = i;
        card_format_result_t result = format(&c, sizeof(work));
        c.left = -1;
        c.lie_at = 0;
        FATFS fs;
        start_t start = next_start(&c, &fs);
        stop();
        counts[start]++;
        CHECK(start != START_OTHER, "%s %ld of %ld writes: a readable card with neither settings", what, i, whole);
        CHECK((result == CARD_FORMAT_OK) == (start == START_COMPLETE), "%s %ld of %ld writes: result %d, start %d", what, i, whole, result, start);
        CHECK((result == CARD_FORMAT_FALSE) <= (start == START_OLD), "%s %ld: \"not erased\", start %d", what, i, start);
        // A cut in the first write that erases: nothing changed. A lie there: the old card, but no "OK".
        if (start == START_OLD) CHECK(i <= PROBE_WRITES + 1, "%s %ld of %ld writes: still the old card", what, i, whole);
        // A lie about a write that changes nothing (zeros on zeros) does no harm, and is no failure.
        if (!lie) CHECK((result == CARD_FORMAT_OK) == (i >= whole), "cut after %ld of %ld writes: result %d", i, whole, result);
        passed += result == CARD_FORMAT_OK;
        CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK && next_start(&c, &fs) == START_COMPLETE, "retry after %ld", i); // as RETRY does
        stop();
    }
    printf("%s: %s each of %ld commands: %d times unreadable, %d times the old card, %d times complete, %d times \"ready\"\n",
           erase_names[erase], lie ? "a lie about" : "power cut at", whole, counts[START_UNREADABLE], counts[START_OLD], counts[START_COMPLETE], passed);
    close(c.fd);
}

// Both tables say the same, and that all but the few clusters in use are free.
static void check_tables(card_t* c, FATFS* fs) {
    static uint8_t a[64 * 512], b[64 * 512];
    long used = 0, differ = 0;
    for (uint32_t at = 0, n; at < fs->fsize; at += n) {
        n = fs->fsize - at < 64 ? fs->fsize - at : 64;
        card_read(c, a, fs->fatbase + at, n);
        card_read(c, b, fs->fatbase + at + (fs->n_fats > 1 ? fs->fsize : 0), n);
        differ += memcmp(a, b, n * 512) != 0;
        for (uint32_t i = 0; i < n * 128; i++)
            used += rd32(a + i * 4) != 0;
    }
    CHECK(differ == 0, "the two tables differ");
    CHECK(used == 2 + 3 + (long)((strlen(settings) + fs->csize * 512 - 1) / (fs->csize * 512)), "%ld entries in use", used);
}

// Each way of erasing, on a card full of junk.
static void test_ways(const char* dir) {
    for (int way = 0; way < ERASE_WAYS; way++) {
        card_t c = card_new(dir, "way.img", 15523840);
        c.erase = (erase_t)way;
        dirty(&c);
        FATFS fs;
        CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK && next_start(&c, &fs) == START_COMPLETE, "%s", erase_names[way]);
        CHECK((strcmp(report.zeros, "erased") == 0) == (way == ERASE_TO_0), "%s: zeros %s", erase_names[way], report.zeros);
        check_tables(&c, &fs);
        uint8_t zeros[512];
        for (uint32_t at = 0; at < fs.csize; at++) { // the first folder: three names, then nothing
            card_read(&c, zeros, fs.database + at, 1);
            for (int i = at == 0 ? 8 * 32 : 0; i < 512; i++)
                if (zeros[i] != 0) { CHECK(false, "%s: junk in the first folder", erase_names[way]); at = fs.csize; break; }
        }
        stop();
        printf("%-24s zeros %s: %u writes, %.2f MB, %.2f MB skipped\n", erase_names[way], report.zeros,
               (unsigned)report.writes, report.written * 512 / 1e6, report.skipped * 512 / 1e6);
        close(c.fd);
    }
}

// The same lies on a card full of junk, where every kept sector is a wrong one: none may pass.
static void fill(card_t* c, bool junk) {
    if (junk) {
        dirty(c);
        return;
    }
    int cut = ftruncate(c->fd, 0) | ftruncate(c->fd, (off_t)c->sectors * 512);
    assert(cut == 0);
    c->writes = 0;
}

static void test_lies_on_junk(const char* dir, erase_t erase, bool junk) {
    card_t c = card_new(dir, "junk.img", 400000);
    c.erase = erase;
    fill(&c, junk);
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK, "the whole run on junk");
    long whole = c.writes;
    int passed = 0;
    for (long i = PROBE_WRITES + 1; i <= whole; i++) {
        fill(&c, junk);
        c.lie_at = i;
        card_format_result_t result = format(&c, sizeof(work));
        c.lie_at = 0;
        FATFS fs;
        // A lie about the erase itself is found, and the zeros are written. On an empty card one about a write of
        // zeros is no harm. What passes must be right in every entry of the tables.
        start_t start = next_start(&c, &fs);
        bool ok = result == CARD_FORMAT_VERIFY ? start == START_UNREADABLE : result == CARD_FORMAT_OK && start == START_COMPLETE;
        if (junk && result == CARD_FORMAT_OK) ok = ok && erase == ERASE_TO_0 && strcmp(report.zeros, "erased") != 0;
        CHECK(ok, "%s, %s: lie at %ld of %ld: result %d, start %d", erase_names[erase], junk ? "junk" : "empty", i, whole, result, start);
        passed += result == CARD_FORMAT_OK;
        if (result == CARD_FORMAT_OK) check_tables(&c, &fs);
        stop();
    }
    printf("%s: a lie about each of %ld commands on a card %s: %d did no harm, the others found\n", erase_names[erase], whole - PROBE_WRITES, junk ? "full of junk" : "that is empty", passed);
    close(c.fd);
}

static void test_false_size(const char* dir) {
    static const uint32_t real[] = { 1u << 17, 15523840, 1u << 24, 1u << 26 };
    for (int folds = 0; folds < 2; folds++) {
        for (size_t i = 0; i < sizeof(real) / sizeof(real[0]); i++) {
            if (folds && (real[i] & (real[i] - 1))) continue; // it folds at powers of two only
            card_t c = card_new(dir, "false.img", 249737216);
            c.real = real[i];
            c.folds = folds;
            uint8_t before[512], after[512];
            memset(before, 0x5A, sizeof(before));
            card_write(&c, before, (c.sectors - 1) % (folds ? c.real : c.sectors), 1);
            CHECK(format(&c, sizeof(work)) == CARD_FORMAT_FALSE, "128 GB claimed, %u sectors there, folds %d", real[i], folds);
            card_read(&c, after, c.sectors - 1, 1);
            if (folds) CHECK(memcmp(before, after, 512) == 0, "the mark is left on the card");
            close(c.fd);
        }
    }
}

int main(int argc, char** argv) {
    assert(argc == 2);
    strcpy(settings, "{\"motor_max_speed\": 128, \"fill\": \"");
    while (strlen(settings) < 4500)
        strcat(settings, "abcdefghij");
    strcat(settings, "\"}");

    static const struct { const char* name; uint32_t sectors, cluster; } cards[] = {
        { "64mb.img", 125000, 512 },        { "2gb.img", 3862528, 16384 },     { "8gb.img", 15523840, 32768 },
        { "32gb.img", 62333952, 32768 },    { "64gb.img", 124735488, 65536 },  { "128gb.img", 249737216, 65536 },
        { "1tb.img", 1953525168, 65536 },
    };
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++)
        for (int erase = ERASE_NONE; erase <= ERASE_TO_0; erase++)
            test_size(argv[1], cards[i].name, cards[i].sectors, cards[i].cluster, (erase_t)erase);

    FATFS fs;
    card_t c = card_new(argv[1], "dirty.img", 15523840);
    dirty(&c);
    CHECK(next_start(&c, &fs) == START_UNREADABLE, "the exFAT card can be read before");
    stop();
    for (size_t len = 2048; len <= sizeof(work); len *= 2) {
        CHECK(format(&c, len) == CARD_FORMAT_OK && next_start(&c, &fs) == START_COMPLETE, "an exFAT card, %zu bytes a write", len);
        stop();
    }
    uint8_t head[256 * 512];
    card_read(&c, head, 0, 256);
    CHECK(memcmp(head + 512, head + 1024, 512) == 0 && head[512] == 0, "something old is left behind sector 0");

    c.lies = true; // a worn card: it takes every write and keeps nothing
    dirty(&c);
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_FALSE, "a card that keeps nothing passes");
    c.lies = false;
    close(c.fd);

    c = card_new(argv[1], "small.img", 60000);
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_SIZE && c.writes == 0, "a card that is too small");
    c.sectors = 0x80000000u;
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_SIZE && c.writes == 0, "a card that is too large");
    close(c.fd);

    test_false_size(argv[1]);
    test_ways(argv[1]);
    for (int way = 0; way < ERASE_WAYS; way++) {
        test_every_write(argv[1], false, (erase_t)way);
        if (way <= ERASE_TO_0) {
            test_every_write(argv[1], true, (erase_t)way);
            test_lies_on_junk(argv[1], (erase_t)way, true);
            test_lies_on_junk(argv[1], (erase_t)way, false);
        }
    }
    printf("%s: %d problems\n", problems ? "FAILED" : "OK", problems);
    return problems != 0;
}
