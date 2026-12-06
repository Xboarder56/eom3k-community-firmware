#pragma once
/* FreeRTOS types and macros, for the host (stubs/freertos.c). */
#include <stdint.h>
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(l) ((void)(l))
#define portEXIT_CRITICAL(l) ((void)(l))
#define taskENTER_CRITICAL(l) ((void)(l))
#define taskEXIT_CRITICAL(l) ((void)(l))
#define portMAX_DELAY 0xffffffffu
#define portTICK_PERIOD_MS 10
#define portTICK_RATE_MS portTICK_PERIOD_MS
#define configTICK_RATE_HZ 100
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdFAIL 0
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint8_t StackType_t;
#define pdMS_TO_TICKS(ms) ((TickType_t)((ms) / portTICK_PERIOD_MS))
#define tskIDLE_PRIORITY 0
#define tskNO_AFFINITY 0x7fffffff
