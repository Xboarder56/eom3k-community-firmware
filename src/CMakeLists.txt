# This file was automatically generated for projects
# without default 'CMakeLists.txt' file.

# CONFIGURE_DEPENDS re-runs the glob on every build, so an added source file is picked up
# without a clean build. ESP-IDF also reads this file in CMake script mode (to collect component
# requirements), where CONFIGURE_DEPENDS is an error, so leave it out there.
if(CMAKE_SCRIPT_MODE_FILE)
    FILE(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.*)
else()
    FILE(GLOB_RECURSE app_sources CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.*)
endif()

# The web UI page (doc/WebUI.md), built by bin/pio/web_ui.py before every build; also listed in
# platformio.ini (board_build.embed_files), which PlatformIO needs as well.
idf_component_register(SRCS ${app_sources}
                       EMBED_FILES ${CMAKE_SOURCE_DIR}/web/ui/build/index.html.gz)

# A crash stops the motor before the CPU halts (src/system/panic_motor_stop.c). The display's SPI
# queues, which nothing uses, are made short (src/system/spi_queue.c). Names and texts in flash are
# not copied into cJSON trees (src/util/json_const.c). How the HAL reaches the SD card is noted for
# Format SD Card (src/system/sd_format.c).
if(NOT CMAKE_SCRIPT_MODE_FILE)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler"
                          "-Wl,--wrap=spi_bus_add_device"
                          "-Wl,--wrap=sdspi_host_do_transaction"
                          "-Wl,--wrap=esp_vfs_fat_sdspi_mount"
                          "-Wl,--wrap=cJSON_AddItemToObject"
                          "-Wl,--wrap=cJSON_CreateString"
                          "-Wl,--wrap=cJSON_AddNullToObject"
                          "-Wl,--wrap=cJSON_AddTrueToObject"
                          "-Wl,--wrap=cJSON_AddBoolToObject"
                          "-Wl,--wrap=cJSON_AddNumberToObject"
                          "-Wl,--wrap=cJSON_AddStringToObject"
                          "-Wl,--wrap=cJSON_AddObjectToObject"
                          "-Wl,--wrap=cJSON_AddArrayToObject")
endif()
