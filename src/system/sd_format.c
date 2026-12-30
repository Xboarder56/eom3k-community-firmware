#include "system/sd_format.h"
#include "config.h"
#include "config_defs.h"
#include "driver/sdspi_host.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"
#include "system/card_format_fat.h"
#include "system/sd_display_bus.h"
#include "util/card_format.h"
#include <stdlib.h>
#include <string.h>

static const char* TAG = "sd_format";

// Above the idle priority, on the network's core, below all of its tasks. The SD driver waits for an interrupt
// at every 512 bytes, and a task of the idle priority goes on after it only at the next tick or the one after:
// ESP-IDF's idle task does not yield to its equals (configIDLE_SHOULD_YIELD 0). On a device that was 28 ms for
// 512 bytes written and read back, minutes for a card's tables.
#define FORMAT_PRIORITY (tskIDLE_PRIORITY + 1)

enum {
    // The FAT and SD-over-SPI path with a card error logged under it, as the SD writer's (sd_writer.c), and
    // like the settings saver it makes the settings' text. The large things are on the heap.
    FORMAT_STACK_BYTES = 5120,
    // The buffer for the writes: the largest of these that leaves the rest of the device its room.
    WORK_BYTES_MAX = 32768,
    WORK_BYTES_MIN = 2048,
    HEAP_LEFT_BYTES = 16384,
    // For the settings, recordings and plugin settings that still wait for the card.
    FLUSH_MS = 3000,
};

// What the HAL's mount was asked for, and what came of it. Written at power-on, before any task here.
static struct {
    bool known;
    sdmmc_host_t host;
    sdspi_device_config_t device;
    sdmmc_card_t* card; // NULL: no card, or one that could not be mounted
} hal;

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static sd_format_view_t view; // under `lock`
// The task that formats. It lives until the restart once it has written anything: it then holds the locks of
// the settings file and of the card's writers, and a lock must not outlive its task.
static TaskHandle_t formatter; // under `lock`
static bool looking;           // the task that looks is there; under `lock`

esp_err_t __real_esp_vfs_fat_sdspi_mount(
    const char* base_path, const sdmmc_host_t* host, const sdspi_device_config_t* device,
    const esp_vfs_fat_mount_config_t* mount, sdmmc_card_t** card
);
esp_err_t __wrap_esp_vfs_fat_sdspi_mount(
    const char* base_path, const sdmmc_host_t* host, const sdspi_device_config_t* device,
    const esp_vfs_fat_mount_config_t* mount, sdmmc_card_t** card
);

esp_err_t __wrap_esp_vfs_fat_sdspi_mount(
    const char* base_path, const sdmmc_host_t* host, const sdspi_device_config_t* device,
    const esp_vfs_fat_mount_config_t* mount, sdmmc_card_t** card
) {
    esp_err_t err = __real_esp_vfs_fat_sdspi_mount(base_path, host, device, mount, card);
    if (host != NULL && device != NULL) {
        hal.host = *host;
        hal.device = *device;
        hal.card = err == ESP_OK && card != NULL ? *card : NULL;
        hal.known = true;
    }
    return err;
}

bool sd_format_possible(void) {
    return hal.known;
}

sd_format_view_t sd_format_view(void) {
    portENTER_CRITICAL(&lock);
    sd_format_view_t now = view;
    portEXIT_CRITICAL(&lock);
    return now;
}

static void _show(sd_format_state_t state, sd_format_why_t why, uint32_t sectors) {
    portENTER_CRITICAL(&lock);
    view = (sd_format_view_t){ .state = state, .why = why, .sectors = sectors };
    portEXIT_CRITICAL(&lock);
}

/* ---- the card ---- */

typedef struct {
    sdmmc_card_t* card; // the HAL's, or `own`
    sdmmc_card_t* own;
    int slot; // of a device added here; -1: none
} card_t;

static void _close(card_t* c) {
    if (c->own != NULL) {
#if ESP_IDF_VERSION_MAJOR >= 6
        if (c->card == c->own) sdmmc_card_deinit(c->own);
#endif
        free(c->own);
    }
    if (c->slot != -1) sdspi_host_remove_device(c->slot);
    *c = (card_t){ .slot = -1 };
}

// Starts the card from the beginning, as at power-on: one that was not mounted, or (after a failed try)
// perhaps another one than before.
static sd_format_why_t _start_card(card_t* c) {
    c->own = calloc(1, sizeof(sdmmc_card_t));
    if (c->own == NULL) return SD_FORMAT_NO_MEMORY;
    sdmmc_host_t host = hal.host;
    if (hal.card != NULL) {
        host.slot = hal.card->host.slot; // the HAL's device on the bus is still there
    } else {
        sdspi_dev_handle_t slot;
        esp_err_t err = sdspi_host_init_device(&hal.device, &slot);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "sdspi_host_init_device: %s", esp_err_to_name(err));
            return err == ESP_ERR_NO_MEM ? SD_FORMAT_NO_MEMORY : SD_FORMAT_NO_CARD;
        }
        c->slot = host.slot = slot;
    }
    esp_err_t err = sdmmc_card_init(&host, c->own);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "No card: %s", esp_err_to_name(err));
        return err == ESP_ERR_NO_MEM ? SD_FORMAT_NO_MEMORY : SD_FORMAT_NO_CARD;
    }
    c->card = c->own;
    return SD_FORMAT_WHY_NONE;
}

static sd_format_why_t _open(card_t* c, bool anew, uint32_t* sectors) {
    *c = (card_t){ .slot = -1 };
    sd_format_why_t why = SD_FORMAT_WHY_NONE;
    if (hal.card != NULL && !anew) {
        c->card = hal.card;
        if (sdmmc_get_status(hal.card) != ESP_OK) why = SD_FORMAT_CARD_GONE;
    } else {
        why = _start_card(c);
    }
    if (why == SD_FORMAT_WHY_NONE) {
        card_format_plan_t plan;
        *sectors = c->card->csd.capacity > 0 ? (uint32_t)c->card->csd.capacity : 0;
        if (c->card->csd.sector_size != 512 || !card_format_plan(*sectors, &plan)) {
            why = SD_FORMAT_BAD_SIZE;
        }
    }
    if (why != SD_FORMAT_WHY_NONE) _close(c);
    return why;
}

/* ---- looking ---- */

static void look_task(void* arg) {
    card_t card;
    uint32_t sectors = 0;
    sd_format_why_t why = _open(&card, false, &sectors);
    if (why == SD_FORMAT_WHY_NONE) _close(&card);
    _show(why == SD_FORMAT_WHY_NONE ? SD_FORMAT_FOUND : SD_FORMAT_REFUSED, why, sectors);
    portENTER_CRITICAL(&lock);
    looking = false;
    portEXIT_CRITICAL(&lock);
    vTaskDelete(NULL);
}

void sd_format_look(void) {
    portENTER_CRITICAL(&lock);
    bool start = !looking && formatter == NULL;
    if (start) {
        looking = true;
        view = (sd_format_view_t){ .state = SD_FORMAT_LOOKING };
    }
    portEXIT_CRITICAL(&lock);
    if (!start) return; // the task that is there answers
    if (xTaskCreatePinnedToCore(
            look_task, "SDFORMAT", FORMAT_STACK_BYTES, NULL, FORMAT_PRIORITY, NULL, 0
        ) == pdPASS) {
        return;
    }
    portENTER_CRITICAL(&lock);
    looking = false;
    portEXIT_CRITICAL(&lock);
    _show(SD_FORMAT_REFUSED, SD_FORMAT_NO_MEMORY, 0);
}

/* ---- formatting ---- */

static bool _read(void* ctx, uint8_t* data, uint32_t sector, uint32_t count) {
    sdmmc_card_t* card = ((card_t*)ctx)->card;
    if (card == NULL) return false;
    esp_err_t err = sdmmc_read_sectors(card, data, sector, count);
    if (err != ESP_OK) ESP_LOGE(TAG, "Reading at %u: %s", (unsigned)sector, esp_err_to_name(err));
    return err == ESP_OK;
}

static bool _write(void* ctx, const uint8_t* data, uint32_t sector, uint32_t count) {
    sdmmc_card_t* card = ((card_t*)ctx)->card;
    if (card == NULL) return false;
    esp_err_t err = sdmmc_write_sectors(card, data, sector, count);
    if (err != ESP_OK) ESP_LOGE(TAG, "Writing at %u: %s", (unsigned)sector, esp_err_to_name(err));
    return err == ESP_OK;
}

static uint32_t _now_ms(void* ctx) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

#if ESP_IDF_VERSION_MAJOR >= 6
// The card must say that erased sectors read as 0, which ESP-IDF 4.4 does not keep.
static bool _erases_to_zero(const card_t* c) {
    return !c->card->is_mmc && c->card->scr.erase_mem_state == 0;
}

static bool _erase(void* ctx, uint32_t sector, uint32_t count) {
    card_t* c = ctx;
    esp_err_t err = sdmmc_erase_sectors(c->card, sector, count, SDMMC_ERASE_ARG);
    if (err != ESP_OK) ESP_LOGW(TAG, "Erasing: %s", esp_err_to_name(err));
    // "It was observed that card requires re-init after erase operation" over SPI (sdmmc_cmd.h). If that
    // fails, the next write says so.
    int size = c->card->csd.capacity;
    _close(c);
    if (_start_card(c) != SD_FORMAT_WHY_NONE || c->card->csd.capacity != size) {
        ESP_LOGE(TAG, "The card does not start again after erasing");
        c->card = NULL; // not started, or another card: nothing more is asked of it
        return false;
    }
    return err == ESP_OK;
}
#endif

static void _progress(void* ctx, uint8_t percent) {
    portENTER_CRITICAL(&lock);
    view.percent = percent;
    portEXIT_CRITICAL(&lock);
}

static uint8_t* _work_buffer(size_t* len) {
    for (*len = WORK_BYTES_MAX; *len >= WORK_BYTES_MIN; *len /= 2) {
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < *len + HEAP_LEFT_BYTES) continue;
        uint8_t* work = heap_caps_malloc(*len, MALLOC_CAP_DMA);
        if (work != NULL) return work;
    }
    return NULL;
}

// One try. False: nothing was written, and `why` has the reason.
static bool _format(bool again, bool* ok, sd_format_why_t* why) {
    uint32_t sectors = 0;
    size_t work_len = 0;
    card_t card = { .slot = -1 };
    // The settings as they are in memory. Nothing can change them now (update mode).
    char* text = config_to_text(&Config);
    uint8_t* work = _work_buffer(&work_len);
    *why = text == NULL || work == NULL ? SD_FORMAT_NO_MEMORY : _open(&card, again, &sectors);
    bool begun = false;
    if (*why == SD_FORMAT_WHY_NONE) {
        _show(SD_FORMAT_RUNNING, SD_FORMAT_WHY_NONE, sectors);
        int64_t start_us = esp_timer_get_time();
#if ESP_IDF_VERSION_MAJOR >= 6
        int khz = card.card->real_freq_khz;
#else
        int khz = card.card->max_freq_khz;
#endif
        const card_format_media_t media = {
            .read = _read,
            .write = _write,
#if ESP_IDF_VERSION_MAJOR >= 6
            .erase = _erases_to_zero(&card) ? _erase : NULL,
#endif
            .progress = _progress,
            .now_ms = _now_ms,
            .ctx = &card,
            .sectors = sectors,
        };
        card_format_report_t report;
        card_format_result_t result =
            card_format_fat(&media, CONFIG_FILENAME, text, strlen(text), work, work_len, &report);
        *ok = result == CARD_FORMAT_OK;
        begun = result != CARD_FORMAT_SIZE && result != CARD_FORMAT_MEMORY && result != CARD_FORMAT_FALSE;
        if (result == CARD_FORMAT_FALSE) *why = SD_FORMAT_BAD_CARD;
        if (result == CARD_FORMAT_SIZE) *why = SD_FORMAT_BAD_SIZE;
        if (result == CARD_FORMAT_MEMORY) *why = SD_FORMAT_NO_MEMORY;
        ESP_LOGI(
            TAG, "Formatting %u sectors: result %d, %lld ms; zeros %s", (unsigned)sectors, (int)result,
            (long long)((esp_timer_get_time() - start_us) / 1000), report.zeros
        );
        ESP_LOGI(
            TAG, "check %u ms, erase %u, tables %u, folders and settings %u, sector 0 %u",
            (unsigned)report.check_ms, (unsigned)report.erase_ms, (unsigned)report.tables_ms,
            (unsigned)report.files_ms, (unsigned)report.end_ms
        );
        ESP_LOGI(
            TAG, "%u writes of %u sectors, %u skipped, %u bytes at most; bus %d kHz; stack: %u bytes never used",
            (unsigned)report.writes, (unsigned)report.written, (unsigned)report.skipped, (unsigned)work_len,
            khz, (unsigned)uxTaskGetStackHighWaterMark(NULL)
        );
        _close(&card);
    }
    heap_caps_free(work);
    free(text);
    return begun;
}

static void format_task(void* arg) {
    // What still waits for the card goes to the old one, should this end before it is erased. The lock of
    // the settings file is kept from here on.
    config_flush_for_restart(FLUSH_MS);
    sd_display_bus_writing(true); // the screen gets its turn between two card commands
    sd_display_bus_only_me(true);

    for (bool again = false;; again = true) {
        bool ok = false;
        sd_format_why_t why = SD_FORMAT_WHY_NONE;
        if (!_format(again, &ok, &why) && !again) {
            sd_display_bus_only_me(false);
            sd_display_bus_writing(false);
            config_restart_dropped();
            portENTER_CRITICAL(&lock);
            formatter = NULL;
            view = (sd_format_view_t){ .state = SD_FORMAT_REFUSED, .why = why };
            portEXIT_CRITICAL(&lock);
            vTaskDelete(NULL);
        }
        _show(ok ? SD_FORMAT_DONE : SD_FORMAT_FAILED, why, 0);
        // Until RETRY, or for good.
        do {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        } while (ok);
    }
}

void sd_format_start(void) {
    portENTER_CRITICAL(&lock);
    TaskHandle_t task = formatter;
    bool again = task != NULL && view.state == SD_FORMAT_FAILED;
    bool start = task == NULL && !looking;
    if (again || start) view = (sd_format_view_t){ .state = SD_FORMAT_RUNNING };
    portEXIT_CRITICAL(&lock);
    if (again) xTaskNotifyGive(task);
    if (!start) return;

    // Made on the main task, the only one that asks for it: `formatter` is set before anybody can ask again.
    TaskHandle_t made = NULL;
    if (xTaskCreatePinnedToCore(
            format_task, "SDFORMAT", FORMAT_STACK_BYTES, NULL, FORMAT_PRIORITY, &made, 0
        ) != pdPASS) {
        _show(SD_FORMAT_REFUSED, SD_FORMAT_NO_MEMORY, 0);
        return;
    }
    portENTER_CRITICAL(&lock);
    if (view.state != SD_FORMAT_REFUSED) formatter = made;
    portEXIT_CRITICAL(&lock);
}
