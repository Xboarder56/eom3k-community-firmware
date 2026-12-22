#ifndef __native_stub_esp_err_h
#define __native_stub_esp_err_h

// Native-test stand-in: see README.md in this directory.
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#ifndef ESP_ERR_INVALID_ARG
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#endif

#endif
