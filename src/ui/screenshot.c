#include "ui/screenshot.h"
#include "data_logger.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "system/sd_writer.h"
#include "util/bmp_mono.h"
#include "util/wall_clock.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char* TAG = "ui:screenshot";

// The display's frame buffer: its size in 8x8 tiles; false without one.
static bool _frame_buffer(const uint8_t** fb, uint8_t* tw, uint8_t* th) {
    u8g2_t* display = eom_hal_get_display_ptr();
    if (display == NULL) return false;
    *fb = u8g2_GetBufferPtr(display);
    *tw = u8g2_GetBufferTileWidth(display);
    *th = u8g2_GetBufferTileHeight(display);
    return *fb != NULL && *tw > 0 && *th > 0;
}

static void _default_name(char* out, size_t len) {
    // As recordings are named: before the clock is set, a time of 1970 would come again at the next
    // start and replace this file.
    time_t t = time(NULL);
    struct tm tm;
    bool valid = wall_clock_epoch_valid((int64_t)t) && localtime_r(&t, &tm) != NULL;
    char name[48];
    wall_clock_screenshot_name(
        name, sizeof(name), valid ? &tm : NULL, data_logger_get_boot_number(),
        (uint32_t)(esp_timer_get_time() / 1000000)
    );
    snprintf(out, len, "%s/%s", eom_hal_get_sd_mount_point(), name);
}

// Write the BMP now, on the calling task, from a copy of the frame buffer. Bytes written, 0 on
// failure.
static size_t _save_now(const char* filename) {
    const uint8_t* fb;
    uint8_t tw, th;
    if (!_frame_buffer(&fb, &tw, &th)) return 0;
    size_t fb_len = (size_t)tw * th * 8;
    unsigned w = tw * 8u, h = th * 8u;
    size_t row_bytes = bmp_mono_row_bytes(w);
    uint8_t* copy = malloc(fb_len + row_bytes);
    if (copy == NULL) return 0;
    memcpy(copy, fb, fb_len);
    uint8_t* row = copy + fb_len;

    uint8_t header[BMP_MONO_HEADER_BYTES];
    bmp_mono_header(header, w, h);
    size_t written = 0;
    FILE* f = fopen(filename, "wb");
    bool ok = f != NULL && fwrite(header, 1, sizeof(header), f) == sizeof(header);
    if (ok) written = sizeof(header);
    for (unsigned r = 0; ok && r < h; r++) {
        bmp_mono_row(row, copy, tw, th, r);
        ok = fwrite(row, 1, row_bytes, f) == row_bytes;
        if (ok) written += row_bytes;
    }
    if (f != NULL) ok = fclose(f) == 0 && ok;
    free(copy);
    if (!ok) {
        ESP_LOGW(TAG, "Could not write screenshot %s", filename);
        return 0;
    }
    return written;
}

size_t ui_screenshot_save(const char* filename) {
    if (eom_hal_get_sd_size_bytes() <= 0) {
        ESP_LOGW(TAG, "No SD card inserted, this does nothing!");
        return 0;
    }

    if (filename != NULL) {
        ESP_LOGI(TAG, "Writing screenshot %s...", filename);
        return _save_now(filename);
    }

    // From the control loop (MENU+BACK): copy the frame buffer and let the SD writer's task write
    // the file, so the loop does not wait for the card.
    const uint8_t* fb;
    uint8_t tw, th;
    if (!_frame_buffer(&fb, &tw, &th)) return 0;
    char name[96];
    _default_name(name, sizeof(name));
    ESP_LOGI(TAG, "Queueing screenshot %s", name);
    bool queued =
        sd_writer_put_screenshot(name, fb, tw, th, "Screenshot saved.", "Screenshot failed.");
    return queued ? BMP_MONO_HEADER_BYTES + bmp_mono_row_bytes(tw * 8u) * th * 8u : 0;
}

size_t ui_screenshot_save_p(char* filename, size_t len) {
    _default_name(filename, len);
    return ui_screenshot_save(filename);
}
