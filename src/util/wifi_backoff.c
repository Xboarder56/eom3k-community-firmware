#include "util/wifi_backoff.h"

uint32_t wifi_backoff_delay_ms(uint32_t step) {
    uint32_t delay = WIFI_BACKOFF_FIRST_MS;
    for (uint32_t i = 0; i < step && delay < WIFI_BACKOFF_MAX_MS; i++) {
        delay *= 2;
    }
    return delay < WIFI_BACKOFF_MAX_MS ? delay : WIFI_BACKOFF_MAX_MS;
}
