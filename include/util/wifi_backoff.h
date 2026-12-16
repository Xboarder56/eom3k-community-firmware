#ifndef __util__wifi_backoff_h
#define __util__wifi_backoff_h

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Pause before each further Wi-Fi connection attempt once the quick retries after a drop have
 * failed (wifi_manager.c): 5 s, doubling to at most 60 s, for as long as Wi-Fi is on. Each attempt
 * scans for the network, which takes radio time from Bluetooth when both are on, so the pauses
 * stay long. No dependencies, so the native tests build this file as it is.
 */
#define WIFI_BACKOFF_FIRST_MS 5000u
#define WIFI_BACKOFF_MAX_MS 60000u

/** The pause before attempt `step` (0 for the first one after the quick retries). */
uint32_t wifi_backoff_delay_ms(uint32_t step);

#ifdef __cplusplus
}
#endif

#endif
