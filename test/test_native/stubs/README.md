Minimal stand-ins for ESP-IDF headers, so that a native test can include `src/config.c` (the list
of settings) without the framework. They declare only what `include/config_defs.h` names; the
test that includes the source file supplies the few functions it needs. On the include path of
the `native` environment only (`platformio.ini`).

`eom-hal.h`, `esp_random.h` and `freertos/FreeRTOS.h` are the same for `src/system/motor_output.c` and
`src/orgasm_control.c`: the motor's and the sensor's one call, and a lock that counts how often it is
held.
