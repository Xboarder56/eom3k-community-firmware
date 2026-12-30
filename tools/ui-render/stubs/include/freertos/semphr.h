#pragma once
#include "freertos/FreeRTOS.h"
typedef void* SemaphoreHandle_t;
typedef struct { int unused; } StaticSemaphore_t;
#define xSemaphoreCreateMutex() ((SemaphoreHandle_t)1)
#define xSemaphoreCreateBinary() ((SemaphoreHandle_t)1)
#define xSemaphoreCreateRecursiveMutex() ((SemaphoreHandle_t)1)
#define xSemaphoreTakeRecursive(s, t) xSemaphoreTake(s, t)
#define xSemaphoreGiveRecursive(s) xSemaphoreGive(s)
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* b);
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t t);
BaseType_t xSemaphoreGive(SemaphoreHandle_t s);
void* xSemaphoreGetMutexHolder(SemaphoreHandle_t s);
#define vSemaphoreDelete(s) ((void)(s))
