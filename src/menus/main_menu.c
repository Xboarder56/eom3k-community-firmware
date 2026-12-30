#include "config.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#if ESP_IDF_VERSION_MAJOR >= 5
#include "esp_mac.h"
#else
#include "esp_system.h"
#endif
#include "menus/index.h"
#include "system/sd_format.h"
#include "ui/menu.h"
#include "ui/toast.h"
#include "util/i18n.h"
#include "version.h"
#include "wifi_manager.h"
#include <string.h>

static const char* TAG = "main_menu";

// todo: probably we can statically allocate this whole menu but right now let's just do a dynamic
// allocator

// The address of the web page, and what a router lists the device by. Two of the four lines a message
// shows at once; a test build's "Build" comes below them, by the knob.
static void add_network(void) {
    bool connected = wifi_manager_get_status() == WIFI_MANAGER_CONNECTED;
    ui_toast_append("IP: %s", connected ? wifi_manager_get_local_ip() : _("not connected"));

    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return;
    // The MAC address, as routers write it. With a word before it, it would not fit on one line (20 characters).
    ui_toast_append("%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static void on_info(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE menu_arg) {
    const char* serial = eom_hal_get_device_serial_const();

    if (EOM_VERSION_VALID) {
        // Display structured fields from the parsed semver.
        // "Ver" shows MAJOR.MINOR.PATCH[-prerelease] without build metadata.
        // "Build" shows the build metadata (commit SHA + branch) when present.
        char ver_core[60] = { 0 };
        if (EOM_PARSED_VERSION.prerelease != NULL) {
            snprintf(
                ver_core,
                sizeof(ver_core),
                "%d.%d.%d-%s",
                EOM_PARSED_VERSION.major,
                EOM_PARSED_VERSION.minor,
                EOM_PARSED_VERSION.patch,
                EOM_PARSED_VERSION.prerelease
            );
        } else {
            snprintf(
                ver_core,
                sizeof(ver_core),
                "%d.%d.%d",
                EOM_PARSED_VERSION.major,
                EOM_PARSED_VERSION.minor,
                EOM_PARSED_VERSION.patch
            );
        }

        ui_toast("S/N: %s\nVer: %s", serial, ver_core);
        add_network();

        if (EOM_PARSED_VERSION.metadata != NULL) {
            ui_toast_append("Build: %s", EOM_PARSED_VERSION.metadata);
        }
    } else {
        // Fallback: version string is not valid SemVer (e.g. a non-standard internal build).
        ui_toast("S/N: %s\nVer: %s", serial, EOM_VERSION);
        add_network();
    }
}

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_add_menu(m, &EDGING_SETTINGS_MENU);
    ui_menu_add_menu(m, &ORGASM_SETTINGS_MENU);
    ui_menu_add_menu(m, &UI_SETTINGS_MENU);
#ifdef EOM_BETA
    ui_menu_add_menu(m, &USER_PROFILES_MENU);
#endif
    ui_menu_add_menu(m, &PLUGIN_SETTINGS_MENU);
    ui_menu_add_menu(m, &NETWORKING_MENU);
    ui_menu_add_menu(m, &UPDATE_MENU);
    ui_menu_add_item(m, _("System Info"), on_info, NULL);
    // Last: nobody comes by it on the way to something else.
    if (sd_format_possible()) {
        ui_menu_add_item(m, _("Format SD Card"), sd_format_menu_on_select, NULL);
    }
}

DYNAMIC_MENU(MAIN_MENU, "Main Menu", on_open);
