/* FreeRTOS on the host: one thread. Tasks are not started; delays return at once; mutexes are
 * always free. The renderer only draws, so nothing waits on another task. */
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host.h"
WEAK TickType_t xTaskGetTickCount(void) { return (TickType_t)(host_clock_us / 1000 / portTICK_PERIOD_MS); }
WEAK void vTaskDelay(TickType_t ticks) {}
WEAK BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char* name, uint32_t stack, void* arg, UBaseType_t prio, TaskHandle_t* out, BaseType_t core) { if (out) *out = NULL; return pdFALSE; }
WEAK uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks) { return 0; }
WEAK void xTaskNotifyGive(TaskHandle_t t) {}
WEAK void vTaskDelete(TaskHandle_t t) {}
WEAK UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t t) { return 1000; }
WEAK TaskHandle_t xTaskGetCurrentTaskHandle(void) { return (TaskHandle_t)1; }
WEAK SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* b) { return (SemaphoreHandle_t)b; }
WEAK BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t t) { return pdTRUE; }
WEAK BaseType_t xSemaphoreGive(SemaphoreHandle_t s) { return pdTRUE; }
