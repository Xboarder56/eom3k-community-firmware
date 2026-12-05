#ifndef __esp_timer_h
#define __esp_timer_h
// Native tests: the clock is the test's (test_detection.c).
#include <stdint.h>
int64_t esp_timer_get_time(void);
#endif
