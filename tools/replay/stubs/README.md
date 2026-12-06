Host stand-ins for the headers `src/orgasm_control.c` includes that need the device: the hardware
layer, FreeRTOS, the WebSocket server, the UI and translations. Each declares only what the
control code calls; `host.c` supplies the functions. Everything else (the control sources, their
own headers, the settings list, the recording format) is the firmware's, used as it is. The
ESP-IDF stand-ins (`esp_log.h`, `esp_timer.h`, `esp_err.h`, `cJSON.h`) are the native tests'
(`test/test_native/stubs`).

`system/event_manager.h` is here for another reason: the firmware's header defines every event
name in each file that includes it and leaves the linker to merge them, which WebAssembly (the
web page's build) cannot do. The stand-in declares the names and `host.c` defines them once; they
are still the firmware's own list (`include/system/events.h`).
