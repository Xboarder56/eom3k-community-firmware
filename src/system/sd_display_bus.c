#include "system/sd_display_bus.h"
#include "driver/sdspi_host.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

enum {
    // The longest pause of a background writer for the screen, in ticks of 10 ms. The main loop comes
    // round to a waiting frame in one or two; with 2 or 3 here it often just missed the pause.
    ROOM_TICKS = 4,
    // After a pause, whether the frame came or not, a writer works on for this long before the next: a save
    // takes about a third longer, and at most 1.8 times as long plus one pause, however slow the main loop.
    WORK_TICKS = 5,
    // How long the screen waits, at most, for a command of anybody else: one card read, as a rule.
    WAIT_TICKS = 2,
};

static StaticSemaphore_t lock_buffer;
static SemaphoreHandle_t lock = NULL;
// Whether the last command to the card was a background writer's.
static volatile bool writer_has_it = false;
// The screen found the bus taken and has something to send.
static volatile bool screen_waits = false;
// How many wait for the card or for a writer just now (sd_display_bus_hurry).
static int hurried = 0;
// The end of the last pause.
static volatile TickType_t works_since = 0;
// This task writes in the background. Each task has its own, gone with the task.
static __thread bool background = false;

void sd_display_bus_init(void) {
    if (lock == NULL) lock = xSemaphoreCreateMutexStatic(&lock_buffer);
}

bool sd_display_bus_try_lock_for_display(void) {
    if (lock == NULL) return true;
    // Never for a background writer: it pauses for the screen, and its commands can be long. Nobody else
    // pauses, and a client that reads a recording could keep the screen out for seconds.
    bool taken = xSemaphoreTake(lock, writer_has_it ? 0 : WAIT_TICKS) == pdTRUE;
    screen_waits = !taken;
    return taken;
}

void sd_display_bus_unlock_display(void) {
    if (lock != NULL) xSemaphoreGive(lock);
}

void sd_display_bus_background_writer(void) {
    background = true;
}

void sd_display_bus_hurry(bool begins) {
    __atomic_add_fetch(&hurried, begins ? 1 : -1, __ATOMIC_ACQ_REL);
}

// Nobody waits for what this task does: no client and no restart, and no task of a higher priority for a
// lock it holds, such as the file system's (that task lends it its priority until the lock is given back).
static bool _nobody_waits(void) {
    return __atomic_load_n(&hurried, __ATOMIC_ACQUIRE) == 0 &&
           uxTaskPriorityGet(NULL) == tskIDLE_PRIORITY;
}

// On a background writer, between two commands to the card. Looks again at every tick: whoever comes to
// wait for the writer meanwhile waits one tick for this at most.
static void _make_room(void) {
    if (!screen_waits || xTaskGetTickCount() - works_since < WORK_TICKS || !_nobody_waits()) return;
    int ticks = 0;
    while (screen_waits && ticks++ < ROOM_TICKS && _nobody_waits()) vTaskDelay(1);
    // Not again until the main loop has tried again: it may be waiting for the card itself.
    screen_waits = false;
    works_since = xTaskGetTickCount();
}

esp_err_t __real_sdspi_host_do_transaction(sdspi_dev_handle_t handle, sdmmc_command_t* command);

// Every command to the card, whoever sends it (linked with --wrap, src/CMakeLists.txt).
esp_err_t __wrap_sdspi_host_do_transaction(sdspi_dev_handle_t handle, sdmmc_command_t* command) {
    // The card's own start, in eom_hal_init().
    if (lock == NULL) return __real_sdspi_host_do_transaction(handle, command);

    xSemaphoreTake(lock, portMAX_DELAY);
    writer_has_it = background;
    esp_err_t err = __real_sdspi_host_do_transaction(handle, command);
    xSemaphoreGive(lock);

    if (background) _make_room();
    return err;
}
