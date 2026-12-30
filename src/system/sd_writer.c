#include "system/sd_writer.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "system/sd_card_watch.h"
#include "system/sd_display_bus.h"
#include "ui/toast.h"
#include "util/bmp_mono.h"
#include "util/file_replace.h"
#include "util/i18n.h"
#include "util/sd_jobs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char* TAG = "sd_writer";

enum {
    // fopen/fwrite/fclose/rename down the FAT and SD-over-SPI path, with a card error logged from
    // inside sdspi under the write: as the settings save (config_saver.c), about 3 KB at worst.
    // The screenshot adds a 62-byte header and a row of at most 32 bytes on the heap.
    WRITER_STACK_BYTES = 5120,
    // After the task could not be started (no memory): the next try, from sd_writer_poll.
    WRITER_RETRY_US = 1000000,
};

// Everything below is under `lock`.
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static sd_jobs_t queue;
static bool alive;   // the task exists (created and not yet ending)
static bool running; // a job is being written
static int64_t retry_us;
// The message of the last job that ended, for sd_writer_poll to show (English; translated there).
static const char* done_message;

static void _free_job(sd_job_t* job) {
    free(job->path);
    free(job->data);
    job->path = NULL;
    job->data = NULL;
}

static bool _write_screenshot(const sd_job_t* job) {
    unsigned w = job->tile_width * 8u, h = job->tile_height * 8u;
    size_t row_bytes = bmp_mono_row_bytes(w);
    uint8_t header[BMP_MONO_HEADER_BYTES];
    uint8_t* row = malloc(row_bytes);
    if (row == NULL) return false;

    FILE* f = fopen(job->path, "wb");
    bool ok = f != NULL;
    if (ok) {
        bmp_mono_header(header, w, h);
        ok = fwrite(header, 1, sizeof(header), f) == sizeof(header);
        for (unsigned r = 0; ok && r < h; r++) {
            bmp_mono_row(row, job->data, job->tile_width, job->tile_height, r);
            ok = fwrite(row, 1, row_bytes, f) == row_bytes;
        }
        ok = fclose(f) == 0 && ok;
        if (!ok) unlink(job->path);
    }
    free(row);
    return ok;
}

static void writer_task(void* arg) {
    for (;;) {
        sd_job_t job;
        portENTER_CRITICAL(&lock);
        bool have = sd_jobs_take(&queue, &job);
        if (have) {
            running = true;
        } else {
            // Nothing more to do: end. A job from now on starts a new task.
            alive = false;
        }
        portEXIT_CRITICAL(&lock);
        if (!have) break;

        int64_t start_us = esp_timer_get_time();
        bool ok;
        file_replace_result_t result = FILE_REPLACE_OK;
        sd_display_bus_writing(true); // the screen gets its turn between two card commands
        if (job.kind == SD_JOB_SCREENSHOT) {
            ok = _write_screenshot(&job);
        } else {
            result = file_replace_text(job.path, job.data, job.len);
            ok = result == FILE_REPLACE_OK;
        }
        sd_display_bus_writing(false);
        sd_card_watch_used(ok);
        if (job.kind == SD_JOB_SCREENSHOT) {
            ESP_LOGI(TAG, "Screenshot %s: %s", job.path, ok ? "saved" : "failed");
        } else if (!ok) {
            ESP_LOGE(TAG, "Saving %s: %s", job.path, file_replace_name(result));
        }
        ESP_LOGI(
            TAG, "Wrote %s (%u bytes) in %lld ms; stack: %u bytes never used", job.path, (unsigned)job.len,
            (long long)((esp_timer_get_time() - start_us) / 1000),
            (unsigned)uxTaskGetStackHighWaterMark(NULL)
        );
        const char* message = ok ? job.ok_message : job.fail_message;
        _free_job(&job);

        portENTER_CRITICAL(&lock);
        running = false;
        if (message != NULL) done_message = message;
        portEXIT_CRITICAL(&lock);
    }
    vTaskDelete(NULL);
}

// Start the task unless it runs. Not under the lock.
static void _start(void) {
    portENTER_CRITICAL(&lock);
    bool start = !alive && queue.count > 0;
    if (start) alive = true;
    portEXIT_CRITICAL(&lock);
    if (!start) return; // a running task takes the new job before it ends

    // Like the settings save and the recording's writer (SD_WRITER_PRIORITY).
    if (xTaskCreatePinnedToCore(
            writer_task, "SDWRITE", WRITER_STACK_BYTES, NULL, SD_WRITER_PRIORITY, NULL, 0
        ) != pdPASS) {
        portENTER_CRITICAL(&lock);
        alive = false;
        retry_us = esp_timer_get_time() + WRITER_RETRY_US;
        portEXIT_CRITICAL(&lock);
        ESP_LOGE(TAG, "Cannot start the SD writer (low memory); trying again");
    }
}

// Queue a job whose path and data are on the heap; frees them if it is refused.
static bool _put(sd_job_t* job) {
    if (job->path == NULL || job->data == NULL) {
        _free_job(job);
        return false;
    }
    sd_job_t replaced = { 0 };
    portENTER_CRITICAL(&lock);
    sd_jobs_put_t put = sd_jobs_put(&queue, job, &replaced);
    portEXIT_CRITICAL(&lock);

    if (put == SD_JOBS_FULL) {
        ESP_LOGW(TAG, "Queue full (the card is slow or gone): not saving %s", job->path);
        _free_job(job);
        return false;
    }
    if (put == SD_JOBS_REPLACED) _free_job(&replaced);
    _start();
    return true;
}

bool sd_writer_put_text(const char* path, const char* text, const char* fail_message) {
    if (path == NULL || text == NULL) return false;
    size_t len = strlen(text);
    sd_job_t job = {
        .kind = SD_JOB_TEXT,
        .path = strdup(path),
        .data = malloc(len + 1),
        .len = len,
        .fail_message = fail_message,
    };
    if (job.data != NULL) memcpy(job.data, text, len + 1);
    return _put(&job);
}

bool sd_writer_put_screenshot(
    const char* path, const uint8_t* frame_buffer, uint8_t tile_width, uint8_t tile_height,
    const char* ok_message, const char* fail_message
) {
    if (path == NULL || frame_buffer == NULL || tile_width == 0 || tile_height == 0) return false;
    size_t len = (size_t)tile_width * tile_height * 8;
    sd_job_t job = {
        .kind = SD_JOB_SCREENSHOT,
        .path = strdup(path),
        .data = malloc(len),
        .len = len,
        .tile_width = tile_width,
        .tile_height = tile_height,
        .ok_message = ok_message,
        .fail_message = fail_message,
    };
    if (job.data != NULL) memcpy(job.data, frame_buffer, len);
    return _put(&job);
}

void sd_writer_poll(void) {
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    const char* message = done_message;
    done_message = NULL;
    bool retry = queue.count > 0 && !alive && now >= retry_us;
    portEXIT_CRITICAL(&lock);
    if (message != NULL) ui_toast("%s", _(message));
    if (retry) _start();
}

static bool _wait_idle(uint32_t timeout_ms) {
    int64_t begin = esp_timer_get_time();
    for (;;) {
        portENTER_CRITICAL(&lock);
        bool idle = queue.count == 0 && !running;
        portEXIT_CRITICAL(&lock);
        if (idle) return true;
        if (esp_timer_get_time() - begin >= (int64_t)timeout_ms * 1000) return false;
        TickType_t ticks = pdMS_TO_TICKS(10);
        vTaskDelay(ticks > 0 ? ticks : 1);
    }
}

bool sd_writer_flush(uint32_t timeout_ms) {
    _start();
    sd_display_bus_hurry(true); // as config_saver_flush
    bool idle = _wait_idle(timeout_ms);
    sd_display_bus_hurry(false);
    return idle;
}
