#include "bluetooth_manager.h"
#include "drivers/plugin_driver.h"
#include "esp_log.h"
#include "menus/common.h"
#include "system/accessory_link.h"
#include "ui/menu.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "util/i18n.h"
#include <stdbool.h>
#include <string.h>

// Changed under ui_menu_lock(): once it is false, no late scan result gets into the list.
static bool _scanning = false;
static const char* TAG = "bluetooth_scan_menu";

static void update_scan_item(const ui_menu_t* m);

static void on_pair_start(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    if (m == NULL || item == NULL || item->arg == NULL) return;
    // The whole name can come in just now, from the Bluetooth task.
    ui_menu_lock();
    const peer_t listed = *(const peer_t*)item->arg;
    ui_menu_unlock();

    // Listed by a shortened name, and the whole one is not for any plugin.
    if (!plugin_driver_can_handle_name(listed.name)) {
        accessory_link_pair_toast(ACCESSORY_NO_DRIVER, 0);
        return;
    }

    // Refused at once: no reason to stop the motor for it.
    if (bluetooth_manager_phone_slot_only()) {
        accessory_link_pair_toast(ACCESSORY_PHONE_SLOT, 0);
        return;
    }

    // Each attempt connects a fresh peer; the item keeps its own copy, which only the menu frees
    // (item->freer). The attempt's peer must outlive the menu: NimBLE stores it as the GAP
    // callback arg, and the driver instance references it via ble_conn_ctx_t. The item never points at
    // it, so selecting the item again after any outcome only reads the menu's copy.
    peer_t* peer = accessory_link_peer(&listed.addr, listed.name);
    if (peer == NULL) {
        accessory_link_pair_toast(ACCESSORY_FAILED, 0);
        return;
    }

    // Connecting blocks this task (up to HTTP_REQUEST_MAX_MS for an HTTPS request, then about 30 s
    // for the link and its services).
    menu_stop_before_wait();
    menu_toast_wait(_("Connecting..."));

    ui_menu_lock();
    _scanning = false;
    update_scan_item(m);
    ui_menu_unlock();

    int error;
    accessory_code_t result = accessory_link_pair(peer, &error);
    accessory_link_pair_toast(result, error);
    // TODO: open bt devices menu
    if (result == ACCESSORY_CONNECTED) ui_close_menu();
}

// What the list has for this address already, or NULL. Under ui_menu_lock().
static peer_t* find_listed(const ui_menu_t* m, const ble_addr_t* addr) {
    for (const ui_menu_item_node_t* node = m->dynamic_items->first; node != NULL; node = node->next) {
        if (node->item == NULL || node->item->on_select != on_pair_start) continue;
        peer_t* listed = (peer_t*)node->item->arg;
        if (listed != NULL && ble_addr_cmp(&listed->addr, addr) == 0) return listed;
    }
    return NULL;
}

// Main task, before a row is drawn: its name as it is now. The Bluetooth task never writes a label itself,
// which may be on its way to the screen.
static void show_name(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    ui_menu_lock();
    strlcpy(((ui_menu_item_t*)item)->label, ((const peer_t*)item->arg)->name, UI_MENU_TITLE_MAX);
    ui_menu_unlock();
}

// Runs on the Bluetooth task, also for a moment after the scan was stopped.
static void on_scan_result(peer_t* peer, void* arg) {
    const ui_menu_t* m = (const ui_menu_t*)arg;

    // Pre-filter: only surface devices that at least one loaded ble_driver can claim.
    // This avoids cluttering the list with unpairable devices.
    bool wanted = plugin_driver_can_handle_name(peer->name);

    // A device is heard twice, in its advertisement and its scan response. A whole name replaces the
    // shortened one of its row, also one that no driver claims: only the main task takes rows away, so
    // the row stays, and choosing it says that there is no driver.
    if (!peer->name_shortened) {
        ui_menu_lock();
        peer_t* listed = _scanning ? find_listed(m, &peer->addr) : NULL;
        if (listed != NULL && listed->name_shortened) {
            memcpy(listed->name, peer->name, sizeof(listed->name));
            listed->name_shortened = false;
        }
        ui_menu_unlock();
    }

    if (!wanted) {
        ESP_LOGD(TAG, "Scan: skipping '%s' (no matching driver)", peer->name);
        return;
    }

    peer_t* peer_cpy = (peer_t*)malloc(sizeof(peer_t));
    if (peer_cpy == NULL) return;

    memcpy(peer_cpy, peer, sizeof(peer_t));

    ui_menu_lock();
    ui_menu_item_t* item = NULL;
    if (_scanning && find_listed(m, &peer->addr) == NULL) {
        item = ui_menu_add_item(m, peer->name, on_pair_start, peer_cpy);
        if (item != NULL) {
            item->freer = free;
            item->on_render = show_name;
        }
    }
    ui_menu_unlock();
    if (item == NULL) free(peer_cpy);
}

static void on_scan_start(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    ui_menu_lock();
    _scanning = true;
    ui_menu_clear(m);
    update_scan_item(m);
    ui_menu_unlock();
    accessory_link_menu_search(on_scan_result, (void*)m);
}

static void on_scan_stop(const ui_menu_t* m, const ui_menu_item_t* item, UI_MENU_ARG_TYPE arg) {
    ui_menu_lock();
    _scanning = false;
    update_scan_item(m);
    ui_menu_unlock();
    accessory_link_menu_search_stop();
}

static const ui_menu_item_t scan_start_item = {
    StaticMenuItemValues("Start Scan...", on_scan_start, NULL),
    .select_str = "START",
};

static const ui_menu_item_t scan_stop_item = {
    StaticMenuItemValues("Scanning for Devices...", on_scan_stop, NULL),
    .select_str = "STOP",
};

static void update_scan_item(const ui_menu_t* m) {
    if (!_scanning) {
        ui_menu_replace_item_at(m, 0, &scan_start_item);
    } else {
        ui_menu_replace_item_at(m, 0, &scan_stop_item);
    }
}

static void on_open(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    _scanning = false;
    ui_menu_add_node(m, &scan_start_item, NULL);
    bluetooth_manager_start_advertising();
}

static void on_close(const ui_menu_t* m, UI_MENU_ARG_TYPE arg) {
    ui_menu_lock();
    _scanning = false;
    ui_menu_unlock();
    accessory_link_menu_search_stop();
    bluetooth_manager_stop_advertising();
}

DYNAMIC_MENU_BASE(BLUETOOTH_SCAN_MENU, "Scan for Devices", on_open, .on_close = on_close);