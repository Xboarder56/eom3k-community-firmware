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
    MARKS = 16,     // written before the erase, from its first sector to its last
    WRITTEN_MAX = 32, // pieces written since the erase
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
    uint32_t sector, count;
} piece_t;

typedef struct {
    const card_format_media_t* media;
    card_format_report_t* report;
    uint32_t align_sectors;
    uint32_t done, work;
    card_format_result_t error; // the first one; nothing after it counts (f_mkfs passes over some)
    // The sectors from 1 up to here are zero, but for the pieces written since. 0: nothing is known.
    uint32_t zero_end;
    piece_t written[WRITTEN_MAX];
    int pieces;
    uint8_t first[SECTOR]; // sector 0, until the end
    uint8_t check[SECTOR];
    uint8_t mark[SECTOR];
} job_t;

// FatFs gives its disk functions a drive number only. One card is formatted at a time.
static job_t* job;

static uint32_t _now(void) {
    const card_format_media_t* m = job->media;
    return m->now_ms != NULL ? m->now_ms(m->ctx) : 0;
}

static bool _all_zero(const uint8_t* data, size_t len) {
    return data[0] == 0 && memcmp(data, data + 1, len - 1) == 0;
}

// The card holds zeros there since the erase, and nothing was written over them.
static bool _still_zero(uint32_t sector, uint32_t count) {
    if (sector < 1 || sector + count > job->zero_end) return false;
    for (int i = 0; i < job->pieces; i++) {
        const piece_t* p = &job->written[i];
        if (sector < p->sector + p->count && p->sector < sector + count) return false;
    }
    return true;
}

static void _note_written(uint32_t sector, uint32_t count) {
    if (sector >= job->zero_end) return;
    if (job->pieces == WRITTEN_MAX) {
        job->zero_end = 0; // too many to keep in mind: from here on zeros are written
        return;
    }
    job->written[job->pieces++] = (piece_t){ .sector = sector, .count = count };
}

static bool _reads_back(const uint8_t* data, uint32_t sector) {
    const card_format_media_t* m = job->media;
    if (!m->read(m->ctx, job->check, sector, 1)) {
        job->error = CARD_FORMAT_WRITE;
    } else if (memcmp(job->check, data, SECTOR) != 0) {
        job->error = CARD_FORMAT_VERIFY;
    }
    return job->error == CARD_FORMAT_OK;
}

static bool _write(const uint8_t* data, uint32_t sector, uint32_t count) {
    const card_format_media_t* m = job->media;
    if (job->error != CARD_FORMAT_OK) return false;
    uint32_t used = count; // without the sectors of zeros at its end
    while (used > 0 && _all_zero(data + (used - 1) * SECTOR, SECTOR))
        used--;
    uint32_t n = _still_zero(sector, count) ? used : count;
    if (n > 0) {
        _note_written(sector, n);
        job->report->writes++;
        job->report->written += n;
        if (!m->write(m->ctx, data, sector, n)) job->error = CARD_FORMAT_WRITE;
        if (job->error != CARD_FORMAT_OK || !_reads_back(data + (n - 1) * SECTOR, sector + n - 1)) return false;
        // Zeros prove nothing on a card that was empty there.
        if (used > 0 && used < n && !_reads_back(data + (used - 1) * SECTOR, sector + used - 1)) return false;
    }
    job->report->skipped += count - n;
    job->done += count;
    if (m->progress != NULL) m->progress(m->ctx, card_format_percent(job->done, job->work));
    return true;
}

// `than`: what is there now, which it must not be taken for.
static void _make_mark(uint8_t than) {
    for (int i = 0; i < SECTOR; i++)
        job->mark[i] = (uint8_t)(i * 7 + i / 256 + 0xA5);
    job->mark[0] = (uint8_t)(than + 1);
}

// Has the card empty the sectors from 1 up to `end`, more than the file system's tables and folders take.
static bool _erase(uint32_t end) {
    const card_format_media_t* m = job->media;
    card_format_report_t* r = job->report;
    if (m->erase == NULL) {
        r->zeros = "written: no quick erase";
        return true;
    }
    _make_mark(0);
    for (uint32_t i = 0; i < MARKS; i++)
        if (!_write(job->mark, 1 + i * (end - 2) / (MARKS - 1), 1)) return false;
    if (!m->erase(m->ctx, 1, end - 1)) {
        r->zeros = "written: erase refused";
        return true;
    }
    for (uint32_t i = 0; i < MARKS; i++) {
        if (!m->read(m->ctx, job->check, 1 + i * (end - 2) / (MARKS - 1), 1) || !_all_zero(job->check, SECTOR)) {
            r->zeros = "written: erase left something";
            return true;
        }
    }
    r->zeros = "erased";
    job->zero_end = end;
    return true;
}

// Whether the card has its last sector. One of a false size drops what is written there, or starts again
// from the beginning at its real size, a power of two as a rule. The sector is put back as it was.
static bool _is_whole(void) {
    const card_format_media_t* m = job->media;
    uint8_t* old = job->first;
    uint8_t* mark = job->mark;
    uint8_t* seen = job->check;
    const uint32_t last = m->sectors - 1;
    if (!m->read(m->ctx, old, last, 1)) return false;
    _make_mark(old[0]); // the mark of an earlier try, cut short, does not count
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
    card_format_report_t* r = job->report;
    uint32_t t = _now(), t2;
    bool whole = _is_whole();
    r->check_ms = (t2 = _now()) - t;
    if (!whole) return CARD_FORMAT_FALSE;

    // From here on the old card is gone. Sector 0 first.
    memset(work, 0, work_len);
    if (!_write(work, 0, 1) || !_erase(card_format_area(job->media->sectors, plan, TABLES))) return job->error;
    r->erase_ms = (t = _now()) - t2;
    for (uint32_t at = 1; at < HEAD_SECTORS;) {
        uint32_t n = HEAD_SECTORS - at;
        if (n > work_len / SECTOR) n = work_len / SECTOR;
        if (!_write(work, at, n)) return job->error;
        at += n;
    }

    if (_make(drive, plan, work, work_len) != FR_OK) {
        return job->error != CARD_FORMAT_OK ? job->error : CARD_FORMAT_WRITE;
    }
    r->tables_ms = (t2 = _now()) - t;
    card_format_result_t result = _fill(drive, fs, file, name, text, len, work, work_len);
    if (job->error != CARD_FORMAT_OK) return job->error;
    if (result != CARD_FORMAT_OK) return result;
    r->files_ms = (t = _now()) - t2;

    // All of it is there: now the card can be read.
    memcpy(work, job->first, SECTOR);
    if (!_write(work, 0, 1)) return job->error;
    r->end_ms = _now() - t;
    return CARD_FORMAT_OK;
}

card_format_result_t card_format_fat(
    const card_format_media_t* media, const char* name, const char* text, size_t len, uint8_t* work,
    size_t work_len, card_format_report_t* report
) {
    static const ff_diskio_impl_t DISK = {
        .init = _disk_status,
        .status = _disk_status,
        .read = _disk_read,
        .write = _disk_write,
        .ioctl = _disk_ioctl,
    };
    *report = (card_format_report_t){ .zeros = "none" };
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
        mine->report = report;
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
