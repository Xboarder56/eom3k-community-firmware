#include "system/sd_display_bus.h"
#include "driver/sdspi_host.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

enum {
    // The longest pause of a background writer for the screen, in ticks of 10 ms; it ends as soon as the
    // frame is out. The main loop comes round to it in one or two; with 2 or 3 here it often just missed it.
    ROOM_TICKS = 4,
    // After a pause, whether the frame came or not, a writer works on for this long before the next: a save
    // takes about a fifth longer, and at most 1.8 times as long plus one pause, however slow the main loop.
    WORK_TICKS = 5,
    // How long the screen waits for a card command while no background writer has a file under way.
    WAIT_TICKS = 2,
    // How long one background writer waits for another before that one no longer pauses for the screen.
    PATIENCE_MS = 1000,
    // After a command of 0.1 s (a few ms on a normal card) there are no pauses for 20 s: a recording's rows wait in
    // memory, and a slow card leaves no time. Not only right after it: a short status command follows each write.
    SLOW_TICKS = 10,
    SLOW_FOR_TICKS = 2000,
};

static StaticSemaphore_t lock_buffer;
static SemaphoreHandle_t lock = NULL;
// The screen found the bus taken and has something to send.
static volatile bool screen_waits = false;
// One background writer at a time has a file under way: its task, or NULL.
static StaticSemaphore_t writing_buffer;
static SemaphoreHandle_t writing = NULL;
static volatile TaskHandle_t writer = NULL;
// The only task whose commands reach the card, or NULL: all do (sd_display_bus_only_me).
static volatile TaskHandle_t only = NULL;
// How many wait for the card or for the writer just now (sd_display_bus_hurry).
static int hurried = 0;
// The writer pauses, and the screen has had its turn meanwhile. And the end of the last pause.
static volatile bool pausing = false;
static StaticSemaphore_t screen_done_buffer;
static SemaphoreHandle_t screen_done = NULL;
static volatile TickType_t works_since = 0;
// The last command that took SLOW_TICKS (none at the start).
static volatile TickType_t slow_at = (TickType_t)-SLOW_FOR_TICKS;

static bool _slow_card(void) {
    if (only != NULL) return false; // no recording runs beside it
    return xTaskGetTickCount() - slow_at < SLOW_FOR_TICKS;
}

void sd_display_bus_init(void) {
    if (lock != NULL) return;
    writing = xSemaphoreCreateMutexStatic(&writing_buffer);
    screen_done = xSemaphoreCreateBinaryStatic(&screen_done_buffer);
    lock = xSemaphoreCreateMutexStatic(&lock_buffer);
}

bool sd_display_bus_try_lock_for_display(void) {
    if (lock == NULL) return true;
    // While a background writer has a file under way, only a try: it pauses for the screen, and commands to
    // the card can be long then (on a slow card not even that). At other times nobody pauses, and a client
    // that reads a recording could keep the screen out for seconds: then it waits, for one card read as a rule.
    bool taken = false;
    if (writer == NULL) {
        taken = xSemaphoreTake(lock, WAIT_TICKS) == pdTRUE;
    } else if (!_slow_card()) {
        taken = xSemaphoreTake(lock, 0) == pdTRUE;
    }
    screen_waits = !taken;
    return taken;
}

void sd_display_bus_unlock_display(void) {
    if (lock == NULL) return;
    xSemaphoreGive(lock);
    if (pausing) xSemaphoreGive(screen_done);
}

void sd_display_bus_writing(bool begins) {
    if (writing == NULL) return;
    if (!begins) {
        writer = NULL;
        xSemaphoreGive(writing);
        return;
    }
    // A whole file at a time: a card is slow at every change from one to the other. A recording's rows wait
    // in memory for a settings save meanwhile, for a few seconds at most (data_logger.c, WRITER_RING_ROWS).
    if (xSemaphoreTake(writing, pdMS_TO_TICKS(PATIENCE_MS)) != pdTRUE) {
        sd_display_bus_hurry(true);
        xSemaphoreTake(writing, portMAX_DELAY);
        sd_display_bus_hurry(false);
    }
    writer = xTaskGetCurrentTaskHandle();
}

void sd_display_bus_only_me(bool begins) {
    if (lock == NULL) return;
    // Under the lock: a command of another task that is on its way ends first.
    xSemaphoreTake(lock, portMAX_DELAY);
    only = begins ? xTaskGetCurrentTaskHandle() : NULL;
    xSemaphoreGive(lock);
}

static bool _shut_out(void) {
    TaskHandle_t one = only;
    return one != NULL && one != xTaskGetCurrentTaskHandle();
}

void sd_display_bus_hurry(bool begins) {
    __atomic_add_fetch(&hurried, begins ? 1 : -1, __ATOMIC_ACQ_REL);
}

// Nobody waits for what this task does: no client, no restart and no other writer, and no task of a higher
// priority for a lock it holds, such as the file system's (that task lends it its priority until then).
// The main task has the same priority and lends none: while it waits for the file system itself, one pause of
// ROOM_TICKS can be made for nothing. It asks for no other meanwhile (_make_room).
static bool _nobody_waits(void) {
    if (only != NULL) return true;
    return __atomic_load_n(&hurried, __ATOMIC_ACQUIRE) == 0 &&
           uxTaskPriorityGet(NULL) == SD_WRITER_PRIORITY;
}

// On the background writer, between two commands to the card. Looks again at every tick: whoever comes to
// wait for the writer meanwhile waits one tick for this at most.
static void _make_room(void) {
    if (!screen_waits || xTaskGetTickCount() - works_since < WORK_TICKS || !_nobody_waits()) return;
    if (_slow_card()) return;
    xSemaphoreTake(screen_done, 0); // one that came after the last pause had ended
    pausing = true;
    for (int i = 0; i < ROOM_TICKS && screen_waits && _nobody_waits(); i++) {
        if (xSemaphoreTake(screen_done, 1) == pdTRUE) break;
    }
    pausing = false;
    // Not again until the main loop has tried again: it may be waiting for the card itself.
    screen_waits = false;
    works_since = xTaskGetTickCount();
}

esp_err_t __real_sdspi_host_do_transaction(sdspi_dev_handle_t handle, sdmmc_command_t* command);

// Every command to the card, whoever sends it (linked with --wrap, src/CMakeLists.txt).
esp_err_t __wrap_sdspi_host_do_transaction(sdspi_dev_handle_t handle, sdmmc_command_t* command) {
    // The card's own start, in eom_hal_init().
    if (lock == NULL) return __real_sdspi_host_do_transaction(handle, command);

    if (_shut_out()) return ESP_ERR_INVALID_STATE; // without waiting for the lock
    xSemaphoreTake(lock, portMAX_DELAY);
    if (_shut_out()) {
        xSemaphoreGive(lock);
        return ESP_ERR_INVALID_STATE;
    }
    TickType_t began = xTaskGetTickCount();
    esp_err_t err = __real_sdspi_host_do_transaction(handle, command);
    TickType_t now = xTaskGetTickCount();
    if (now - began >= SLOW_TICKS) slow_at = now;
    xSemaphoreGive(lock);

    if (writer == xTaskGetCurrentTaskHandle()) {
        // The driver asks a busy card again and again without sleeping, for up to 5 s: the idle task of this
        // core, and with it the task watchdog, gets its turn after each long command.
        if (now - began >= SLOW_TICKS) vTaskDelay(1);
        _make_room();
    }
    return err;
}
