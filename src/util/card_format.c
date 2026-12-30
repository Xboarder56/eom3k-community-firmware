#include "util/card_format.h"
#include <stdio.h>

enum {
    SECTOR = 512,
    MIN_SECTORS = 100000,    // 51 MB: with clusters of one sector still enough of them
    LARGE_SECTORS = 0x4000000, // 32 GiB
    // FAT32 needs more than 65525 clusters; fewer are read as FAT16. With room for the alignment.
    MIN_CLUSTERS = 90000,
    ALIGN_SECTORS = 8192, // 4 MB, what the SD Association's own formatter aligns to on most cards
    MAX_CLUSTER = 65536,
};

card_format_may_t card_format_may(const card_format_device_t* d) {
    if (d->locked) return CARD_FORMAT_NO_LOCKED;
    if (d->updating) return CARD_FORMAT_NO_UPDATE;
    if (!d->manual || d->motor > 0) return CARD_FORMAT_NO_SESSION;
    if (d->recording) return CARD_FORMAT_NO_RECORDING;
    return CARD_FORMAT_MAY;
}

bool card_format_plan(uint32_t sectors, card_format_plan_t* plan) {
    if (sectors < MIN_SECTORS || sectors > INT32_MAX) return false;
    uint32_t cluster = sectors >= LARGE_SECTORS ? MAX_CLUSTER : MAX_CLUSTER / 2;
    while (cluster > SECTOR && sectors / (cluster / SECTOR) < MIN_CLUSTERS)
        cluster /= 2;
    plan->cluster_bytes = cluster;
    plan->align_sectors = ALIGN_SECTORS;
    return true;
}

uint32_t card_format_work(uint32_t sectors, const card_format_plan_t* plan, unsigned tables) {
    uint32_t cluster_sectors = plan->cluster_bytes / SECTOR;
    uint32_t table = sectors / cluster_sectors / (SECTOR / 4) + 1; // 4 bytes for each cluster
    return tables * table + 4 * cluster_sectors + 300;             // the folders, and the rest
}

uint32_t card_format_area(uint32_t sectors, const card_format_plan_t* plan, unsigned tables) {
    uint32_t end = plan->align_sectors + card_format_work(sectors, plan, tables);
    end = (end + plan->align_sectors - 1) / plan->align_sectors * plan->align_sectors;
    return end < sectors ? end : sectors;
}

uint8_t card_format_percent(uint32_t done, uint32_t work) {
    if (work == 0) return 0;
    uint64_t percent = (uint64_t)done * 100 / work;
    return percent > 99 ? 99 : (uint8_t)percent;
}

void card_format_size_text(char* out, size_t size, uint32_t sectors) {
    uint32_t mb = (uint32_t)((uint64_t)sectors * SECTOR / 1000000);
    // Under 1 GB the printed sizes are powers of two of MB, above of GB. A card holds a few percent
    // less than that, or a trace more.
    uint32_t unit = mb < 900 ? 1 : 1000;
    uint32_t printed = 1;
    while (mb > printed * unit + printed * unit / 50)
        printed *= 2;
    if (mb < printed * unit / 100 * 85) printed = (mb + unit / 2) / unit; // 200 GB, 400 GB
    snprintf(out, size, "%u %s", (unsigned)printed, unit == 1 ? "MB" : "GB");
}
