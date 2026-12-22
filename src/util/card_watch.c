#include "util/card_watch.h"
#include <errno.h>

bool card_watch_no_answer(int err) {
    // FATFS's FR_DISK_ERR and FR_NOT_READY (esp_vfs_fat's fresult_2_errno).
    return err == EIO || err == ENODEV;
}

void card_watch_note(card_watch_t* cw, bool gone) {
    cw->gone = gone;
}

bool card_watch_changed(card_watch_t* cw) {
    if (cw->gone == cw->shown) return false;
    cw->shown = cw->gone;
    return true;
}
