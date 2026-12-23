#include "system/diagnostics.h"

#include "esp_idf_version.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "polyfill.h"
#include "util/control_gap.h"
#include "util/cpu_use.h"
#include "util/reset_reason.h"

// uxTaskGetStackHighWaterMark() counts bytes only where a stack word is a byte, as on ESP-IDF.
_Static_assert(sizeof(StackType_t) == 1, "stack high-water marks are reported in bytes");

// reset_reason_name() knows these by number; fail the build if ESP-IDF numbers them otherwise.
_Static_assert(ESP_RST_UNKNOWN == 0 && ESP_RST_POWERON == 1 && ESP_RST_EXT == 2, "reset reasons");
_Static_assert(ESP_RST_SW == 3 && ESP_RST_PANIC == 4 && ESP_RST_INT_WDT == 5, "reset reasons");
_Static_assert(ESP_RST_TASK_WDT == 6 && ESP_RST_WDT == 7 && ESP_RST_DEEPSLEEP == 8, "reset reasons");
_Static_assert(ESP_RST_BROWNOUT == 9 && ESP_RST_SDIO == 10, "reset reasons");

const char* diagnostics_reset_reason(void) {
    // Read once at start-up by ESP-IDF; this only returns the stored value.
    return reset_reason_name((int)esp_reset_reason());
}

// Written by the main control task, read and reset by the WebSocket task.
static control_gap_t control_gap = CONTROL_GAP_INIT;
static portMUX_TYPE control_gap_lock = portMUX_INITIALIZER_UNLOCKED;

void diagnostics_control_step(uint32_t sample_ms) {
    // Only this task writes last_ms, so it may read it without the lock.
    if (control_gap.started && sample_ms == control_gap.last_ms) return;
    portENTER_CRITICAL(&control_gap_lock);
    control_gap_step(&control_gap, sample_ms);
    portEXIT_CRITICAL(&control_gap_lock);
}

void diagnostics_control_gap(uint32_t* max_gap_ms, uint32_t* max_at_ms) {
    portENTER_CRITICAL(&control_gap_lock);
    *max_gap_ms = control_gap.max_gap_ms;
    *max_at_ms = control_gap.max_at_ms;
    portEXIT_CRITICAL(&control_gap_lock);
}

// Written by the plugin task, read and reset by the WebSocket task. Under control_gap_lock too.
static control_gap_t plugin_gap = CONTROL_GAP_INIT;

// Written by the main task, read and reset by the WebSocket task. Under control_gap_lock too.
static cpu_use_t cpu_use = CPU_USE_INIT;

void diagnostics_control_gap_reset(void) {
    portENTER_CRITICAL(&control_gap_lock);
    control_gap_reset(&control_gap);
    control_gap_reset(&plugin_gap);
    cpu_use_reset(&cpu_use);
    portEXIT_CRITICAL(&control_gap_lock);
}

void diagnostics_plugin_pass(void) {
    uint32_t now = (uint32_t)millis();
    portENTER_CRITICAL(&control_gap_lock);
    // Not before the control loop's first step, so that the start-up does not count here either.
    // (A time of 0 would read as "no pass yet": the first step is never in the first millisecond.)
    if (control_gap.started) control_gap_step(&plugin_gap, now);
    portEXIT_CRITICAL(&control_gap_lock);
}

void diagnostics_plugin_gap(uint32_t* max_gap_ms, uint32_t* max_at_ms) {
    portENTER_CRITICAL(&control_gap_lock);
    *max_gap_ms = plugin_gap.max_gap_ms;
    *max_at_ms = plugin_gap.max_at_ms;
    portEXIT_CRITICAL(&control_gap_lock);
}

// Both tasks are static and never deleted, so a handle stays good once set.
static TaskHandle_t volatile main_task_handle = NULL;
static TaskHandle_t volatile plugin_task_handle = NULL;

void diagnostics_set_tasks(void* main_task, void* plugin_task) {
    main_task_handle = (TaskHandle_t)main_task;
    plugin_task_handle = (TaskHandle_t)plugin_task;
}

static int32_t _free_stack(TaskHandle_t task) {
    return task == NULL ? -1 : (int32_t)uxTaskGetStackHighWaterMark(task);
}

void diagnostics_stacks(int32_t* main_bytes, int32_t* plugin_bytes, int32_t* current_bytes) {
    *main_bytes = _free_stack(main_task_handle);
    *plugin_bytes = _free_stack(plugin_task_handle);
    *current_bytes = (int32_t)uxTaskGetStackHighWaterMark(NULL);
}

// The core a task is bound to: the one it was made for, or, for a task made for either core, the one
// its first float instruction ran on (the kernel then keeps it there and writes that core here).
static int8_t _core_of(TaskHandle_t task) {
#if ESP_IDF_VERSION_MAJOR >= 5
    BaseType_t core = xTaskGetCoreID(task);
#else
    BaseType_t core = xTaskGetAffinity(task);
#endif
    return core == 0 || core == 1 ? (int8_t)core : DIAGNOSTICS_CORE_ANY;
}

void diagnostics_cores(int8_t* main_core, int8_t* plugin_core, int8_t* current_core) {
    TaskHandle_t main_task = main_task_handle, plugin_task = plugin_task_handle;
    *main_core = main_task == NULL ? DIAGNOSTICS_CORE_NONE : _core_of(main_task);
    *plugin_core = plugin_task == NULL ? DIAGNOSTICS_CORE_NONE : _core_of(plugin_task);
    *current_core = _core_of(NULL);
}

// ESP-IDF 6.1 only: the 4.4 build does not count (sdkconfig.idf61).
#if configGENERATE_RUN_TIME_STATS && ESP_IDF_VERSION_MAJOR >= 6
static uint32_t _run_time(TaskHandle_t task) {
    TaskStatus_t status;
    // Without the stack's high-water mark (a walk over the stack) and the state (given instead).
    vTaskGetInfo(task, &status, pdFALSE, eReady);
    return (uint32_t)status.ulRunTimeCounter;
}

void diagnostics_cpu_sample(void) {
    TaskHandle_t main_task = main_task_handle, plugin_task = plugin_task_handle;
    if (main_task == NULL || plugin_task == NULL) return;
    uint32_t counts[CPU_USE_COUNT] = {
        [CPU_USE_CORE0] = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(0),
        [CPU_USE_CORE1] = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(1),
        [CPU_USE_MAIN] = _run_time(main_task),
        [CPU_USE_PLUGIN] = _run_time(plugin_task),
    };
    uint32_t now_us = (uint32_t)esp_timer_get_time(); // the clock the kernel counts with
    portENTER_CRITICAL(&control_gap_lock);
    cpu_use_sample(&cpu_use, now_us, counts);
    portEXIT_CRITICAL(&control_gap_lock);
}
#else
void diagnostics_cpu_sample(void) {}
#endif

bool diagnostics_cpu(cpu_use_t* out) {
    portENTER_CRITICAL(&control_gap_lock);
    *out = cpu_use;
    portEXIT_CRITICAL(&control_gap_lock);
    return out->valid;
}
