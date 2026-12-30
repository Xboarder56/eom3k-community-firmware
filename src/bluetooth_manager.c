#include "bluetooth_manager.h"
#include "config.h"
#include "console/console.h"
#include "drivers/plugin_driver.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_nimble_hci.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "assets/icons.h"
#include "ui/graphics.h"
#include "system/http_server.h"
#include "system/phone_link.h"
#include "system/phone_link_ble.h"
#include "util/ble_links.h"
#include "util/phone_policy.h"
#include "wifi_manager.h"
#include <string.h>

static const char* TAG = "bluetooth_manager";
static bluetooth_manager_scan_callback_t _scan_callback;
static void* _scan_arg;
static SemaphoreHandle_t _ble_connect_sem;
// Changed only from the main task (boot, Networking menu, Update menu).
static bool _running;
static bluetooth_manager_start_error_t _start_error;
// Outcome of the current connection attempt, written by the GAP event handler (NimBLE host task)
// just before it signals _ble_connect_sem.
static volatile int _connect_status;
// Which connection attempt is awaited, which links are up and which ended links the plugin task
// has still to release (util/ble_links.h explains the bookkeeping). "Connected" means any of the
// three, from the moment an attempt is submitted until the plugin task has freed the peer, and a
// peer counts even when no plugin has claimed it. Every access is under connection_lock.
static portMUX_TYPE connection_lock = portMUX_INITIALIZER_UNLOCKED;
static ble_links_t links;

_Static_assert(
    BLE_LINKS_MAX >= CONFIG_BT_NIMBLE_MAX_CONNECTIONS, "ble_links_t holds every link of the stack"
);

bool bluetooth_manager_has_connections(void) {
    portENTER_CRITICAL(&connection_lock);
    bool active = ble_links_any(&links);
    portEXIT_CRITICAL(&connection_lock);
    // A phone's link (Phone Link) counts as well: Bluetooth is not stopped under it.
    return active || phone_link_conn_handle() != BLE_HS_CONN_HANDLE_NONE;
}

unsigned bluetooth_manager_toy_links(void) {
    portENTER_CRITICAL(&connection_lock);
    unsigned up = links.up_count;
    portEXIT_CRITICAL(&connection_lock);
    return up;
}

// The pairing settings NimBLE keeps in one global (ble_hs_cfg), shared by the toys and the phone
// (doc/BLE.md 13.3). The only code that writes them: plugin_driver_secure() before a toy pairs,
// and Phone Link when it starts. Both write the same values, so the host task, which reads them
// during a pairing, sees the same settings whichever wrote last; the lock keeps two writers
// from mixing their writes to the bit fields.
static portMUX_TYPE _security_lock = portMUX_INITIALIZER_UNLOCKED;

void bluetooth_manager_apply_security_settings(void) {
    portENTER_CRITICAL(&_security_lock);
    // Bond with LE Secure Connections, "Just Works" (the EOM has no way to show or enter a
    // passkey).
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    portEXIT_CRITICAL(&_security_lock);
}

/* ---- Store guard (doc/BLE.md 13.2 rule 8) ----
 *
 * NimBLE writes a pairing's keys under the identity address the peer hands out, replacing any
 * record with that address and checking nothing, and deletes a bond whenever asked (a toy that
 * re-pairs, a toy whose key is refused, the toy trim). So a device that pairs (as a phone or as a
 * toy) and hands out a listed phone's identity could replace that phone's keys, and then connect
 * as it. Both store callbacks are wrapped: a security record is never written over an existing
 * one, never written or deleted for an identity on the phone list (Forget takes it off the list
 * first), and never written for a connection Phone Link turned away (13.2 rule 7).
 */

#define CONN_NOTES (CONFIG_BT_NIMBLE_MAX_CONNECTIONS + 1)

typedef struct {
    bool used;
    uint16_t handle;
    bool refused;
    bool created; // a security record was written for it that did not exist before
    ble_addr_t created_id;
} conn_note_t;

static portMUX_TYPE _notes_lock = portMUX_INITIALIZER_UNLOCKED;
static conn_note_t _notes[CONN_NOTES];
static ble_store_write_fn* _store_write_next;
static ble_store_delete_fn* _store_delete_next;

static bool _addr_eq(const ble_addr_t* a, const ble_addr_t* b) {
    return a->type == b->type && memcmp(a->val, b->val, 6) == 0;
}

static bool _is_sec(int obj_type) {
    return obj_type == BLE_STORE_OBJ_TYPE_OUR_SEC || obj_type == BLE_STORE_OBJ_TYPE_PEER_SEC;
}

void bluetooth_manager_conn_note(uint16_t handle) {
    portENTER_CRITICAL(&_notes_lock);
    int slot = -1;
    for (int i = 0; i < CONN_NOTES; i++) {
        if (_notes[i].used && _notes[i].handle == handle) slot = i; // a handle used again
    }
    for (int i = 0; i < CONN_NOTES && slot < 0; i++) {
        if (!_notes[i].used) slot = i;
    }
    if (slot >= 0) {
        memset(&_notes[slot], 0, sizeof(_notes[slot]));
        _notes[slot].used = true;
        _notes[slot].handle = handle;
    }
    portEXIT_CRITICAL(&_notes_lock);
    if (slot < 0) ESP_LOGE(TAG, "No room to note a connection");
}

void bluetooth_manager_conn_refused(uint16_t handle) {
    portENTER_CRITICAL(&_notes_lock);
    for (int i = 0; i < CONN_NOTES; i++) {
        if (_notes[i].used && _notes[i].handle == handle) _notes[i].refused = true;
    }
    portEXIT_CRITICAL(&_notes_lock);
}

bool bluetooth_manager_conn_created_bond(uint16_t handle, ble_addr_t* id) {
    bool created = false;
    portENTER_CRITICAL(&_notes_lock);
    for (int i = 0; i < CONN_NOTES; i++) {
        if (_notes[i].used && _notes[i].handle == handle && _notes[i].created) {
            created = true;
            if (id != NULL) *id = _notes[i].created_id;
        }
    }
    portEXIT_CRITICAL(&_notes_lock);
    return created;
}

void bluetooth_manager_conn_gone(uint16_t handle) {
    portENTER_CRITICAL(&_notes_lock);
    for (int i = 0; i < CONN_NOTES; i++) {
        if (_notes[i].used && _notes[i].handle == handle) _notes[i].used = false;
    }
    portEXIT_CRITICAL(&_notes_lock);
}

// ble_hs_cfg.store_write_cb. NimBLE calls it holding the host lock; the lock is a recursive mutex
// in both IDF versions, so the reads below (which take it again) are safe here. Only the two
// security records are checked; everything else goes straight to the store.
static int _store_write(int obj_type, const union ble_store_value* val) {
    if (!_is_sec(obj_type)) return _store_write_next(obj_type, val);
    const ble_addr_t* id = &val->sec.peer_addr;

    // Static, off the host task's 4 KiB stack (this runs at its deepest, inside the pairing's
    // key persist): NimBLE calls the write callback only with the host lock held, one at a time.
    static union ble_store_key key;
    static union ble_store_value old;
    static conn_note_t notes[CONN_NOTES];
    static uint16_t handles[CONN_NOTES];
    memset(&key, 0, sizeof(key));
    key.sec.peer_addr = *id;
    bool exists = ble_hs_cfg.store_read_cb(obj_type, &key, &old) == 0;

    portENTER_CRITICAL(&_notes_lock);
    memcpy(notes, _notes, sizeof(notes));
    portEXIT_CRITICAL(&_notes_lock);

    // The connections that now have this identity (normally one: the one pairing).
    size_t n = 0;
    bool refused = false;
    for (int i = 0; i < CONN_NOTES; i++) {
        struct ble_gap_conn_desc d;
        if (!notes[i].used || ble_gap_conn_find(notes[i].handle, &d) != 0) continue;
        if (!_addr_eq(&d.peer_id_addr, id)) continue;
        refused = refused || notes[i].refused;
        handles[n++] = notes[i].handle;
    }
    if (!phone_policy_store_write_ok(exists, phone_link_is_listed_addr(id), refused)) {
        ESP_LOGW(TAG, "Bond store: kept the existing keys (a pairing claimed a stored identity)");
        return BLE_HS_ESTORE_FAIL;
    }
    int rc = _store_write_next(obj_type, val);
    if (rc == 0 && obj_type == BLE_STORE_OBJ_TYPE_PEER_SEC) {
        portENTER_CRITICAL(&_notes_lock);
        for (size_t k = 0; k < n; k++) {
            for (int i = 0; i < CONN_NOTES; i++) {
                if (_notes[i].used && _notes[i].handle == handles[k]) {
                    _notes[i].created = true;
                    _notes[i].created_id = *id;
                }
            }
        }
        portEXIT_CRITICAL(&_notes_lock);
    }
    return rc;
}

// ble_hs_cfg.store_delete_cb: a listed phone's keys are deleted only once Forget has taken it off
// the list. Covers every caller: the toys' repeat pairing, plugin_driver's lost-key handling, the
// toy trim, NimBLE itself.
static int _store_delete(int obj_type, const union ble_store_key* key) {
    if (_is_sec(obj_type) &&
        !phone_policy_store_delete_ok(phone_link_is_listed_addr(&key->sec.peer_addr))) {
        ESP_LOGW(TAG, "Bond store: a phone's keys are kept (Forget it on the device first)");
        return BLE_HS_EUNKNOWN;
    }
    return _store_delete_next(obj_type, key);
}

bool bluetooth_manager_trim_toy_bonds(size_t keep) {
    ble_addr_t peers[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    bool is_phone[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    bool connected[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, MYNEWT_VAL(BLE_STORE_MAX_BONDS)) != 0) return false;
    for (int i = 0; i < n; i++) {
        struct ble_gap_conn_desc desc;
        is_phone[i] = phone_link_is_phone_addr(&peers[i]);
        connected[i] = ble_gap_conn_find_by_addr(&peers[i], &desc) == 0;
    }
    int victim = phone_policy_toy_trim((size_t)n, is_phone, connected, keep);
    if (victim < 0) return false;
    ESP_LOGI(TAG, "Bond store: removing the oldest toy bond");
    return ble_store_util_delete_peer(&peers[victim]) == 0;
}

// Replaces ble_store_util_status_rr, which deleted the oldest bond of any kind (a phone's or a
// connected toy's too) whenever the store overflowed (doc/BLE.md 13.5).
static int _store_status(struct ble_store_status_event* event, void* arg) {
    switch (event->event_code) {
    case BLE_STORE_EVENT_FULL: {
        // Raised before a pairing when the store holds MAX_BONDS bonds; non-zero fails it.
        struct ble_gap_conn_desc desc;
        phone_role_t role = PHONE_ROLE_NONE;
        if (ble_gap_conn_find(event->full.conn_handle, &desc) == 0) {
            role = desc.role == BLE_GAP_ROLE_MASTER ? PHONE_ROLE_CENTRAL : PHONE_ROLE_PERIPHERAL;
        }
        if (phone_policy_store_full(role) == PHONE_FULL_TRIM_TOY &&
            bluetooth_manager_trim_toy_bonds(0)) {
            return 0;
        }
        ESP_LOGW(TAG, "Bond store full: pairing refused");
        return BLE_HS_ESTORE_CAP;
    }
    case BLE_STORE_EVENT_OVERFLOW:
        // Never delete a bond to make room. A CCCD that is not stored only means a subscription
        // is not remembered; phones subscribe again on every connection.
        return BLE_HS_ESTORE_CAP;
    default: return BLE_HS_EUNKNOWN;
    }
}

static int blecent_gap_event(struct ble_gap_event* event, void* arg);

// Not declared in this IDF version's headers (see the NimBLE examples).
void ble_store_config_init(void);

static void blecent_on_reset(int reason) {
    ESP_LOGE(TAG, "Resetting state; reason=%d", reason);
}

// In front of the store's writes and deletes (doc/BLE.md 13.2 rule 8). Called again when the host is up:
// ESP-IDF 6.1 with CONFIG_BT_NIMBLE_STATIC_TO_DYNAMIC runs ble_store_config_init() once more during its start
// (ble_hs_pvcy.c, ble_hs_pvcy_set_default_irk), which puts the bare callbacks back. Without the guard no
// connection counts as having made a bond, and every new phone is refused.
static void _store_guard_install(void) {
    if (ble_hs_cfg.store_write_cb != _store_write) {
        _store_write_next = ble_hs_cfg.store_write_cb;
        ble_hs_cfg.store_write_cb = _store_write;
    }
    if (ble_hs_cfg.store_delete_cb != _store_delete) {
        _store_delete_next = ble_hs_cfg.store_delete_cb;
        ble_hs_cfg.store_delete_cb = _store_delete;
    }
}

static void blecent_on_sync(void) {
    int rc;

    _store_guard_install(); // before anything can connect

    /* Make sure we have proper identity address set (public preferred) */
    rc = ble_hs_util_ensure_addr(0);
    assert(rc == 0);

    phone_link_on_sync();
}

static void blecent_host_task(void* param) {
    ESP_LOGI(TAG, "BLE Host Task Started");

    /* This function will return only when nimble_port_stop() is executed */
    nimble_port_run();
    nimble_port_freertos_deinit();
}

bool bluetooth_manager_is_running(void) {
    return _running;
}

bluetooth_manager_start_error_t bluetooth_manager_start_error(void) {
    return _start_error;
}

// The one place the Bluetooth icon follows the running state: called after every start, stop and
// failed start. Those all run on the main task (see _running), which already sets the other
// status icons; ui_set_icon() only stores the state and asks for a redraw.
static void update_icon(void) {
    ui_set_icon(UI_ICON_BT, _running ? BT_ICON_ACTIVE : -1);
}

bool bluetooth_manager_start(void) {
    if (_running) return true;
    size_t free_heap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    // A network that is still to be joined takes its share after this, as at boot (src/main.c). Not
    // after a link that was only lost: the web server and mDNS go on running then, and what they
    // take is gone from the free memory already.
    bool join_to_come = Config.wifi_on && Config.wifi_ssid[0] != '\0' &&
                        wifi_manager_get_status() != WIFI_MANAGER_CONNECTED &&
                        !http_server_running();
    size_t needed = BLUETOOTH_MIN_FREE_HEAP + (join_to_come ? BLUETOOTH_WIFI_JOIN_HEAP : 0);
    if (free_heap < needed) {
        ESP_LOGE(
            TAG, "Not enough heap for Bluetooth (%u < %u)", free_heap, (unsigned)needed
        );
        _start_error = BLUETOOTH_START_LOW_MEMORY;
        update_icon();
        return false;
    }
    bluetooth_manager_init();
    return _running;
}

void bluetooth_manager_init(void) {
    esp_err_t err;

    if (_running) return;
    _start_error = BLUETOOTH_START_OK;
    _ble_connect_sem = xSemaphoreCreateBinary();
    // Nothing is left over from the last run to clear here: when the stack stopped, deinit moved
    // every link that was still up to the plugin task's release queue (ble_links_stopped), and
    // what is counted now is exactly what that task has not freed yet.

#if ESP_IDF_VERSION_MAJOR >= 5
    // ESP-IDF 5+: nimble_port_init() also starts the controller and HCI, and reports failure.
    err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NimBLE init failed: %s", esp_err_to_name(err));
        vSemaphoreDelete(_ble_connect_sem);
        _ble_connect_sem = NULL;
        _start_error = BLUETOOTH_START_INIT_FAILED;
        update_icon();
        return;
    }
#else
    esp_nimble_hci_and_controller_init();
    nimble_port_init();
#endif

    ble_hs_cfg.reset_cb = blecent_on_reset;
    ble_hs_cfg.sync_cb = blecent_on_sync;
    ble_hs_cfg.store_status_cb = _store_status;

    int rc;

    // rc = peer_init(BLE_MAX_CONNECTRION)

    rc = ble_svc_gap_device_name_set(Config.bt_display_name);

    // Persist bonds in NVS so a plugin that encrypts its link (ble_secure) reconnects to an
    // already-paired device without pairing again. Devices that never pair are unaffected.
    ble_store_config_init();
    _store_guard_install();
    portENTER_CRITICAL(&_notes_lock);
    memset(_notes, 0, sizeof(_notes));
    portEXIT_CRITICAL(&_notes_lock);

    if (rc != 0) {
        ESP_LOGE(TAG, "Setting BT Name failed: %d", rc);
    }

    // The GAP, GATT and Phone Link services, registered on every start (inert while Phone Link
    // is off), and Phone Link's timer and events.
    rc = phone_link_stack_init();
    if (rc != 0) ESP_LOGE(TAG, "Phone Link service not registered: %d", rc);

    nimble_port_freertos_init(blecent_host_task);
    _running = true;
    update_icon();
}

bool bluetooth_manager_deinit(void) {
    if (!_running) return true;
    phone_link_hold_advertising();

    // A plugin (on the plugin task, or a handler run from the web server) checks that its
    // connection is still up and then calls NimBLE; it can be held up between the two (e.g. on
    // its TX mutex). Stopping NimBLE under it would crash. Once every connection has been
    // released no plugin has a connection left to call NimBLE for, so stop only then.
    uint16_t handles[BLE_LINKS_MAX];
    portENTER_CRITICAL(&connection_lock);
    unsigned counted = ble_links_count(&links);
    size_t live = ble_links_handles(&links, handles);
    portEXIT_CRITICAL(&connection_lock);
    if (phone_link_conn_handle() != BLE_HS_CONN_HANDLE_NONE) {
        // The phone's link ends with bluetooth_manager_disconnect_all(); never stop under it.
        ESP_LOGW(TAG, "Not stopping Bluetooth: a phone is connected");
        return false;
    }
    if (counted != 0) {
        // Logged so that a leaked count shows up on the serial console.
        ESP_LOGW(
            TAG, "Not stopping Bluetooth: %u connection(s) counted, %u link(s) up", counted,
            (unsigned)live
        );
        for (size_t i = 0; i < live; i++) ESP_LOGW(TAG, "  link up: handle %u", handles[i]);
        return false;
    }

    // Cleared first, so nothing starts a new NimBLE call (connect, plugin GATT procedures) while
    // the stack stops. Nothing here relies on it still being set: the GAP event handler, which
    // runs during the stop, does not check it.
    _running = false;
    int rc = nimble_port_stop();
    if (rc != 0) {
        // Still running: keep the semaphore the connect path waits on.
        ESP_LOGE(TAG, "Nimble port stop failed, rc = %d", rc);
        _running = true;
        return false;
    }

    // The host task has left its event loop: no GAP event and no GATT callback runs from here on.
    // No connection was up when checked above, so normally nothing is left. A link can still have
    // come up in between (the late result of an attempt that was given up), and the stop may not
    // have delivered its DISCONNECT. Hand each such peer to the plugin task as disconnected: it
    // runs the disconnect handler of a driver bound to it (later, after NimBLE is gone; _running
    // false keeps it from calling into it) and frees the peer, which ends its count. The peer of
    // an attempt whose result never came is free now too.
    void* peers[BLE_LINKS_MAX];
    void* abandoned = NULL;
    portENTER_CRITICAL(&connection_lock);
    size_t left = ble_links_stopped(&links, peers, &abandoned);
    portEXIT_CRITICAL(&connection_lock);
    for (size_t i = 0; i < left; i++) {
        ESP_LOGW(TAG, "'%s' got no disconnect from the stack; releasing", ((peer_t*)peers[i])->name);
        plugin_driver_peer_disconnected((peer_t*)peers[i]);
    }
    free(abandoned);

    // GATT procedures the stack never finished will not call back any more.
    plugin_driver_bluetooth_stopped();
    // Phone Link posts nothing more; its timer and events are freed before the stack is.
    phone_link_stack_stopped();

    nimble_port_deinit();
#if ESP_IDF_VERSION_MAJOR < 5
    // ESP-IDF 5+: nimble_port_deinit() also stops HCI and the controller.
    esp_nimble_hci_and_controller_deinit();
#endif
    vSemaphoreDelete(_ble_connect_sem);
    _ble_connect_sem = NULL;
    update_icon();
    return true;
}

/**
 * @brief Converts an address to a string. The returned string is only valid until the next time
 * this function is called.
 *
 * @param address
 * @return const char*
 */
const char* ble_addr_str(uint8_t address[6]) {
    static char addr_str[6 * 2 + 5 + 1];

    sprintf(
        addr_str,
        "%02x:%02x:%02x:%02x:%02x:%02x",
        address[0],
        address[1],
        address[2],
        address[3],
        address[4],
        address[5]
    );

    return addr_str;
}

bool bluetooth_manager_phone_slot_only(void) {
    // While Phone Link is on, one of the stack's links is kept for the phone (doc/BLE.md 1).
    return Config.phone_link_on &&
           bluetooth_manager_toy_links() + 1 >= CONFIG_BT_NIMBLE_MAX_CONNECTIONS;
}

int bluetooth_manager_connect(peer_t* peer) {
    uint8_t own_addr_type;
    int rc;

    if (!_running) return BLE_HS_ENOTSYNCED;

    if (bluetooth_manager_phone_slot_only()) return BLUETOOTH_CONNECT_PHONE_SLOT;

    rc = bluetooth_manager_stop_scan();
    if (rc != 0) return rc;

    // Only a peer that already has a connection needs disconnecting first. Peers from a scan
    // are BLE_HS_CONN_HANDLE_NONE; disconnecting "handle 0" used to drop the first connected
    // accessory when pairing a second one.
    rc = bluetooth_manager_disconnect(peer);
    if (rc != 0) return rc;

    // Drop a stale signal so only this attempt's outcome is read below.
    xSemaphoreTake(_ble_connect_sem, 0);
    _connect_status = BLE_HS_EUNKNOWN;

    rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "Error determining address type; rc=%d", rc);
        return rc;
    }

    portENTER_CRITICAL(&connection_lock);
    ble_links_attempt_begin(&links, peer);
    portEXIT_CRITICAL(&connection_lock);
    rc = ble_gap_connect(own_addr_type, &peer->addr, 30000, NULL, blecent_gap_event, (void*)peer);
    if (rc != 0) {
        // No GAP event follows.
        portENTER_CRITICAL(&connection_lock);
        ble_links_attempt_failed(&links);
        portEXIT_CRITICAL(&connection_lock);
        ESP_LOGE(
            TAG,
            "Failed to connect to device; addr_type=%d, address=%s, rc=%d",
            peer->addr.type,
            ble_addr_str(peer->addr.val),
            rc
        );

        return rc;
    }

    // Wait for the outcome. NimBLE reports success or failure (including its own 30 s timeout)
    // through the GAP event handler; the extra margin only guards against a lost event, which
    // used to block the main task forever.
    if (xSemaphoreTake(_ble_connect_sem, pdMS_TO_TICKS(35000)) != pdTRUE) {
        ESP_LOGE(TAG, "No connection result after 35 s; cancelling");
        ble_gap_conn_cancel();
        if (xSemaphoreTake(_ble_connect_sem, pdMS_TO_TICKS(2000)) != pdTRUE) {
            // Give up, unless the event came in just now. Whoever takes the attempt first (here
            // or the GAP handler) accounts for it.
            portENTER_CRITICAL(&connection_lock);
            bool abandoned = ble_links_attempt_give_up(&links);
            portEXIT_CRITICAL(&connection_lock);
            if (abandoned) return BLUETOOTH_CONNECT_NO_RESULT;
            // The handler took it: it signals right after deciding (every path for the current
            // attempt does), so this wait is short, and its result is final.
            xSemaphoreTake(_ble_connect_sem, portMAX_DELAY);
        }
    }

    return _connect_status;
}

bool bluetooth_manager_disconnect_all(void) {
    // No phone may connect while the links end (and Bluetooth may stop next): Phone Link stops
    // advertising for a few seconds.
    phone_link_hold_advertising();
    if (!bluetooth_manager_has_connections()) return true;

    // How long to wait. After ble_gap_terminate() a link ends once the peer acknowledges, or at
    // the latest when the link supervision timeout expires without hearing from it (the Link
    // Layer termination procedure times out after the supervision timeout). NimBLE then reports
    // BLE_GAP_EVENT_DISCONNECT and the plugin task releases the connection on its next tick. So
    // wait for the longest supervision timeout among the links (ble_gap_conn_desc
    // .supervision_timeout, in 10 ms units; NimBLE's default for our connections is
    // BLE_GAP_INITIAL_SUPERVISION_TIMEOUT, 0x100 = 2.56 s) plus a margin for that release, and at
    // least the 3 s this used to wait. Capped at 10 s, since a peer may negotiate up to 32 s and
    // this blocks the UI. Only the task watchdog's idle-task check is enabled, which the delay
    // below keeps fed. Running out of time means the stack is misbehaving: callers then leave
    // Bluetooth on (bluetooth_manager_deinit() refuses anyway).
    // Every link that is up, claimed by a plugin or not (e.g. one whose terminate failed after no
    // driver matched it). A connection that is counted but no longer up is already being
    // released on the plugin task. No new link can come up meanwhile: connecting runs on this
    // (main) task, and Phone Link's advertising is held (above).
    uint16_t handles[BLE_LINKS_MAX + 1];
    portENTER_CRITICAL(&connection_lock);
    size_t count = ble_links_handles(&links, handles);
    portEXIT_CRITICAL(&connection_lock);
    // The phone's link too (Phone Link): its DISCONNECT ends it, with the link-loss rule.
    uint16_t phone = phone_link_conn_handle();
    if (phone != BLE_HS_CONN_HANDLE_NONE && count < BLE_LINKS_MAX + 1) handles[count++] = phone;

    uint32_t longest_ms = 0;
    for (size_t i = 0; i < count; i++) {
        struct ble_gap_conn_desc desc;
        // Current value (a connection parameter update may have changed it since connecting).
        if (ble_gap_conn_find(handles[i], &desc) == 0) {
            uint32_t ms = (uint32_t)desc.supervision_timeout * 10; // 10 ms units
            if (ms > longest_ms) longest_ms = ms;
        }
        // Same reason as bluetooth_manager_disconnect(). Already ending (EALREADY) or gone
        // (ENOTCONN) is fine.
        int rc = ble_gap_terminate(handles[i], BLE_ERR_REM_USER_CONN_TERM);
        if (rc != 0 && rc != BLE_HS_EALREADY && rc != BLE_HS_ENOTCONN) {
            ESP_LOGW(TAG, "Terminating handle %u failed; rc=%d", handles[i], rc);
        }
    }

    uint32_t timeout_ms = longest_ms + BLUETOOTH_DISCONNECT_MARGIN_MS;
    if (timeout_ms < BLUETOOTH_DISCONNECT_MIN_WAIT_MS) timeout_ms = BLUETOOTH_DISCONNECT_MIN_WAIT_MS;
    if (timeout_ms > BLUETOOTH_DISCONNECT_MAX_WAIT_MS) timeout_ms = BLUETOOTH_DISCONNECT_MAX_WAIT_MS;

    // Once no link is up, what is still counted is being released on the plugin task (a plugin's
    // disconnect handler can take a while): allow it a little longer, within the same cap.
    uint32_t releasing_ms = timeout_ms + BLUETOOTH_DISCONNECT_RELEASE_EXTRA_MS;
    if (releasing_ms > BLUETOOTH_DISCONNECT_MAX_WAIT_MS) releasing_ms = BLUETOOTH_DISCONNECT_MAX_WAIT_MS;

    TickType_t start = xTaskGetTickCount();
    while (bluetooth_manager_has_connections()) {
        portENTER_CRITICAL(&connection_lock);
        bool links_up = links.up_count != 0;
        portEXIT_CRITICAL(&connection_lock);
        links_up = links_up || phone_link_conn_handle() != BLE_HS_CONN_HANDLE_NONE;
        uint32_t limit_ms = links_up ? timeout_ms : releasing_ms;
        if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(limit_ms)) {
            ESP_LOGW(
                TAG, "Accessories still connected after %u ms (%s)", (unsigned)limit_ms,
                links_up ? "link up" : "not released"
            );
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return true;
}

int bluetooth_manager_disconnect(peer_t* peer) {
    int rc;

    if (peer->conn_handle == BLE_HS_CONN_HANDLE_NONE) return 0; // never connected

    ESP_LOGI(TAG, "Disconnecting from Peer: %d", peer->conn_handle);

    // A host may only request a disconnect with reason 0x05, 0x13-0x15, 0x1A, 0x29 or 0x3B; the
    // controller rejects others (0x16 gave "Invalid HCI Command Parameters", error 530).
    rc = ble_gap_terminate(peer->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    if (rc == BLE_HS_ENOTCONN) rc = 0;

    return rc;
}

void bluetooth_manager_start_advertising(void) {
    int rc = 255;

    // rc = ble_gap_adv_start();

    if (rc != 0) {
        ESP_LOGE(TAG, "ERROR starting advertising; rc=%d", rc);
        return;
    }

    ESP_LOGI(TAG, "Bluetooth now advertising.");
}

void bluetooth_manager_stop_advertising(void) {
    int rc;

    // Advertising is Phone Link's (the scan menu calls this when it closes): leave it alone.
    if (Config.phone_link_on) return;

    rc = ble_gap_adv_stop();

    if (rc != 0) {
        ESP_LOGE(TAG, "ERROR stopping advertising; rc=%d", rc);
        return;
    }
}

static void blecent_on_disc_complete(const struct peer* peer, int status, void* arg) {

    if (status != 0) {
        /* Service discovery failed.  Terminate the connection. */
        ESP_LOGI(
            TAG,
            "Error: Service discovery failed; status=%d "
            "conn_handle=%d",
            status,
            peer->conn_handle
        );

        ble_gap_terminate(peer->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        return;
    }

    /* Service discovery has completed successfully.  Now we have a complete
     * list of services, characteristics, and descriptors that the peer
     * supports.
     */
    ESP_LOGI(
        TAG,
        "Service discovery complete; status=%d "
        "conn_handle=%d",
        status,
        peer->conn_handle
    );

    // Do something with peer?
}

/**
 * @brief Free all discovered services and characteristics for a peer.
 *
 * The svc_node / chr_node linked lists are malloc'd during GATT discovery
 * and must be freed when the connection is torn down.
 */
static void peer_free_discovery(peer_t* peer) {
    struct peer_svc_node* svc = peer->svcs;
    while (svc != NULL) {
        struct peer_chr_node* chr = svc->chrs;
        while (chr != NULL) {
            struct peer_chr_node* next_chr = chr->next;
            free(chr);
            chr = next_chr;
        }
        struct peer_svc_node* next_svc = svc->next;
        free(svc);
        svc = next_svc;
    }
    peer->svcs = NULL;
    peer->disc_svc_next = NULL;
}

void bluetooth_manager_free_peer(peer_t* peer) {
    if (peer == NULL) return;
    ESP_LOGI(TAG, "Cleaning up peer '%s'", peer->name);
    peer_free_discovery(peer);
    free(peer);

    portENTER_CRITICAL(&connection_lock);
    ble_links_released(&links);
    portEXIT_CRITICAL(&connection_lock);
}

static int blecent_gap_event(struct ble_gap_event* event, void* arg) {
    struct ble_gap_conn_desc desc;
    struct ble_hs_adv_fields fields;
    int rc;

    ESP_LOGD(TAG, "blecent_gap_event(%d)", event->type);

    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        rc = ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data);

        if (rc != 0) {
            return 0;
        }

        if (fields.name_len > 1) {
            ESP_LOGD(TAG, "BLE_GAP_EVENT_DISC: \"%.*s\"", fields.name_len, (char*)fields.name);
            if (_scan_callback != NULL) {

                peer_t peer = { 0 };
                peer.conn_handle = BLE_HS_CONN_HANDLE_NONE; // not connected yet

                memcpy(&peer.addr, &event->disc.addr, sizeof(ble_addr_t));
                size_t copy_len = fields.name_len < sizeof(peer.name) - 1 ? fields.name_len
                                                                          : sizeof(peer.name) - 1;
                memcpy(peer.name, fields.name, copy_len);
                peer.name[copy_len] = '\0';
                peer.name_shortened = !fields.name_is_complete;

                _scan_callback(&peer, _scan_arg);
            }
        } else {
            ESP_LOGD(
                TAG,
                "BLE_GAP_EVENT_DISC: Incomplete Name! \"%.*s\"",
                fields.name_len,
                (char*)fields.name
            );
        }

        // Do something with this event...
        return 0;

    case BLE_GAP_EVENT_CONNECT: {
        /* A new connection was established or a connection attempt failed. */
        if (event->connect.status == 0) bluetooth_manager_conn_note(event->connect.conn_handle);
        // Decide, together with the bookkeeping, whether bluetooth_manager_connect() is still
        // waiting for this attempt.
        bool up = event->connect.status == 0;
        void* stale_peer = NULL;
        portENTER_CRITICAL(&connection_lock);
        ble_links_connect_t outcome =
            ble_links_on_connect(&links, arg, up, event->connect.conn_handle, &stale_peer);
        portEXIT_CRITICAL(&connection_lock);

        if (outcome == BLE_LINKS_STALE_UP || outcome == BLE_LINKS_STALE_FAILED) {
            // bluetooth_manager_connect() gave up on this attempt and its caller let go of the
            // peer without freeing it (NimBLE could still use it).
            peer_t* peer = (peer_t*)arg;
            ESP_LOGW(
                TAG, "Late result for an abandoned connection attempt; status=%d",
                event->connect.status
            );
            if (!up) {
                // The attempt is over and this was the last use of its peer: nothing was
                // discovered for it and nothing else points at it (the scan menu's items keep
                // their own copies).
                free(stale_peer);
                return 0;
            }
            // Nobody owns this link: drop it. Its DISCONNECT hands the peer to the plugin task,
            // which frees it; if terminating fails, the link stays listed for
            // bluetooth_manager_disconnect_all().
            if (peer != NULL) {
                peer->conn_handle = event->connect.conn_handle;
                bluetooth_manager_disconnect(peer);
            } else {
                ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            }
            return 0;
        }

        if (!up) {
            /* Connection attempt failed; resume scanning. */
            ESP_LOGI(TAG, "ERROR: Connection failed; status=%d", event->connect.status);
            // blecent_scan();
            _connect_status = event->connect.status;
            xSemaphoreGive(_ble_connect_sem);
        } else {
            /* Connection successfully established. */
            ESP_LOGI(TAG, "Connection established ");

            rc = ble_gap_conn_find(event->connect.conn_handle, &desc);
            assert(rc == 0);

            peer_t* peer = (peer_t*)arg;
            if (peer == NULL) {
                ESP_LOGE(TAG, "NULL Peer in BLE Event.");
                _connect_status = BLE_HS_EUNKNOWN;
                xSemaphoreGive(_ble_connect_sem);
                return 0;
            }

            peer->conn_handle = event->connect.conn_handle;
            _connect_status = 0;
            xSemaphoreGive(_ble_connect_sem);
        }

        return 0;
    }

    case BLE_GAP_EVENT_DISCONNECT:
        /* Connection terminated (remote or local). */
        ESP_LOGI(TAG, "disconnect; reason=%d", event->disconnect.reason);
        bluetooth_manager_conn_gone(event->disconnect.conn.conn_handle);
        {
            peer_t* peer = (peer_t*)arg;
            portENTER_CRITICAL(&connection_lock);
            bool release =
                ble_links_on_disconnect(&links, event->disconnect.conn.conn_handle, peer);
            portEXIT_CRITICAL(&connection_lock);

            if (release) {
                // NimBLE has already failed every GATT procedure of this connection. The plugin
                // task may still be using the peer and its driver instance, so it runs the
                // plugin's disconnect handler and frees them (bluetooth_manager_free_peer, which
                // also ends the connection's count).
                ESP_LOGI(TAG, "Releasing peer '%s'", peer->name);
                plugin_driver_peer_disconnected(peer);
            }
        }

        return 0;

    case BLE_GAP_EVENT_DISC_COMPLETE:
        ESP_LOGI(TAG, "discovery complete; reason=%d", event->disc_complete.reason);
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        /* Encryption has been enabled or disabled for this connection. */
        ESP_LOGI(TAG, "encryption change event; status=%d ", event->enc_change.status);
        rc = ble_gap_conn_find(event->enc_change.conn_handle, &desc);
        assert(rc == 0);
        // print_conn_desc(&desc);
        plugin_driver_on_enc_change((peer_t*)arg, event->enc_change.status);
        // A toy that encrypts by itself may have made a new bond (doc/BLE.md 13.5): trim the
        // toys' share once its keys are stored, which 4.4 does after this event.
        if (event->enc_change.status == 0) phone_link_toy_encrypted();
#if CONFIG_EXAMPLE_ENCRYPTION
        /*** Go for service discovery after encryption has been successfully enabled ***/
        rc = peer_disc_all(event->connect.conn_handle, blecent_on_disc_complete, NULL);
        if (rc != 0) {
            ESP_LOGI(TAG, "Failed to discover services; rc=%d", rc);
            return 0;
        }
#endif
        return 0;

    case BLE_GAP_EVENT_NOTIFY_RX:
        /* Peer sent us a notification or indication. */
        ESP_LOGD(
            TAG,
            "received %s; conn_handle=%d attr_handle=%d "
            "attr_len=%d",
            event->notify_rx.indication ? "indication" : "notification",
            event->notify_rx.conn_handle,
            event->notify_rx.attr_handle,
            OS_MBUF_PKTLEN(event->notify_rx.om)
        );

        /* Delivered to the driver plugin only if it subscribed (ble_subscribe). */
        plugin_driver_on_notify(
            (peer_t*)arg, event->notify_rx.attr_handle, event->notify_rx.om
        );
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(
            TAG,
            "mtu update event; conn_handle=%d cid=%d mtu=%d",
            event->mtu.conn_handle,
            event->mtu.channel_id,
            event->mtu.value
        );
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING:
        /* We already have a bond with the peer, but it is attempting to
         * establish a new secure link.  This app sacrifices security for
         * convenience: just throw away the old bond and accept the new link.
         */

        /* Delete the old bond. */
        rc = ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        assert(rc == 0);
        // Never a phone's (doc/BLE.md 13.2 rule 4): a device with a listed phone's identity is
        // not that phone's toy. Keep the bond and refuse the pairing.
        if (phone_link_is_phone_addr(&desc.peer_id_addr)) return BLE_GAP_REPEAT_PAIRING_IGNORE;
        ble_store_util_delete_peer(&desc.peer_id_addr);

        /* Return BLE_GAP_REPEAT_PAIRING_RETRY to indicate that the host should
         * continue with the pairing operation.
         */
        return BLE_GAP_REPEAT_PAIRING_RETRY;

#if CONFIG_EXAMPLE_EXTENDED_ADV
    case BLE_GAP_EVENT_EXT_DISC:
        /* An advertisment report was received during GAP discovery. */
        ext_print_adv_report(&event->disc);

        blecent_connect_if_interesting(&event->disc);
        return 0;
#endif

    default: return 0;
    }
}

int bluetooth_manager_start_scan(bluetooth_manager_scan_callback_t on_result, void* arg) {
    uint8_t own_addr_type;
    struct ble_gap_disc_params disc_params;
    int rc;

#if ESP_IDF_VERSION_MAJOR >= 5
    // NimBLE in ESP-IDF 6.1 has a field 4.4 does not (disable_observer_mode); every field below is
    // set by name, the rest must be 0, not stack garbage. 4.4 keeps its code as it was.
    memset(&disc_params, 0, sizeof(disc_params));
#endif

    _scan_callback = on_result;
    _scan_arg = arg;

    /* Figure out address to use while advertising (no privacy for now) */
    rc = ble_hs_id_infer_auto(0, &own_addr_type);

    if (rc != 0) {
        ESP_LOGI(TAG, "TAG determining address type; rc=%d", rc);
        return rc;
    }

    /* Tell the controller to filter duplicates; we don't want to process
     * repeated advertisements from the same device. It filters by address and kind of packet
     * (CONFIG_BTDM_SCAN_DUPL_TYPE_DEVICE), so a device's scan response is reported beside its
     * advertisement, once each.
     */
    disc_params.filter_duplicates = 1;

    /**
     * Perform an active scan: ask each advertiser for its scan response, the only place where some
     * toys (The Handy) give their name. The two come as two reports, and either may be without a name
     * or have a shortened one; the lists sort that out (bluetooth_scan_menu.c, accessory_link.c).
     */
    disc_params.passive = 0;

    /* Use defaults for the rest of the parameters. */
    disc_params.itvl = 0;
    disc_params.window = 0;
    disc_params.filter_policy = 0;
    disc_params.limited = 0;

    rc = ble_gap_disc(own_addr_type, BLE_HS_FOREVER, &disc_params, blecent_gap_event, NULL);

    if (rc != 0) {
        ESP_LOGI(TAG, "ERROR initiating GAP discovery procedure; rc=%d", rc);
    }
    return rc;
}

int bluetooth_manager_stop_scan(void) {
    int rc;

    rc = ble_gap_disc_cancel();
    if (rc == BLE_HS_EALREADY) rc = 0;

    if (rc != 0) {
        ESP_LOGE(TAG, "Failed to stop scan; rc=%d", rc);
        return rc;
    }

    return rc;
}

static int discover_chr_cb(
    uint16_t conn_handle,
    const struct ble_gatt_error* error,
    const struct ble_gatt_chr* chr,
    void* arg
);

// Discovers the characteristics of `node`, the next service in line, or ends the discovery when
// there is none: after the last service, and for a peer that reported no services at all (or
// none there was memory to keep). bluetooth_manager_discover_all() waits without a timeout for
// the semaphore, so it is given here whenever no further callback will come, which includes a
// characteristic discovery that could not be started.
static void discover_next_svc(peer_t* peer, struct peer_svc_node* node) {
    peer->disc_svc_next = node;

    if (node == NULL) {
        xSemaphoreGive(peer->discover_sem);
        return;
    }

    peer->disc_svc_rc = ble_gattc_disc_all_chrs(
        peer->conn_handle, node->svc.start_handle, node->svc.end_handle, discover_chr_cb, peer
    );

    if (peer->disc_svc_rc != 0) {
        ESP_LOGE(TAG, "chr discovery not started: %d", peer->disc_svc_rc);
        xSemaphoreGive(peer->discover_sem);
    }
}

static int discover_chr_cb(
    uint16_t conn_handle,
    const struct ble_gatt_error* error,
    const struct ble_gatt_chr* chr,
    void* arg
) {
    peer_t* peer = (peer_t*)arg;
    struct peer_svc_node* svc_node = peer->disc_svc_next;

    if (error->status == 0) {
        char buffer[100];
        ESP_LOGI(TAG, "Found characteristic: %s", ble_uuid_to_str(&chr->uuid.u, buffer));
        struct peer_chr_node* node = (struct peer_chr_node*)malloc(sizeof(struct peer_chr_node));

        if (node != NULL) {
            node->chr = *chr;
            node->next = svc_node->chrs;
            svc_node->chrs = node;
        }
    } else if (error->status == BLE_HS_EDONE) {
        discover_next_svc(peer, svc_node->next);
    } else {
        ESP_LOGE(TAG, "chr discovery error: %d", error->status);
        peer->disc_svc_rc = error->status;
        xSemaphoreGive(peer->discover_sem);
    }

    return peer->disc_svc_rc;
}

static int discover_svc_cb(
    uint16_t conn_handle,
    const struct ble_gatt_error* error,
    const struct ble_gatt_svc* service,
    void* arg
) {
    peer_t* peer = (peer_t*)arg;
    assert(peer && peer->conn_handle == conn_handle);

    if (error->status == 0) {
        char buffer[100];
        ESP_LOGI(TAG, "Found service: %s", ble_uuid_to_str(&service->uuid.u, buffer));
        struct peer_svc_node* node = (struct peer_svc_node*)malloc(sizeof(struct peer_svc_node));

        if (node != NULL) {
            node->chrs = NULL;
            node->next = peer->svcs;
            node->svc = *service;
            peer->svcs = node;
        }
    } else if (error->status == BLE_HS_EDONE) {
        // The list is empty for a peer without services: its answer to the first request,
        // "attribute not found", arrives here as the end of the discovery.
        discover_next_svc(peer, peer->svcs);
    } else {
        ESP_LOGE(TAG, "svc discovery error: %d", error->status);
        peer->disc_svc_rc = error->status;
        xSemaphoreGive(peer->discover_sem);
    }

    return peer->disc_svc_rc;
}

int bluetooth_manager_discover_all(peer_t* peer) {
    peer->discover_sem = xSemaphoreCreateBinary();
    if (peer->discover_sem == NULL) return BLE_HS_ENOMEM;
    int rc;

    // The callbacks hand this back to the stack for every service found, and a value other than
    // 0 ends the discovery there without a further callback.
    peer->disc_svc_rc = 0;
    rc = ble_gattc_disc_all_svcs(peer->conn_handle, discover_svc_cb, peer);

    if (rc == 0) {
        if (xSemaphoreTake(peer->discover_sem, portMAX_DELAY)) {
            rc = peer->disc_svc_rc;
            ESP_LOGI(TAG, "Discovery Complete.");
        }
    } else {
        ESP_LOGE(TAG, "Error initializing discovery: %d", rc);
    }

    vSemaphoreDelete(peer->discover_sem);
    return rc;
}