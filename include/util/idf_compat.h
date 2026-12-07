/**
 * Small bridges between the ESP-IDF versions the firmware builds for: 4.4 (the release image,
 * env eom3k) and 6.1 (env eom3k-idf61, doc/IDF61.md). On ESP-IDF 4.4 this header defines nothing,
 * so the 4.4 image is unchanged.
 */
#pragma once

#include "esp_idf_version.h"
#include <stdio.h>

#if ESP_IDF_VERSION_MAJOR >= 6
// ESP-IDF 6 uses picolibc, which has none of newlib's integer-only printf variants.
#define asiprintf asprintf
#define sniprintf snprintf
#endif
