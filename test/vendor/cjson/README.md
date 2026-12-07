# cJSON 1.7.16 (for the native tests only)

`cJSON.c`, `cJSON.h` and `LICENSE` are cJSON 1.7.16 (MIT, Dave Gamble and cJSON contributors,
https://github.com/DaveGamble/cJSON), unchanged, as copied from the WebAssembly runtime submodule
(`components/wamr`, `test-tools/host-tool/external/cJSON`) the native tests used before it was
removed. Only `test/test_native/test_config_rename.c` includes it; the firmware uses ESP-IDF's cJSON.
