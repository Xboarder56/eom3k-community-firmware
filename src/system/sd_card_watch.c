#include "system/sd_card_watch.h"
#include "SDHelper.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "system/sd_display_bus.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/card_watch.h"
#include "util/i18n.h"
#include <errno.h>
#include <stdio.h>

static const char* TAG = "sd_card_watch";

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static card_watch_t watch; // under `lock`

// Read from the settings file. Opening one may be answered from FATFS's copy of the folder; its
// data are always read from the card.
static bool _answers(void) {
    char path[CONFIG_PATH_MAX + 1] = { 0 };
    SDHelper_getAbsolutePath(path, CONFIG_PATH_MAX, CONFIG_FILENAME);
    int err = 0;
    errno = 0;
    FILE* f = fopen(path, "r");
    if (f == NULL) {
        err = errno;
    } else {
        char byte;
        errno = 0;
        if (fread(&byte, 1, 1, f) != 1 && ferror(f)) err = errno;
        fclose(f);
    }
    return !card_watch_no_answer(err);
}

void sd_card_watch_used(bool ok) {
    bool gone = false;
    if (!ok) {
        sd_display_bus_writing(true); // as the write before it: the screen does not wait for the card
        gone = !_answers();
        sd_display_bus_writing(false);
        if (gone) ESP_LOGE(TAG, "The SD card does not answer: taken out?");
    }
    portENTER_CRITICAL(&lock);
    card_watch_note(&watch, gone);
    portEXIT_CRITICAL(&lock);
}

void sd_card_watch_poll(void) {
    portENTER_CRITICAL(&lock);
    bool changed = card_watch_changed(&watch);
    bool gone = watch.gone;
    portEXIT_CRITICAL(&lock);
    if (!changed) return;

    ui_set_icon(UI_ICON_SD, gone ? -1 : SD_ICON_PRESENT);
    if (gone) ui_toast("%s", sd_card_watch_text(""));
}

bool sd_card_watch_gone(void) {
    portENTER_CRITICAL(&lock);
    bool gone = watch.gone;
    portEXIT_CRITICAL(&lock);
    return gone;
}

const char* sd_card_watch_text(const char* otherwise) {
    return sd_card_watch_gone() ? _("SD card is gone:\nput it in and restart.") : otherwise;
}
