cmake_minimum_required(VERSION 3.16.0)

# Test builds (CI, tools/dev_version.py) set EOM_VERSION. Give ESP-IDF the same version so the app
# descriptor in the image (boot log "App version", the SD-card update list) matches the firmware's
# own version instead of `git describe`. Without EOM_VERSION, ESP-IDF uses `git describe` as before.
if(DEFINED ENV{EOM_VERSION})
    set(PROJECT_VER "$ENV{EOM_VERSION}")
    # esp_app_desc_t.version holds 31 characters; never let one be cut short silently.
    string(LENGTH "${PROJECT_VER}" project_ver_length)
    if(project_ver_length GREATER 31)
        message(FATAL_ERROR "EOM_VERSION '${PROJECT_VER}' is ${project_ver_length} characters; "
                            "the app descriptor holds 31.")
    endif()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# ESP-IDF 6 (the eom3k-idf61 env, doc/IDF61.md): ESP-IDF no longer ships cJSON and mDNS; the
# component in components-idf6 fetches them from the component registry. Its own lock file keeps
# dependencies.lock (ESP-IDF 4.4) as it is. An ESP-IDF 4.4 build skips all of this.
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/components-idf6")
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.idf61.lock")
endif()

project(edge-o-matic-3000)

# ESP-IDF's FAT driver keeps two path buffers of FILENAME_MAX + 3 bytes for as long as the card is
# mounted; the C library's FILENAME_MAX is 1024. 300 holds the longest name FAT has (255) in the root
# folder or a plugin's, and the firmware's own paths are at most 128: 1.4 KB more free memory. (The
# header takes a value set from outside; ESP-IDF 4.4's does not.)
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    idf_component_get_property(fatfs_lib fatfs COMPONENT_LIB)
    target_compile_definitions(${fatfs_lib} PRIVATE FILENAME_MAX=300)
endif()

# PSA Crypto (mbedTLS 4) keeps 44 bytes for each of 32 stored keys from boot on: 1.4 KB. Stored keys are
# ones that outlive a restart; nothing here has any (Wi-Fi, Bluetooth, TLS and plugins import theirs
# as temporary keys, which have a table of their own that grows as needed). 2 instead of 32.
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    target_compile_definitions(tfpsacrypto PRIVATE MBEDTLS_PSA_KEY_SLOT_COUNT=2)
endif()

# Our lwIP options (port/lwip/lwipopts.h) before ESP-IDF's, for lwIP and everything that uses it.
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    idf_component_get_property(lwip_lib lwip COMPONENT_LIB)
    target_include_directories(${lwip_lib} BEFORE PUBLIC "${CMAKE_CURRENT_LIST_DIR}/port/lwip")
endif()
