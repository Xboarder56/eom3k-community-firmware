#include "system/card_format_fat.h"
#include "diskio_impl.h"
#include "ff.h"
#include "util/card_format.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SECTOR = 512,
    // Emptied before formatting, so that nothing of an older file system or partition table is left
    // where a computer looks for one (GPT, exFAT, ext4 and Btrfs without a partition).
    HEAD_SECTORS = 256,
    CHECK_SECTORS = 8, // read back at a time
    // Where a card of a false size starts again from the beginning: from 64 MB (2 to the 17th sectors) up.
    FIRST_FOLD = 17,
};

#if FF_DEFINED == 86604 // the FatFs of ESP-IDF 4.4: always one
#define TABLES 1
#else
#define TABLES 2 // as every card from the shop
#endif

// The folders the firmware reads (system/action_manager.c). It makes them itself when it needs them; here
// they show where things go on a new card.
static const char* const FOLDERS[] = { "/plugins", "/plugincfg" };

typedef struct {
    const card_format_media_t* media;
    uint32_t align_sectors;
    uint32_t done, work;
    card_format_result_t error; // the first one; nothing after it counts (f_mkfs passes over some)
    uint8_t first[SECTOR];      // sector 0, until the end
    uint8_t check[CHECK_SECTORS * SECTOR];
} job_t;

// FatFs gives its disk functions a drive number only. One card is formatted at a time.
static job_t* job;

static bool _write(const uint8_t* data, uint32_t sector, uint32_t count) {
    const card_format_media_t* m = job->media;
    if (job->error != CARD_FORMAT_OK) return false;
    if (!m->write(m->ctx, data, sector, count)) job->error = CARD_FORMAT_WRITE;
    for (uint32_t at = 0, n; job->error == CARD_FORMAT_OK && at < count; at += n) {
        n = count - at < CHECK_SECTORS ? count - at : CHECK_SECTORS;
        if (!m->read(m->ctx, job->check, sector + at, n)) {
            job->error = CARD_FORMAT_WRITE;
        } else if (memcmp(job->check, data + at * SECTOR, n * SECTOR) != 0) {
            job->error = CARD_FORMAT_VERIFY;
        }
    }
    if (job->error != CARD_FORMAT_OK) return false;
    job->done += count;
    if (m->progress != NULL) m->progress(m->ctx, card_format_percent(job->done, job->work));
    return true;
}

// Whether the card has its last sector. One of a false size drops what is written there, or starts again
// from the beginning at its real size, a power of two as a rule. The sector is put back as it was.
static bool _is_whole(void) {
    const card_format_media_t* m = job->media;
    uint8_t* old = job->first;
    uint8_t* mark = job->check;
    uint8_t* seen = job->check + SECTOR;
    const uint32_t last = m->sectors - 1;
    if (!m->read(m->ctx, old, last, 1)) return false;
    for (int i = 0; i < SECTOR; i++)
        mark[i] = (uint8_t)(i * 7 + i / 256 + 0xA5);
    mark[0] = (uint8_t)(old[0] + 1); // the mark of an earlier try, cut short, does not count
    bool whole = m->write(m->ctx, mark, last, 1) && m->read(m->ctx, seen, last, 1) &&
                 memcmp(seen, mark, SECTOR) == 0;
    for (int fold = FIRST_FOLD; whole && fold < 32 && last >= (1u << fold); fold++) {
        whole = m->read(m->ctx, seen, last - (1u << fold), 1) && memcmp(seen, mark, SECTOR) != 0;
    }
    whole = m->write(m->ctx, old, last, 1) && whole;
    memset(job->first, 0, SECTOR);
    return whole;
}

static DSTATUS _disk_status(unsigned char drive) {
    return 0;
}

static DRESULT _disk_read(unsigned char drive, unsigned char* data, uint32_t sector, UINT count) {
    if (sector == 0 && count > 0) {
        memcpy(data, job->first, SECTOR);
        data += SECTOR;
        sector++;
        count--;
    }
    return count == 0 || job->media->read(job->media->ctx, data, sector, count) ? RES_OK : RES_ERROR;
}

static DRESULT
_disk_write(unsigned char drive, const unsigned char* data, uint32_t sector, UINT count) {
    if (sector == 0 && count > 0) {
        memcpy(job->first, data, SECTOR);
        data += SECTOR;
        sector++;
        count--;
    }
    return count == 0 || _write(data, sector, count) ? RES_OK : RES_ERROR;
}

static DRESULT _disk_ioctl(unsigned char drive, unsigned char command, void* value) {
    switch (command) {
    case CTRL_SYNC:
    case CTRL_TRIM: return RES_OK; // each write is on the card when it returns; no trim
    case GET_SECTOR_COUNT: *(DWORD*)value = job->media->sectors; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD*)value = SECTOR; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD*)value = job->align_sectors; return RES_OK;
    default: return RES_PARERR;
    }
}

static FRESULT _make(const char* drive, const card_format_plan_t* plan, uint8_t* work, size_t len) {
#if FF_DEFINED == 86604
    return f_mkfs(drive, FM_FAT32, plan->cluster_bytes, work, len);
#else
    const MKFS_PARM how = {
        .fmt = FM_FAT32,
        .n_fat = TABLES,
        .align = plan->align_sectors,
        .au_size = plan->cluster_bytes,
    };
    return f_mkfs(drive, &how, work, len);
#endif
}

static card_format_result_t
_write_file(FIL* file, const char* path, const char* text, size_t len, uint8_t* work, size_t work_len) {
    UINT n = 0;
    if (f_open(file, path, FA_WRITE | FA_CREATE_NEW) != FR_OK) return CARD_FORMAT_WRITE;
    bool ok = f_write(file, text, len, &n) == FR_OK && n == len;
    ok = f_close(file) == FR_OK && ok;
    if (!ok) return CARD_FORMAT_WRITE;

    if (f_open(file, path, FA_READ) != FR_OK) return CARD_FORMAT_VERIFY;
    ok = f_size(file) == len;
    for (size_t at = 0; ok && at < len; at += n) {
        ok = f_read(file, work, work_len, &n) == FR_OK && n > 0 && n <= len - at &&
             memcmp(work, text + at, n) == 0;
    }
    f_close(file);
    return ok ? CARD_FORMAT_OK : CARD_FORMAT_VERIFY;
}

// The new file system is there, but for sector 0. Mounted here only, on a drive of its own.
static card_format_result_t
_fill(const char* drive, FATFS* fs, FIL* file, const char* name, const char* text, size_t len, uint8_t* work,
      size_t work_len) {
    char path[80];
    card_format_result_t result = f_mount(fs, drive, 1) == FR_OK ? CARD_FORMAT_OK : CARD_FORMAT_VERIFY;
    for (size_t i = 0; result == CARD_FORMAT_OK && i < sizeof(FOLDERS) / sizeof(FOLDERS[0]); i++) {
        snprintf(path, sizeof(path), "%s%s", drive, FOLDERS[i]);
        if (f_mkdir(path) != FR_OK) result = CARD_FORMAT_WRITE;
    }
    if (result == CARD_FORMAT_OK) {
        snprintf(path, sizeof(path), "%s%s", drive, name);
        result = _write_file(file, path, text, len, work, work_len);
    }
    f_mount(NULL, drive, 0); // also after a mount that failed: FatFs has noted fs
    return result;
}

static card_format_result_t
_run(const char* drive, FATFS* fs, FIL* file, const card_format_plan_t* plan, const char* name,
     const char* text, size_t len, uint8_t* work, size_t work_len) {
    if (!_is_whole()) return CARD_FORMAT_FALSE;
    // From here on the old card is gone. Sector 0 first.
    memset(work, 0, work_len);
    if (!_write(work, 0, 1)) return job->error;
    for (uint32_t at = 1; at < HEAD_SECTORS;) {
        uint32_t n = HEAD_SECTORS - at;
        if (n > work_len / SECTOR) n = work_len / SECTOR;
        if (!_write(work, at, n)) return job->error;
        at += n;
    }

    if (_make(drive, plan, work, work_len) != FR_OK) {
        return job->error != CARD_FORMAT_OK ? job->error : CARD_FORMAT_WRITE;
    }
    card_format_result_t result = _fill(drive, fs, file, name, text, len, work, work_len);
    if (job->error != CARD_FORMAT_OK) return job->error;
    if (result != CARD_FORMAT_OK) return result;

    // All of it is there: now the card can be read.
    memcpy(work, job->first, SECTOR);
    return _write(work, 0, 1) ? CARD_FORMAT_OK : job->error;
}

card_format_result_t card_format_fat(
    const card_format_media_t* media, const char* name, const char* text, size_t len, uint8_t* work,
    size_t work_len
) {
    static const ff_diskio_impl_t DISK = {
        .init = _disk_status,
        .status = _disk_status,
        .read = _disk_read,
        .write = _disk_write,
        .ioctl = _disk_ioctl,
    };
    card_format_plan_t plan;
    if (!card_format_plan(media->sectors, &plan)) return CARD_FORMAT_SIZE;

    // The card's usual drive may be mounted (and nobody may use it any more): this takes the other one.
    BYTE number = 0;
    work_len -= work_len % SECTOR;
    job_t* mine = calloc(1, sizeof(job_t));
    FATFS* fs = calloc(1, sizeof(FATFS));
    FIL* file = calloc(1, sizeof(FIL));
    card_format_result_t result = CARD_FORMAT_MEMORY;
    if (mine != NULL && fs != NULL && file != NULL && work_len > 0 &&
        ff_diskio_get_drive(&number) == ESP_OK) {
        mine->media = media;
        mine->align_sectors = plan.align_sectors;
        mine->work = card_format_work(media->sectors, &plan, TABLES);
        job = mine;
        ff_diskio_register(number, &DISK);
        const char drive[] = { (char)('0' + number), ':', '\0' };
        result = _run(drive, fs, file, &plan, name, text, len, work, work_len);
        ff_diskio_register(number, NULL);
        job = NULL;
    }
    free(file);
    free(fs);
    free(mine);
    return result;
}
