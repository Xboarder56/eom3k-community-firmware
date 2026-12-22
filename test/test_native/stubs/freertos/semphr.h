#ifndef __native_stub_freertos_semphr_h
#define __native_stub_freertos_semphr_h

// Native-test stand-in: see README.md in the directory above.
#include "freertos/FreeRTOS.h"

typedef void* SemaphoreHandle_t;
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks);
int xSemaphoreGive(SemaphoreHandle_t mutex);

#endif
