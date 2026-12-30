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
static char settings[5000];
static uint8_t work[16384];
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

typedef struct {
    int fd;
    uint32_t sectors;
    long left;       // writes until the power goes, or the card refuses; -1: never
    bool lies;       // says yes to every write and keeps nothing
    long writes;
    uint64_t written;
    uint8_t percent;
} card_t;

static bool card_read(void* ctx, uint8_t* data, uint32_t sector, uint32_t count) {
    card_t* c = ctx;
    if ((uint64_t)sector + count > c->sectors) return false; // junk that is taken for a partition table
    return pread(c->fd, data, (size_t)count * 512, (off_t)sector * 512) == (ssize_t)count * 512;
}

static bool card_write(void* ctx, const uint8_t* data, uint32_t sector, uint32_t count) {
    card_t* c = ctx;
    assert((uint64_t)sector + count <= c->sectors);
    if (c->left == 0) return false;
    if (c->left > 0) c->left--;
    c->writes++;
    c->written += count;
    if (c->lies) return true;
    return pwrite(c->fd, data, (size_t)count * 512, (off_t)sector * 512) == (ssize_t)count * 512;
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

static card_format_result_t format(card_t* c, size_t work_len) {
    const card_format_media_t media = {
        .read = card_read, .write = card_write, .progress = card_progress, .ctx = c, .sectors = c->sectors
    };
    c->percent = 0;
    return card_format_fat(&media, SETTINGS, settings, strlen(settings), work, work_len);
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

typedef enum { START_UNREADABLE, START_COMPLETE, START_OTHER } start_t;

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
    return strcmp(text, settings) == 0 ? START_COMPLETE : START_OTHER;
}

static void stop(void) {
    f_mount(NULL, "0:", 0);
    ff_diskio_register(0, NULL);
}

/* ---- the tests ---- */

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void test_size(const char* dir, const char* name, uint32_t sectors, uint32_t cluster) {
    card_t c = card_new(dir, name, sectors);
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
    printf("%-11s \"%s\": clusters of %g KB, partition at %u, files at %u, %ld writes, %.1f MB, progress to %d %%, %.2f GB free\n",
           name, text, cluster / 1024.0, begin, (unsigned)fs.database, writes, written * 512 / 1e6, percent, free_gb);
    close(c.fd);
}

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

static void test_power_cut(const char* dir) {
    // At every single write, on a card that was good before, with settings of its own.
    card_t c = card_new(dir, "cut.img", 400000);
    char before[sizeof(settings)];
    memcpy(before, settings, sizeof(before));
    long whole = 0;
    int unreadable = 0, complete = 0;
    for (long cut = 0; whole == 0 || cut <= whole; cut++) {
        c.left = -1;
        strcpy(settings, "{\"old\": true}");
        CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK, "the good card before the cut");
        memcpy(settings, before, sizeof(before));
        if (whole == 0) {
            c.writes = 0;
            CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK, "the whole run");
            whole = c.writes;
            cut = 0;
            continue;
        }
        c.left = cut;
        card_format_result_t result = format(&c, sizeof(work));
        CHECK((result == CARD_FORMAT_OK) == (cut >= whole), "cut after %ld of %ld writes: result %d", cut, whole, result);
        c.left = -1;
        FATFS fs;
        start_t start = next_start(&c, &fs);
        stop();
        CHECK(start != START_OTHER, "cut after %ld of %ld writes: a readable card without the settings", cut, whole);
        CHECK(start == (cut >= whole ? START_COMPLETE : START_UNREADABLE), "cut after %ld of %ld writes: start %d", cut, whole, start);
        unreadable += start == START_UNREADABLE;
        complete += start == START_COMPLETE;
        // And again, as RETRY does.
        CHECK(format(&c, sizeof(work)) == CARD_FORMAT_OK && next_start(&c, &fs) == START_COMPLETE, "retry after a cut at %ld", cut);
        stop();
    }
    printf("power cut at each of %ld writes: %d times unreadable, %d times complete\n", whole, unreadable, complete);
    close(c.fd);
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
        test_size(argv[1], cards[i].name, cards[i].sectors, cards[i].cluster);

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
    CHECK(format(&c, sizeof(work)) > CARD_FORMAT_MEMORY, "a card that keeps nothing passes");
    c.lies = false;
    close(c.fd);

    c = card_new(argv[1], "small.img", 60000);
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_SIZE && c.writes == 0, "a card that is too small");
    c.sectors = 0x80000000u;
    CHECK(format(&c, sizeof(work)) == CARD_FORMAT_SIZE && c.writes == 0, "a card that is too large");
    close(c.fd);

    test_power_cut(argv[1]);
    printf("%s: %d problems\n", problems ? "FAILED" : "OK", problems);
    return problems != 0;
}
