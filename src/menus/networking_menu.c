#include "assets/config_help.h"
#include "bluetooth_manager.h"
#include "config.h"
#include "menus/common.h"
#include "menus/index.h"
#include "system/phone_link.h"
#include "ui/input.h"
#include "ui/menu.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include "wifi_manager.h"
#include <esp_heap_caps.h>
#include <stdio.h>
#include "util/idf_compat.h"

#define WIFI_TIMEOUT_TICKS 1000

static void on_wifi_state_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (!final) return;
    bool connecting = false;

    if (!value) {
        wifi_manager_deinit();
    } else {
        wifi_manager_init(); // does nothing if Wi-Fi was started at boot
        // Without waiting (the main task must not block): the device connects in the background
        // and keeps trying; the web server starts once it has an address.
        if (Config.wifi_ssid[0] != '\0') {
            // Beside Bluetooth the join must leave enough for the rest, as at boot (src/main.c).
            bool room = !bluetooth_manager_is_running() ||
                        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >=
                            BLUETOOTH_WIFI_JOIN_HEAP + BLUETOOTH_REST_HEAP;
            esp_err_t err = room ? wifi_manager_start_connect(Config.wifi_ssid, Config.wifi_key)
                                 : ESP_ERR_NO_MEM;
            if (err == ESP_OK) {
                connecting = true;
            } else {
                // The toggle has already stored "on", but Wi-Fi could not start: say so and
                // don't save, as for Bluetooth.
                Config.wifi_on = false;
                if (err == ESP_ERR_NO_MEM) {
                    ui_toast("%s", _("WiFi off:\nlow memory."));
                } else {
                    ui_toast("%s", _("WiFi off:\nstart failed."));
                }
                ui_reenter_menu();
                return;
            }
        }
    }

    on_config_save(value, final, arg);
    if (connecting) ui_toast_append("%s", _("Connecting..."));
    ui_reenter_menu();
}

static void on_bluetooth_state_save(int value, int final, UI_INPUT_ARG_TYPE arg) {
    if (!final) return;

    if (!value) {
        // The toggle has already stored "off". Bluetooth is still on until deinit succeeds, so
        // say so meanwhile: a config save during the wait (a plugin can trigger one) must not
        // write "off" to the file if Bluetooth then stays on.
        Config.bt_on = true;

        // Disconnect accessories first. Losing the link is what stops an accessory that runs
        // patterns on its own: a plugin's disconnect handler runs only after the link is gone, so
        // it cannot write to the accessory any more. Bluetooth can only stop once no connection
        // is left (a plugin could still be calling NimBLE for one).
        if (bluetooth_manager_has_connections()) {
            menu_stop_before_wait(); // the wait blocks this task
        }
        bool stopped = menu_disconnect_accessories(); // shows why if not
        if (stopped && !bluetooth_manager_deinit()) {
            stopped = false;
            ui_toast("%s", _("Couldn't turn Bluetooth off. Try again."));
        }
        if (!stopped) {
            // Bluetooth stays on, and Config.bt_on says so; don't save.
            ui_reenter_menu();
            return;
        }
        Config.bt_on = false;
    } else if (!bluetooth_manager_start()) {
        // The toggle has already stored "on", but Bluetooth stayed off: say so and don't save, so
        // the setting matches what runs (and the next boot doesn't try again unasked).
        Config.bt_on = false;
        menu_toast_bluetooth_start_failed();
        ui_reenter_menu();
        return;
    }

    on_config_save(value, final, arg);
    ui_reenter_menu();
}

static void
on_connection_status(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    if (!Config.wifi_on) {
        ui_toast("%s", _("WiFi Not Enabled"));
    } else if (wifi_manager_get_status() == WIFI_MANAGER_CONNECTED) {
        ui_toast("%s\nIP: %s", _("WiFi Connected"), wifi_manager_get_local_ip());
    } else if (Config.wifi_ssid[0] != '\0') {
        // The saved network is out of reach (travelling), or its password has changed: the way
        // to another one, said where somebody would look and nowhere else. No message at a
        // start. One line: with Bluetooth's two below, the message still shows whole.
        ui_toast("%s\n%s", _("WiFi Not Connected"), _("Away? Use WiFi Setup"));
    } else {
        ui_toast("%s\n%s", _("WiFi Not Connected"), _("Use WiFi Setup."));
    }

    if (Config.bt_on) {
        ui_toast_append("%s", _("Bluetooth On"));
        if (phone_link_connected()) {
            ui_toast_append("%s", _("Phone connected"));
        } else if (phone_link_running()) {
            ui_toast_append("%s", _("Phone Link waiting"));
        }
    }
}

static void
on_wifi_disconnect(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    // Also right if the link has dropped since the row was drawn: the device stops trying.
    wifi_manager_disconnect();
    ui_toast("%s", _("Disconnected."));
}

static void
on_wifi_connect(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    if (wifi_manager_get_status() == WIFI_MANAGER_CONNECTED) {
        // The device got there by itself since the row was drawn.
        ui_toast(_("Connected!"));
    } else {
        // Connecting blocks this task (wifi_manager_connect_to_ap waits up to 30 s, then up to
        // WIFI_TIMEOUT_TICKS for the link).
        menu_stop_before_wait();
        char text[64];
        snprintf(text, sizeof(text), _("Connecting to %s..."), Config.wifi_ssid);
        menu_toast_wait(text);
        esp_err_t err = wifi_manager_connect_to_ap(Config.wifi_ssid, Config.wifi_key);

        if (err == ESP_OK) {
            int ticks_wait = 0;

            while (wifi_manager_get_status() != WIFI_MANAGER_CONNECTED &&
                   ticks_wait < WIFI_TIMEOUT_TICKS) {
                vTaskDelay(1);
                ticks_wait++;
                if (ticks_wait % 10 == 0) ui_toast_append(".");
            }

            if (wifi_manager_get_status() != WIFI_MANAGER_CONNECTED) {
                err = ticks_wait >= WIFI_TIMEOUT_TICKS ? ESP_ERR_WIFI_TIMEOUT
                                                       : ESP_ERR_WIFI_NOT_CONNECT;
            }
        }

        if (err == ESP_OK) {
            ui_toast(_("Connected!"));
            ui_reenter_menu();
        } else {
            const char* errstr = NULL;
            wifi_join_failure_t failure = wifi_manager_get_failure();

            // What an attempt found out first, also when the time ran out before the last one.
            if (failure == WIFI_JOIN_WRONG_PASSWORD) {
                errstr = _("Wrong password?");
            } else if (failure == WIFI_JOIN_NEEDS_PASSWORD) {
                errstr = _("The network needs a password.");
            } else if (failure == WIFI_JOIN_SECURITY) {
                errstr = _("Network has no WPA2 or WPA3.");
            } else if (failure == WIFI_JOIN_NOT_FOUND) {
                errstr = _("Network not found.");
            } else if (err == ESP_ERR_TIMEOUT || err == ESP_ERR_WIFI_TIMEOUT) {
                errstr = _("No connection yet, still trying.");
            } else if (err == ESP_ERR_WIFI_NOT_CONNECT) {
                errstr = _("WiFi connection unstable?");
            } else {
                errstr = esp_err_to_name(err);
            }

            if (failure == WIFI_JOIN_NOT_FOUND) {
                // Most likely somewhere else than the network is: the way to another one.
                ui_toast(_("Failed to connect:\n%s\n%s"), errstr, _("Away? Use WiFi Setup"));
            } else {
                ui_toast(_("Failed to connect:\n%s"), errstr);
            }
        }
    }
}

// The link comes and goes by itself: each time the row is drawn (ten times a second) its label is
// made to say what the row does now, and the row does what its label said last.
static void
on_render_wifi_row(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    ui_menu_item_t* row = (ui_menu_item_t*)item;
    bool connected = wifi_manager_get_status() == WIFI_MANAGER_CONNECTED;
    row->on_select = connected ? on_wifi_disconnect : on_wifi_connect;
    sniprintf(
        row->label, UI_MENU_TITLE_MAX, connected ? _("Disconnect from %s") : _("Connect to %s"),
        Config.wifi_ssid
    );
}

const ui_input_toggle_t BLUETOOTH_ON_INPUT = {
    ToggleInputValues("Enable Bluetooth", &Config.bt_on, on_bluetooth_state_save),
    .input.help = BT_ON_HELP,
};

const ui_input_toggle_t WIFI_ON_INPUT = {
    ToggleInputValues("Enable WiFi", &Config.wifi_on, on_wifi_state_save),
    .input.help = WIFI_ON_HELP,
};

// Read-only console commands for WebSocket clients (serialCmd). This menu and config.json are
// the only ways to change it: configSet and plugins are refused (config_schema_is_local_only).
static const ui_input_toggle_t REMOTE_CONSOLE_INPUT = {
    ToggleInputValues("Remote Console", &Config.remote_console_enabled, on_config_save),
    .input.help = REMOTE_CONSOLE_ENABLED_HELP,
};

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_item_t* bt_item = ui_menu_add_input(m, (ui_input_t*)&BLUETOOTH_ON_INPUT);
    ui_menu_item_t* wifi_item = ui_menu_add_input(m, (ui_input_t*)&WIFI_ON_INPUT);

    if (Config.wifi_on) {
        if (!Config.force_bt_coex && bt_item != NULL) {
            bt_item->on_select = NULL;
            bt_item->why_disabled = _("Turn WiFi off first.");
        }

        wifi_manager_status_t wifi_status = wifi_manager_get_status();

        if (Config.wifi_ssid[0] != '\0') {
            ui_menu_item_t* row = ui_menu_add_item(m, "", on_wifi_connect, NULL);
            if (row != NULL) {
                row->on_render = on_render_wifi_row;
                on_render_wifi_row(m, row, arg);
            }
        }

        if (wifi_status != WIFI_MANAGER_CONNECTED) {
#ifdef EOM_BETA
            ui_menu_add_item(m, _("Scan for Networks"), NULL, NULL);
#endif
        }
    }

    // The name and password from a phone or computer, over a network the device opens for it
    // (menus/wifi_setup_menu.c). Whatever the two switches say: it turns Bluetooth off for the
    // while, and Wi-Fi on once it has joined.
    ui_menu_add_item(m, _("WiFi Setup"), wifi_setup_menu_on_select, NULL);

    if (Config.bt_on) {
        if (!Config.force_bt_coex && wifi_item != NULL) {
            wifi_item->on_select = NULL;
            wifi_item->why_disabled = _("Turn Bluetooth off first.");
        }

        ui_menu_add_menu(m, &BLUETOOTH_SCAN_MENU);
        ui_menu_add_menu(m, &PHONE_LINK_MENU);
    }

    ui_menu_add_item(m, _("Connection Status"), on_connection_status, NULL);
    ui_menu_add_input(m, (ui_input_t*)&REMOTE_CONSOLE_INPUT);
    ui_menu_add_menu(m, &ACCESSORY_PORT_MENU);
    ui_menu_add_menu(m, &CONNECTED_ACCESSORIES_MENU);
}

DYNAMIC_MENU(NETWORKING_MENU, "Networking", on_open);