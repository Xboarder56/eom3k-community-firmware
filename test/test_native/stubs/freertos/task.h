#ifndef __native_stub_freertos_task_h
#define __native_stub_freertos_task_h

// Native-test stand-in: see README.md in the directory above.
#include "freertos/FreeRTOS.h"

TickType_t xTaskGetTickCount(void);
void vTaskDelay(TickType_t ticks);

#endif
