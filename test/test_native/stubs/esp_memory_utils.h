#ifndef __native_stub_esp_memory_utils_h
#define __native_stub_esp_memory_utils_h

// Native-test stand-in: see README.md in this directory. The test says what lies in flash.
#include <stdbool.h>

bool esp_ptr_in_drom(const void* p);

#endif
