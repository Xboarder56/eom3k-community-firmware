#include "drivers/plugin_driver.h"
#include "actions/http.h"
#include "api/broadcast.h"
#include "eom-hal.h"
#include "freertos/semphr.h"
#include "mt_actions_internal.h"
#include "orgasm_control.h"
#include "system/action_manager.h"
#include "system/event_manager.h"
#include "util/ble_tx_retry.h"
#include <esp_log.h>
#include <esp_timer.h>
#include "freertos/queue.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include <string.h>

// util/ble_tx_retry.h keeps its own copy of these so the native tests need no NimBLE headers.
_Static_assert(BLE_TX_RC_ENOMEM == BLE_HS_ENOMEM, "NimBLE renumbered BLE_HS_ENOMEM");
_Static_assert(BLE_TX_RC_EBUSY == BLE_HS_EBUSY, "NimBLE renumbered BLE_HS_EBUSY");

static const char* TAG = "plugin_driver";

// Bound devices, for the WebSocket getDevices command and device_connect/disconnect events.
// Kept separately (under a mutex) so other tasks never walk live driver instances.
#define DEVICE_TABLE_SIZE 4
#define DEVICE_NAME_MAX 32

typedef struct {
    const peer_t* peer;
    char name[DEVICE_NAME_MAX];
    char plugin[DEVICE_NAME_MAX];
} bound_device_t;

static bound_device_t _devices[DEVICE_TABLE_SIZE];
static SemaphoreHandle_t _devices_lock = NULL;

// Connection lifetime. The NimBLE host task only marks a disconnected peer and queues it here;
// the plugin task fires the plugin's "disconnect" handler and frees the driver instance, the BLE
// context and the peer (plugin_driver_tick -> release_disconnected). Instances are destroyed
// only there; mta_driver_instance_destroy first waits until no other task is using the instance
// (a walk, a dispatch or a running handler pins it), so nothing is freed under another task.
static portMUX_TYPE _release_lock = portMUX_INITIALIZER_UNLOCKED;
static peer_t* _released = NULL; // linked through peer->next_released
// Peer being connected and claimed on the main task (claim_begin .. claim_end); kept until done.
static peer_t* _claiming = NULL;

// BLE contexts closed while NimBLE still had a GATT procedure of theirs in flight. NimBLE calls
// back with the context as its argument, so it must stay allocated until then: the callback of
// its last procedure frees it (ctx_proc_done), or plugin_driver_bluetooth_stopped() does once the
// stack is gone and can't call back. _stack_run counts the stops, so a context can tell whether
// the stack that started its procedures is still the running one. All under _ctx_lock, which also
// guards the two "in flight" flags (pending_tx_flag, op_running) where they are cleared from the
// host task.
static portMUX_TYPE _ctx_lock = portMUX_INITIALIZER_UNLOCKED;
static ble_conn_ctx_t* _orphans = NULL; // linked through ctx->next_orphan
static uint32_t _stack_run = 0;

typedef enum { CTX_PROC_TX, CTX_PROC_OP } ctx_proc_t;

// NimBLE host task: the last callback of a GATT procedure. Clears its "in flight" flag and, if the
// context was closed meanwhile and this was its last procedure, frees it. Don't touch ctx after.
static void ctx_proc_done(ble_conn_ctx_t* ctx, ctx_proc_t proc) {
    bool last = false;

    portENTER_CRITICAL(&_ctx_lock);
    if (proc == CTX_PROC_TX) {
        ctx->pending_tx_flag = false;
    } else {
        ctx->op_running = BLE_OP_NONE;
    }

    if (ctx->orphaned && !ctx->pending_tx_flag && ctx->op_running == BLE_OP_NONE) {
        for (ble_conn_ctx_t** link = &_orphans; *link != NULL; link = &(*link)->next_orphan) {
            if (*link != ctx) continue;
            *link = ctx->next_orphan;
            last = true;
            break;
        }
    }
    portEXIT_CRITICAL(&_ctx_lock);

    if (last) free(ctx);
}

static void _device_bound(const peer_t* peer, const char* plugin) {
    if (_devices_lock == NULL || xSemaphoreTake(_devices_lock, pdMS_TO_TICKS(100)) != pdTRUE) return;
    for (int i = 0; i < DEVICE_TABLE_SIZE; i++) {
        if (_devices[i].peer == NULL) {
            _devices[i].peer = peer;
            strlcpy(_devices[i].name, peer->name, DEVICE_NAME_MAX);
            strlcpy(_devices[i].plugin, plugin ? plugin : "", DEVICE_NAME_MAX);
            break;
        }
    }
    xSemaphoreGive(_devices_lock);
    api_broadcast_device_event(peer->name, plugin, true);
}

static void _device_released(const peer_t* peer) {
    char plugin[DEVICE_NAME_MAX] = { 0 };
    if (_devices_lock == NULL || xSemaphoreTake(_devices_lock, pdMS_TO_TICKS(100)) != pdTRUE) return;
    for (int i = 0; i < DEVICE_TABLE_SIZE; i++) {
        if (_devices[i].peer == peer) {
            strlcpy(plugin, _devices[i].plugin, DEVICE_NAME_MAX);
            memset(&_devices[i], 0, sizeof(_devices[i]));
            break;
        }
    }
    xSemaphoreGive(_devices_lock);
    api_broadcast_device_event(peer->name, plugin, false);
}

void plugin_driver_list_devices(cJSON* array) {
    if (array == NULL || _devices_lock == NULL) return;
    if (xSemaphoreTake(_devices_lock, pdMS_TO_TICKS(100)) != pdTRUE) return;
    for (int i = 0; i < DEVICE_TABLE_SIZE; i++) {
        if (_devices[i].peer == NULL) continue;
        cJSON* dev = cJSON_CreateObject();
        if (dev == NULL) break;
        cJSON_AddStringToObject(dev, "name", _devices[i].name);
        cJSON_AddStringToObject(dev, "plugin", _devices[i].plugin);
        cJSON_AddItemToArray(array, dev);
    }
    xSemaphoreGive(_devices_lock);
}

static int on_tx_complete(
    uint16_t conn_handle, const struct ble_gatt_error* error, struct ble_gatt_attr* attr, void* arg
) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)arg;
    if (!ctx) return 0;

    if (error->status != 0) {
        ESP_LOGW(TAG, "TX failed: status=%d", error->status);
    }

    ctx->tx_retry_count = 0;
    ctx_proc_done(ctx, CTX_PROC_TX);
    return 0;
}

// The connection has ended (the plugin task has not released it yet) or Bluetooth is stopped:
// call nothing in NimBLE for it.
static bool ctx_detached(const ble_conn_ctx_t* ctx) {
    return ctx->peer == NULL || ctx->peer->conn_handle == BLE_HS_CONN_HANDLE_NONE ||
           !bluetooth_manager_is_running();
}

bool plugin_driver_ctx_connected(const ble_conn_ctx_t* ctx) {
    return ctx != NULL && !ctx_detached(ctx);
}

static void ctx_flush_tx(ble_conn_ctx_t* ctx) {
    if (!ctx || ctx->pending_len == 0 || ctx->pending_tx_flag || ctx_detached(ctx)) return;

    // EBUSY backoff: don't hammer NimBLE while a prior GATT op is finishing
    if (ctx->retry_after && xTaskGetTickCount() < ctx->retry_after) return;

    if (xSemaphoreTake(ctx->tx_mutex, 1000UL / portTICK_PERIOD_MS)) {
        char buffer[PLUGIN_DRIVER_TX_MAX];
        int len = ctx->pending_len;
        bool use_no_rsp = ctx->use_write_no_rsp;
        uint16_t handle = ctx->pending_handle;

        memcpy(buffer, ctx->pending_tx, len);
        buffer[len] = '\0';

        ctx->pending_len = 0;
        ctx->pending_handle = 0;
        xSemaphoreGive(ctx->tx_mutex);

        int rc;
        if (handle != 0) {
            // Characteristic chosen with ble_use_characteristic().
            bool can_no_rsp = ctx->tx_select_props & BLE_GATT_CHR_PROP_WRITE_NO_RSP;
            bool can_rsp = ctx->tx_select_props & BLE_GATT_CHR_PROP_WRITE;

            if ((use_no_rsp && can_no_rsp) || !can_rsp) {
                use_no_rsp = true;
                rc = ble_gattc_write_no_rsp_flat(ctx->peer->conn_handle, handle, buffer, len);
            } else {
                use_no_rsp = false;
                ctx->pending_tx_flag = true;
                rc = ble_gattc_write_flat(
                    ctx->peer->conn_handle, handle, buffer, len, on_tx_complete, ctx
                );
            }
        } else if (use_no_rsp && ctx->has_tx_no_rsp_chr) {
            rc = ble_gattc_write_no_rsp_flat(
                ctx->peer->conn_handle, ctx->tx_no_rsp_chr.val_handle, buffer, len
            );
        } else if (ctx->has_tx_chr) {
            ctx->pending_tx_flag = true;
            rc = ble_gattc_write_flat(
                ctx->peer->conn_handle, ctx->tx_chr.val_handle, buffer, len, on_tx_complete, ctx
            );
        } else {
            ESP_LOGW(TAG, "flush: no suitable write characteristic");
            return;
        }

        switch (ble_tx_outcome(rc, ctx->tx_retry_count, PLUGIN_DRIVER_TX_MAX_RETRIES)) {
        case BLE_TX_SENT:
            ctx->retry_after = 0;
            ctx->tx_retry_count = 0;
            if (use_no_rsp) ctx->pending_tx_flag = false;

            if (handle != 0) {
                ESP_LOGD(TAG, "TX: %d bytes to handle %u", len, handle);
            } else {
                ESP_LOGI(TAG, "TX: %.*s", len, buffer);
            }
            break;

        case BLE_TX_RETRY:
            // NimBLE is out of GATT procedures or buffers, or busy: this passes. The frame goes
            // back in the queue (so ble_tx_busy() stays 1), unless the plugin has queued a newer
            // one meanwhile, which then goes out instead. If the mutex is held, a newer frame is
            // being queued right now.
            ctx->pending_tx_flag = false;
            ctx->tx_retry_count++;

            if (xSemaphoreTake(ctx->tx_mutex, pdMS_TO_TICKS(10))) {
                if (ble_tx_requeue(ctx->pending_len)) {
                    memcpy(ctx->pending_tx, buffer, len);
                    ctx->pending_len = len;
                    ctx->use_write_no_rsp = use_no_rsp;
                    ctx->pending_handle = handle;
                }

                xSemaphoreGive(ctx->tx_mutex);
            }

            ctx->retry_after = xTaskGetTickCount() + pdMS_TO_TICKS(50);
            ESP_LOGD(
                TAG,
                "BLE busy (rc=%d), retry %d/%d",
                rc,
                ctx->tx_retry_count,
                PLUGIN_DRIVER_TX_MAX_RETRIES
            );
            break;

        case BLE_TX_GIVE_UP:
            ESP_LOGW(
                TAG, "Write dropped after %d retries (rc=%d, BLE busy)", ctx->tx_retry_count, rc
            );
            ctx->pending_tx_flag = false;
            ctx->tx_retry_count = 0;
            ctx->retry_after = 0;
            break;

        case BLE_TX_FAILED:
        default:
            // Not connected any more, or a write NimBLE refuses: waiting would not help.
            ESP_LOGW(TAG, "Write failed: rc=%d", rc);
            ctx->pending_tx_flag = false;
            ctx->tx_retry_count = 0;
            ctx->retry_after = 0;
            break;
        }
    } else {
        ESP_LOGW(TAG, "flush: timeout waiting for TX mutex");
    }
}

/**
 * @brief Queue data into the BLE TX buffer
 *
 * Routes through the async TX pipe. The wait_response parameter selects
 * between write-with-response and write-no-response GATT semantics.
 */
static int ble_io_write(void* device, const void* data, size_t len, bool wait_response) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)device;
    if (!ctx || !ctx->peer) return -1;

    if (wait_response && !ctx->has_tx_chr) return -1;
    if (!wait_response && !ctx->has_tx_no_rsp_chr && !ctx->has_tx_chr) return -1;

    if ((int)len >= PLUGIN_DRIVER_TX_MAX) {
        ESP_LOGW(TAG, "ble_io_write: data too long (%d >= %d)", (int)len, PLUGIN_DRIVER_TX_MAX);
        len = PLUGIN_DRIVER_TX_MAX - 1;
    }

    if (xSemaphoreTake(ctx->tx_mutex, 1000UL / portTICK_PERIOD_MS)) {
        memcpy(ctx->pending_tx, data, len);
        ctx->pending_tx[len] = '\0';
        ctx->pending_len = (int)len;
        ctx->use_write_no_rsp = false;
        // A new frame gets its own retries (a pause already running is kept): the last frame
        // of a sequence, often speed 0, must not inherit the retries an older one used up.
        ctx->tx_retry_count = 0;
        xSemaphoreGive(ctx->tx_mutex);
        return 0;
    }

    ESP_LOGW(TAG, "ble_io_write: timeout waiting for TX mutex");
    return -1;
}

/**
 * @brief Free the backend connector
 */
static void ble_io_close(void* device) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)device;
    if (!ctx) return;

    ESP_LOGI(TAG, "Closing BLE context for '%s'", ctx->peer ? ctx->peer->name : "?");

    if (ctx->peer) {
        ctx->peer->driver_state = NULL;
    }

    if (ctx->tx_mutex) {
        vSemaphoreDelete(ctx->tx_mutex);
        ctx->tx_mutex = NULL;
    }

    // NimBLE fails every outstanding GATT procedure (calling back with ctx) before it reports the
    // disconnect, so these are clear by now. They stay set only if the plugin task started a
    // procedure in the instant the link went down, or the stack is being stopped. While the stack
    // that runs the procedure is up it still calls back (after its timeout, about 30 s), so the
    // context must outlive that: its last callback frees it (ctx_proc_done), or
    // plugin_driver_bluetooth_stopped() does. If that stack has stopped since, nothing calls
    // back and the context goes now.
    bool keep = false;

    portENTER_CRITICAL(&_ctx_lock);
    if ((ctx->pending_tx_flag || ctx->op_running != BLE_OP_NONE) && ctx->stack_run == _stack_run) {
        ctx->peer = NULL;
        ctx->orphaned = true;
        ctx->next_orphan = _orphans;
        _orphans = ctx;
        keep = true;
    }
    portEXIT_CRITICAL(&_ctx_lock);

    if (keep) {
        ESP_LOGW(TAG, "GATT operation still pending at close; its callback frees the context");
        return;
    }

    free(ctx);
}

/**
 * @brief Static I/O backend vtable for BLE connections
 */
static const mta_io_backend_t _ble_io_backend = {
    .write = ble_io_write,
    .read = NULL,
    .close = ble_io_close,
};

/**
 * Run a handler of one toy's plugin, if it has one. A failure counts against this toy only
 * (orgasm_control_plugin_error): another with the same plugin may have the motor.
 */
static void dispatch_to(mta_driver_instance_t* instance, const char* event, int arg) {
    if (!mta_event_has_handler(mta_driver_instance_get_plugin(instance), event)) return;
    if (mta_driver_instance_dispatch(instance, event, arg, NULL) != 0) {
        orgasm_control_plugin_error(mta_driver_instance_get_device(instance));
    }
}

typedef struct {
    const char* event;
    int arg;
} dispatch_all_t;

static void dispatch_all_cb(mta_driver_instance_t* instance, void* arg) {
    const dispatch_all_t* d = (const dispatch_all_t*)arg;
    dispatch_to(instance, d->event, d->arg);
}

static void dispatch_to_all(const char* event, int arg) {
    dispatch_all_t d = { .event = event, .arg = arg };
    mta_driver_instance_foreach(dispatch_all_cb, &d);
}

static void plugin_driver_dispatch_event(const char* event, int event_arg_int) {
    // Map firmware event names to plugin event names
    const char* plugin_event = NULL;

    if (strcmp(event, "EVT_SPEED_CHANGE") == 0) {
        plugin_event = "speed_change";
    } else if (strcmp(event, "EVT_AROUSAL_CHANGE") == 0) {
        plugin_event = "arousal_change";
    } else if (strcmp(event, "EVT_ORGASM_DENIAL") == 0) {
        plugin_event = "orgasm_denial";
    } else if (strcmp(event, "EVT_ORGASM_PERMIT") == 0) {
        plugin_event = "orgasm_permit";
    } else if (strcmp(event, "EVT_ORGASM_START") == 0) {
        plugin_event = "orgasm_start";
    } else if (strcmp(event, "EVT_EDGE_START") == 0) {
        plugin_event = "edge_start";
    }

    if (!plugin_event) return;

    // Raised from inside a plugin's handler: sent to the instances once that handler has
    // returned (before the next instance's handler, when it came from one), as
    // action_manager_dispatch_event does for plugins. None of these events is raised from a
    // handler today (EVT_SPEED_CHANGE comes from the control step, outside any). Keep it so:
    // past mt-actions' budget a kept dispatch is dropped, and a dropped speed_change(0) would
    // leave a toy running.
    if (mta_defer_dispatch(plugin_driver_dispatch_event, event, event_arg_int)) return;

    dispatch_to_all(plugin_event, event_arg_int);
}

/**
 * mode_set and user_stop for the drivers. The mode is often set from inside a plugin's handler,
 * where an event is kept for later and one too many is dropped (mta_defer_dispatch), and a driver
 * that misses mode_set 0 does not end a pattern of its own. So they are only noted here, on any task,
 * and the next plugin_driver_tick() delivers them: the mode as it is then, with a 0 before it if
 * manual mode was set in between, and then the stop.
 */
static portMUX_TYPE _notes_lock = portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool mode, manual, stop;
    int latest;
} _notes;

static void note_event_handler(
    const char* event, void* event_arg_ptr, int event_arg_int, void* handler_arg
) {
    (void)event_arg_ptr;
    (void)handler_arg;
    bool stop = strcmp(event, "EVT_USER_STOP") == 0;
    portENTER_CRITICAL(&_notes_lock);
    if (stop) {
        _notes.stop = true;
    } else {
        _notes.mode = true;
        _notes.latest = event_arg_int;
        if (event_arg_int == OC_MANUAL_CONTROL) _notes.manual = true;
    }
    portEXIT_CRITICAL(&_notes_lock);
}

// Plugin task.
static void deliver_notes(void) {
    portENTER_CRITICAL(&_notes_lock);
    bool mode = _notes.mode, manual = _notes.manual, stop = _notes.stop;
    int latest = _notes.latest;
    _notes.mode = _notes.manual = _notes.stop = false;
    portEXIT_CRITICAL(&_notes_lock);

    if (manual) dispatch_to_all("mode_set", OC_MANUAL_CONTROL);
    if (mode && !(manual && latest == OC_MANUAL_CONTROL)) dispatch_to_all("mode_set", latest);
    if (stop) dispatch_to_all("user_stop", 0);
}

static void plugin_driver_event_handler(
    const char* event, void* event_arg_ptr, int event_arg_int, void* handler_arg
) {
    (void)event_arg_ptr;
    (void)handler_arg;
    plugin_driver_dispatch_event(event, event_arg_int);
}

void plugin_driver_init(void) {
    ESP_LOGI(TAG, "Plugin driver subsystem initialized");
    if (_devices_lock == NULL) _devices_lock = xSemaphoreCreateMutex();
    event_manager_register_handler(EVT_MODE_SET, note_event_handler, NULL);
    event_manager_register_handler(EVT_USER_STOP, note_event_handler, NULL);
    event_manager_register_handler(EVT_SPEED_CHANGE, plugin_driver_event_handler, NULL);
    event_manager_register_handler(EVT_AROUSAL_CHANGE, plugin_driver_event_handler, NULL);
    event_manager_register_handler(EVT_ORGASM_DENIAL, plugin_driver_event_handler, NULL);
    event_manager_register_handler(EVT_ORGASM_PERMIT, plugin_driver_event_handler, NULL);
    event_manager_register_handler(EVT_ORGASM_START, plugin_driver_event_handler, NULL);
    event_manager_register_handler(EVT_EDGE_START, plugin_driver_event_handler, NULL);
}

static bool try_claim(peer_t* peer) {
    size_t plugin_count = action_manager_get_plugin_count();

    for (size_t i = 0; i < plugin_count; i++) {
        mta_plugin_t* plugin = action_manager_get_plugin(i);
        if (!plugin) continue;

        const char* type = mta_plugin_get_type(plugin);
        if (!type || strcmp(type, "ble_driver") != 0) continue;

        // Check if this peer already has an active driver instance
        if (peer->driver_state != NULL) continue;

        // Check BLE name match
        const char* ble_name = mta_plugin_get_match_ble_name(plugin);
        const char* ble_prefix = mta_plugin_get_match_ble_name_prefix(plugin);
        bool matched = false;

        if (ble_name && strcmp(peer->name, ble_name) == 0) {
            matched = true;
        } else if (ble_prefix && strncmp(peer->name, ble_prefix, strlen(ble_prefix)) == 0) {
            matched = true;
        }

        if (!matched) continue;

        ESP_LOGI(
            TAG,
            "Plugin '%s' matched peer '%s'",
            mta_plugin_get_name(plugin) ? mta_plugin_get_name(plugin) : "?",
            peer->name
        );

        // GATT service discovery
        int rc = bluetooth_manager_discover_all(peer);
        if (rc != 0) {
            ESP_LOGW(TAG, "Service discovery failed: rc=%d", rc);
            return false;
        }

        // Scan for write characteristics
        struct ble_gatt_chr* write_chr = NULL;
        struct ble_gatt_chr* write_no_rsp_chr = NULL;

        struct peer_svc_node* svc = peer->svcs;
        while (svc != NULL) {
            struct peer_chr_node* chr = svc->chrs;
            while (chr != NULL) {
                uint8_t prop = chr->chr.properties;
                if ((prop & BLE_GATT_CHR_PROP_WRITE) && !write_chr) {
                    write_chr = &chr->chr;
                }
                if ((prop & BLE_GATT_CHR_PROP_WRITE_NO_RSP) && !write_no_rsp_chr) {
                    write_no_rsp_chr = &chr->chr;
                }
                chr = chr->next;
            }
            svc = svc->next;
        }

        if (!write_chr && !write_no_rsp_chr) {
            ESP_LOGW(TAG, "No writable characteristics found for '%s'", peer->name);
            return false;
        }

        // Allocate BLE connection context
        ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)calloc(1, sizeof(ble_conn_ctx_t));
        if (!ctx) return false;

        ctx->peer = peer;
        ctx->stack_run = _stack_run; // changes only on this (main) task
        ctx->tx_mutex = xSemaphoreCreateMutex();
        ctx->pending_tx_flag = false;
        ctx->pending_len = 0;
        ctx->retry_after = 0;
        ctx->tx_retry_count = 0;

        if (write_chr) {
            ctx->tx_chr = *write_chr;
            ctx->has_tx_chr = true;
        }
        if (write_no_rsp_chr) {
            ctx->tx_no_rsp_chr = *write_no_rsp_chr;
            ctx->has_tx_no_rsp_chr = true;
        }

        // Create driver instance: device = ctx so I/O backend callbacks
        // receive the ble_conn_ctx_t directly. The peer_t* is reachable
        // via ctx->peer, and peer->driver_state points back to the instance.
        mta_driver_instance_t* instance = mta_driver_instance_create(plugin, ctx, &_ble_io_backend);
        if (!instance) {
            vSemaphoreDelete(ctx->tx_mutex);
            free(ctx);
            return false;
        }

        // Set scope user_data to the ble_conn_ctx_t so bleWrite can find the TX pipe
        mta_scope_set_user_data(mta_driver_instance_get_scope(instance), ctx);

        // Cross-link: peer -> driver instance
        peer->driver_state = (void*)instance;

        // Register in global instance list
        mta_driver_instance_add(instance);

        // Fire connect event
        dispatch_to(instance, "connect", 0);
        ctx->tell_speed = true;
        _device_bound(peer, mta_plugin_get_name(plugin));

        ESP_LOGI(
            TAG,
            "Connection bound: write=%s, write_no_rsp=%s",
            write_chr ? "yes" : "no",
            write_no_rsp_chr ? "yes" : "no"
        );

        return true;
    }

    return false;
}

void plugin_driver_claim_begin(peer_t* peer) {
    portENTER_CRITICAL(&_release_lock);
    _claiming = peer;
    portEXIT_CRITICAL(&_release_lock);
}

void plugin_driver_claim_end(void) {
    // A peer queued meanwhile is released on the next tick.
    portENTER_CRITICAL(&_release_lock);
    _claiming = NULL;
    portEXIT_CRITICAL(&_release_lock);
}

// Main task, inside claim_begin .. claim_end: the plugin task does not free peer meanwhile.
bool plugin_driver_try_claim(peer_t* peer) {
    bool claimed = try_claim(peer);

    // No driver: drop the link (a no-op if it has already gone). The plugin task then frees peer.
    if (!claimed) bluetooth_manager_disconnect(peer);
    return claimed;
}

// _release_lock held. Marks the peer disconnected (no further TX or GATT procedure starts for
// it) and queues it for the plugin task, once.
static void queue_released_locked(peer_t* peer) {
    peer->conn_handle = BLE_HS_CONN_HANDLE_NONE;

    for (peer_t* it = _released; it != NULL; it = it->next_released) {
        if (it == peer) return;
    }

    peer->next_released = _released;
    _released = peer;
}

// NimBLE host task.
void plugin_driver_peer_disconnected(peer_t* peer) {
    if (peer == NULL) return;

    portENTER_CRITICAL(&_release_lock);
    queue_released_locked(peer);
    portEXIT_CRITICAL(&_release_lock);
}

// Main task, after nimble_port_stop(): the stack has stopped and calls back no more.
void plugin_driver_bluetooth_stopped(void) {
    // Contexts closed with a procedure in flight that the stack never finished. Those closed from
    // here on see the new _stack_run and are freed at once.
    portENTER_CRITICAL(&_ctx_lock);
    ble_conn_ctx_t* orphan = _orphans;
    _orphans = NULL;
    _stack_run++;
    portEXIT_CRITICAL(&_ctx_lock);

    while (orphan != NULL) {
        ble_conn_ctx_t* next = orphan->next_orphan;
        free(orphan);
        orphan = next;
    }
}

static peer_t* take_released(void) {
    peer_t* peer = NULL;

    portENTER_CRITICAL(&_release_lock);
    for (peer_t** link = &_released; *link != NULL; link = &(*link)->next_released) {
        if (*link == _claiming) continue;
        peer = *link;
        *link = peer->next_released;
        peer->next_released = NULL;
        break;
    }
    portEXIT_CRITICAL(&_release_lock);

    return peer;
}

// Plugin task. Runs even after skipped ticks (update mode): the queue holds every ended
// connection until then, and bluetooth_manager_has_connections() counts them meanwhile.
static void release_disconnected(void) {
    peer_t* peer;

    while ((peer = take_released()) != NULL) {
        mta_driver_instance_t* instance = (mta_driver_instance_t*)peer->driver_state;

        if (instance != NULL) {
            ESP_LOGI(TAG, "Releasing connection for '%s'", peer->name);
            // Unlinks it, waits until no other task is using it, fires "disconnect", closes the
            // BLE context (ble_io_close), frees the scope and the instance.
            const void* ctx = mta_driver_instance_get_device(instance);
            mta_driver_instance_destroy(instance);
            // If this toy's plugin had the motor (its "disconnect" handler may have given it back),
            // nothing runs it any more: stopped. ctx is freed, only its address is compared.
            orgasm_control_plugin_gone(ctx);
            _device_released(peer);
        }

        bluetooth_manager_free_peer(peer);
    }
}

typedef struct {
    peer_t* peer;
} disconnect_find_t;

static void disconnect_cb(mta_driver_instance_t* instance, void* arg) {
    disconnect_find_t* f = (disconnect_find_t*)arg;
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(instance);
    if (f->peer == NULL || ctx == NULL || ctx->peer != f->peer) return;

    // Still bound, so not freed: that happens only after its instance is gone, and the walk pins
    // the instance here. ble_gap_terminate does not wait for the host task.
    bluetooth_manager_disconnect(f->peer);
    f->peer = NULL;
}

void plugin_driver_disconnect_peer(peer_t* peer) {
    disconnect_find_t f = { .peer = peer };
    mta_driver_instance_foreach(disconnect_cb, &f);
    if (f.peer != NULL) ESP_LOGI(TAG, "disconnect: accessory already gone");
}

static void ctx_start_op(ble_conn_ctx_t* ctx);
static void rx_deliver_all(void);

// For plugin_driver_wait_sent(): ticks done, and whether a write was queued or unanswered after
// the last tick's flush. Written by the plugin task only.
static volatile uint32_t _ticks;
static volatile bool _tx_waiting;

static void tick_flush_cb(mta_driver_instance_t* instance, void* arg) {
    bool* waiting = (bool*)arg;
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(instance);
    if (!ctx) return;
    ctx_flush_tx(ctx);
    if ((ctx->pending_len > 0 || ctx->pending_tx_flag) && !ctx_detached(ctx)) *waiting = true;
    ctx_start_op(ctx);
}

typedef struct {
    int64_t now_ms;
} tick_dispatch_ctx_t;

static void tick_dispatch_cb(mta_driver_instance_t* instance, void* arg) {
    tick_dispatch_ctx_t* tctx = (tick_dispatch_ctx_t*)arg;
    dispatch_to(instance, "tick", (int)tctx->now_ms);
}

// Plugin task: the present speed for a toy that has just connected (ble_conn_ctx_t.tell_speed).
static void tell_speed_cb(mta_driver_instance_t* instance, void* arg) {
    (void)arg;
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(instance);
    if (!ctx || !ctx->tell_speed || ctx->pending_len > 0 || ctx->pending_tx_flag ||
        ctx->op_requested != BLE_OP_NONE || ctx->op_running != BLE_OP_NONE) {
        return;
    }
    uint8_t speed = eom_hal_get_motor_speed();
    dispatch_to(instance, "speed_change", speed);
    // Changed meanwhile: the control step's own event may have come before this one. Again, then.
    ctx->tell_speed = eom_hal_get_motor_speed() != speed;
}

void plugin_driver_tick(void) {
    // Connections that ended since the last tick: disconnect handlers, then free.
    release_disconnected();

    // A stop or a new mode, before anything the plugins send for the old one.
    deliver_notes();

    // Deliver a finished plugin HTTP request made by a driver instance.
    action_http_poll(true);

    // Flush pending BLE TX for all active driver connections.
    bool waiting = false;
    mta_driver_instance_foreach(tick_flush_cb, &waiting);
    _tx_waiting = waiting;

    // Deliver reads, notifications and procedure results (ble_read, ble_notify, ...).
    rx_deliver_all();

    // Dispatch "tick" to all driver instances so time-based plugin logic can run.
    // $arg is milliseconds since boot (wraps at ~24 days; honestly if someone has
    // been edging for that long, you should probably check in on them. Make sure
    // they're drinking water.
    //
    // TODO: Promote "tick" to a built-in mt-actions platform event so that any
    // host embedding mt-actions dispatches it automatically without per-product
    // boilerplate.
    tick_dispatch_ctx_t tctx = { .now_ms = esp_timer_get_time() / 1000LL };
    mta_driver_instance_foreach(tick_dispatch_cb, &tctx);
    mta_driver_instance_foreach(tell_speed_cb, NULL);
    _ticks++;
}

static void any_connected_cb(mta_driver_instance_t* instance, void* arg) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(instance);
    if (ctx && !ctx_detached(ctx)) *(bool*)arg = true;
}

bool plugin_driver_wait_sent(uint32_t timeout_ms) {
    bool connected = false;
    mta_driver_instance_foreach(any_connected_cb, &connected);
    if (!connected) return true;

    // The tick under way may be past its flush, and a plugin may write only in the next one's
    // "tick" handler: the third tick's flush is the first that surely had everything. A plugin
    // that writes from "tick" every 100 ms (coyote) needs the shortest wait.
    const TickType_t least = pdMS_TO_TICKS(150);
    TickType_t start = xTaskGetTickCount();
    uint32_t first = _ticks;
    for (;;) {
        TickType_t waited = xTaskGetTickCount() - start;
        if (waited >= least && _ticks - first >= 3 && !_tx_waiting) return true;
        if (waited >= pdMS_TO_TICKS(timeout_ms)) {
            ESP_LOGW(TAG, "Writes still waiting after %u ms", (unsigned)timeout_ms);
            return false;
        }
        vTaskDelay(1);
    }
}

typedef struct {
    plugin_driver_enum_cb_t cb;
    void* arg;
} enum_ctx_t;

static void enum_cb(mta_driver_instance_t* instance, void* arg) {
    enum_ctx_t* ectx = (enum_ctx_t*)arg;
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(instance);
    if (ctx && !ctx_detached(ctx)) ectx->cb(ctx->peer, ectx->arg);
}

void plugin_driver_enumerate(plugin_driver_enum_cb_t cb, void* arg) {
    if (!cb) return;
    enum_ctx_t ectx = { .cb = cb, .arg = arg };
    mta_driver_instance_foreach(enum_cb, &ectx);
}

bool plugin_driver_can_handle_name(const char* name) {
    if (!name) return false;

    // Scan results come on the Bluetooth host task: a plugin replaced meanwhile by pluginInstall
    // is not freed while this walks the list.
    bool found = false;
    action_manager_read_begin();
    size_t plugin_count = action_manager_get_plugin_count();

    for (size_t i = 0; i < plugin_count && !found; i++) {
        mta_plugin_t* plugin = action_manager_get_plugin(i);
        if (!plugin) continue;

        const char* type = mta_plugin_get_type(plugin);
        if (!type || strcmp(type, "ble_driver") != 0) continue;

        const char* ble_name = mta_plugin_get_match_ble_name(plugin);
        const char* ble_prefix = mta_plugin_get_match_ble_name_prefix(plugin);

        if (ble_name && strcmp(name, ble_name) == 0) found = true;
        if (ble_prefix && strncmp(name, ble_prefix, strlen(ble_prefix)) == 0) found = true;
    }
    action_manager_read_end();

    return found;
}

// =============================================================================================
// Opt-in GATT extensions: characteristic selection, reads, notifications, encryption, MTU.
//
// NimBLE callbacks run on the NimBLE host task. They never call into mt-actions: results are
// queued and delivered as plugin events from plugin_driver_tick() on the plugin task, the same
// task that runs every other driver event.
// =============================================================================================

typedef enum {
    RX_READ = 1,
    RX_NOTIFY,
    RX_SUBSCRIBED,
    RX_SECURED,
    RX_MTU,
} rx_kind_t;

typedef struct {
    uint16_t conn_handle;
    uint16_t attr_handle;
    int16_t value; // >= 0 result (length, MTU, 0 = ok) or negative error
    uint8_t kind;  // rx_kind_t
    uint8_t len;
    uint8_t data[PLUGIN_DRIVER_RX_MAX];
} rx_item_t;

#define RX_QUEUE_LEN 6

static QueueHandle_t _rx_queue = NULL;
static rx_item_t* _rx_item = NULL;              // item being delivered (plugin task only)
static const rx_item_t* _rx_current = NULL;      // non-NULL during delivery
static ble_conn_ctx_t* _rx_current_ctx = NULL;

// Created on first use by a plugin, so devices without such plugins spend nothing on it.
static bool rx_queue_ensure(void) {
    if (_rx_item == NULL) _rx_item = calloc(1, sizeof(rx_item_t));
    if (_rx_item != NULL && _rx_queue == NULL) {
        _rx_queue = xQueueCreate(RX_QUEUE_LEN, sizeof(rx_item_t));
    }
    return _rx_queue != NULL;
}

static void rx_push(
    uint16_t conn_handle, rx_kind_t kind, uint16_t attr_handle, int value, const uint8_t* data,
    int len
) {
    if (_rx_queue == NULL) return;

    rx_item_t item = {
        .conn_handle = conn_handle,
        .attr_handle = attr_handle,
        .value = (int16_t)(value < -32768 ? -32768 : value > 32767 ? 32767 : value),
        .kind = kind,
        .len = 0,
    };

    if (data != NULL && len > 0) {
        item.len = len > PLUGIN_DRIVER_RX_MAX ? PLUGIN_DRIVER_RX_MAX : len;
        memcpy(item.data, data, item.len);
    }

    if (xQueueSend(_rx_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "RX queue full, dropped %s", kind == RX_NOTIFY ? "notification" : "result");
    }
}

static int nimble_err(int status) {
    return status > 0 ? -status : (status == 0 ? -1 : status);
}

// --- UUIDs -----------------------------------------------------------------------------------

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// 0000xxxx-0000-1000-8000-00805f9b34fb, little-endian, without the 32-bit part (bytes 12..15).
static const uint8_t BT_BASE_UUID_LE[12] = {
    0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00,
};

// Express Bluetooth-base 128-bit UUIDs as 16/32-bit so either spelling matches.
static void uuid_normalize(ble_uuid_any_t* u) {
    if (u->u.type != BLE_UUID_TYPE_128) return;
    if (memcmp(u->u128.value, BT_BASE_UUID_LE, sizeof(BT_BASE_UUID_LE)) != 0) return;

    uint32_t v = u->u128.value[12] | (u->u128.value[13] << 8) | (u->u128.value[14] << 16) |
                 ((uint32_t)u->u128.value[15] << 24);

    if (v <= 0xffff) {
        u->u16.u.type = BLE_UUID_TYPE_16;
        u->u16.value = (uint16_t)v;
    } else {
        u->u32.u.type = BLE_UUID_TYPE_32;
        u->u32.value = v;
    }
}

static bool uuid_parse(const char* s, ble_uuid_any_t* out) {
    if (s == NULL) return false;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;

    size_t n = strlen(s);

    if (n == 4 || n == 8) {
        uint32_t v = 0;
        for (size_t i = 0; i < n; i++) {
            int h = hexval(s[i]);
            if (h < 0) return false;
            v = (v << 4) | h;
        }

        if (n == 4) {
            out->u16.u.type = BLE_UUID_TYPE_16;
            out->u16.value = (uint16_t)v;
        } else {
            out->u32.u.type = BLE_UUID_TYPE_32;
            out->u32.value = v;
        }
        return true;
    }

    if (n == 36) {
        uint8_t be[16];
        int k = 0;

        for (size_t i = 0; i < n; i++) {
            if (i == 8 || i == 13 || i == 18 || i == 23) {
                if (s[i] != '-') return false;
                continue;
            }
            int hi = hexval(s[i]);
            int lo = hexval(s[++i]);
            if (hi < 0 || lo < 0 || k >= 16) return false;
            be[k++] = (hi << 4) | lo;
        }

        if (k != 16) return false;
        out->u128.u.type = BLE_UUID_TYPE_128;
        for (int i = 0; i < 16; i++) out->u128.value[i] = be[15 - i];
        uuid_normalize(out);
        return true;
    }

    return false;
}

const struct ble_gatt_chr* plugin_driver_find_chr(
    ble_conn_ctx_t* ctx, const char* uuid_text, uint16_t* end_handle
) {
    if (ctx == NULL || ctx->peer == NULL) return NULL;

    ble_uuid_any_t want;
    if (!uuid_parse(uuid_text, &want)) return NULL;

    for (struct peer_svc_node* svc = ctx->peer->svcs; svc != NULL; svc = svc->next) {
        for (struct peer_chr_node* chr = svc->chrs; chr != NULL; chr = chr->next) {
            ble_uuid_any_t have = chr->chr.uuid;
            uuid_normalize(&have);
            if (ble_uuid_cmp(&want.u, &have.u) != 0) continue;

            if (end_handle != NULL) {
                // Descriptors sit between this value handle and the next characteristic: the one
                // with the smallest handle above it, wherever it is in the list, which runs from
                // the last found to the first.
                uint16_t end = svc->svc.end_handle;
                for (struct peer_chr_node* it = svc->chrs; it != NULL; it = it->next) {
                    uint16_t def = it->chr.def_handle;
                    if (def > chr->chr.def_handle && def - 1 < end) end = def - 1;
                }
                *end_handle = end;
            }
            return &chr->chr;
        }
    }

    return NULL;
}

static const struct ble_gatt_chr* find_chr_by_handle(ble_conn_ctx_t* ctx, uint16_t val_handle) {
    if (ctx == NULL || ctx->peer == NULL) return NULL;

    for (struct peer_svc_node* svc = ctx->peer->svcs; svc != NULL; svc = svc->next) {
        for (struct peer_chr_node* chr = svc->chrs; chr != NULL; chr = chr->next) {
            if (chr->chr.val_handle == val_handle) return &chr->chr;
        }
    }

    return NULL;
}

const char* plugin_driver_rx_uuid(ble_conn_ctx_t* ctx, char* buf) {
    int len;
    uint16_t attr;
    buf[0] = '\0';
    if (plugin_driver_rx_data(ctx, &len, &attr) == NULL) return buf;

    const struct ble_gatt_chr* chr = find_chr_by_handle(ctx, attr);
    if (chr != NULL) ble_uuid_to_str(&chr->uuid.u, buf);
    return buf;
}

// --- GATT procedures (callbacks run on the NimBLE host task) --------------------------------

static int on_read(
    uint16_t conn_handle, const struct ble_gatt_error* error, struct ble_gatt_attr* attr, void* arg
) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)arg;

    if (error->status == 0 && attr != NULL) {
        int room = PLUGIN_DRIVER_RX_MAX - ctx->read_len;
        int len = OS_MBUF_PKTLEN(attr->om);
        if (len > room) len = room;
        if (len > 0) os_mbuf_copydata(attr->om, 0, len, ctx->read_buf + ctx->read_len);
        ctx->read_len += len;
        return 0; // keep reading (long read)
    }

    if (error->status == BLE_HS_EDONE) {
        rx_push(conn_handle, RX_READ, ctx->op_handle, ctx->read_len, ctx->read_buf, ctx->read_len);
    } else {
        rx_push(conn_handle, RX_READ, ctx->op_handle, nimble_err(error->status), NULL, 0);
    }

    ctx_proc_done(ctx, CTX_PROC_OP);
    return 0;
}

static int on_cccd_written(
    uint16_t conn_handle, const struct ble_gatt_error* error, struct ble_gatt_attr* attr, void* arg
) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)arg;

    if (error->status == 0) {
        if (ctx->op_cccd_value != 0) ctx->rx_enabled = true;
        rx_push(conn_handle, RX_SUBSCRIBED, ctx->op_handle, 0, NULL, 0);
    } else {
        rx_push(conn_handle, RX_SUBSCRIBED, ctx->op_handle, nimble_err(error->status), NULL, 0);
    }

    ctx_proc_done(ctx, CTX_PROC_OP);
    return 0;
}

static int on_dsc(
    uint16_t conn_handle, const struct ble_gatt_error* error, uint16_t chr_val_handle,
    const struct ble_gatt_dsc* dsc, void* arg
) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)arg;

    if (error->status == 0 && dsc != NULL) {
        if (ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) {
            ctx->op_cccd_handle = dsc->handle;
        }
        return 0;
    }

    int rc = error->status;

    if (rc == BLE_HS_EDONE) {
        if (ctx->op_cccd_handle == 0) {
            rc = BLE_HS_ENOENT;
        } else {
            uint8_t value[2] = { ctx->op_cccd_value & 0xff, ctx->op_cccd_value >> 8 };
            rc = ble_gattc_write_flat(
                conn_handle, ctx->op_cccd_handle, value, sizeof(value), on_cccd_written, ctx
            );
            if (rc == 0) return 0; // on_cccd_written finishes the procedure
        }
    }

    ESP_LOGW(TAG, "Subscribe failed: rc=%d", rc);
    rx_push(conn_handle, RX_SUBSCRIBED, ctx->op_handle, nimble_err(rc), NULL, 0);
    ctx_proc_done(ctx, CTX_PROC_OP);
    return 0;
}

static int on_mtu(uint16_t conn_handle, const struct ble_gatt_error* error, uint16_t mtu, void* arg) {
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)arg;
    rx_push(conn_handle, RX_MTU, 0, error->status == 0 ? mtu : nimble_err(error->status), NULL, 0);
    ctx_proc_done(ctx, CTX_PROC_OP);
    return 0;
}

int plugin_driver_request_op(ble_conn_ctx_t* ctx, ble_op_t op, uint16_t handle, uint16_t cccd_value) {
    if (ctx == NULL || !rx_queue_ensure()) return -1;
    if (ctx->op_requested != BLE_OP_NONE || ctx->op_running != BLE_OP_NONE) return -1;

    ctx->op_handle = handle;
    ctx->op_cccd_value = cccd_value;
    ctx->op_requested = op;
    return 0;
}

// Runs on the plugin task from plugin_driver_tick().
static void ctx_start_op(ble_conn_ctx_t* ctx) {
    if (ctx->op_requested == BLE_OP_NONE || ctx->op_running != BLE_OP_NONE) return;
    if (ctx_detached(ctx)) return;
    if (ctx->pending_tx_flag) return; // a write with response is in flight; start after it

    uint16_t conn = ctx->peer->conn_handle;
    ble_op_t op = ctx->op_requested;
    rx_kind_t kind = op == BLE_OP_READ ? RX_READ : op == BLE_OP_SUBSCRIBE ? RX_SUBSCRIBED : RX_MTU;
    int rc = 0;

    ctx->op_requested = BLE_OP_NONE;
    ctx->op_running = op;

    switch (op) {
    case BLE_OP_READ:
        ctx->read_len = 0;
        rc = ble_gattc_read_long(conn, ctx->op_handle, 0, on_read, ctx);
        break;

    case BLE_OP_SUBSCRIBE:
        ctx->op_cccd_handle = 0;
        rc = ble_gattc_disc_all_dscs(conn, ctx->op_handle, ctx->op_end_handle, on_dsc, ctx);
        break;

    case BLE_OP_MTU:
        rc = ble_gattc_exchange_mtu(conn, on_mtu, ctx);
        if (rc == BLE_HS_EALREADY) {
            // Already exchanged on this connection: report the current value.
            ctx->op_running = BLE_OP_NONE;
            rx_push(conn, RX_MTU, 0, ble_att_mtu(conn), NULL, 0);
            return;
        }
        break;

    default: ctx->op_running = BLE_OP_NONE; return;
    }

    if (rc == BLE_HS_EBUSY) {
        // Another ATT procedure is outstanding: try again on the next tick.
        ctx->op_running = BLE_OP_NONE;
        ctx->op_requested = op;
    } else if (rc != 0) {
        ctx->op_running = BLE_OP_NONE;
        rx_push(conn, kind, ctx->op_handle, nimble_err(rc), NULL, 0);
    }
}

// --- Encryption ------------------------------------------------------------------------------

int plugin_driver_secure(ble_conn_ctx_t* ctx) {
    if (ctx == NULL || ctx_detached(ctx) || !rx_queue_ensure()) return -1;

    uint16_t conn = ctx->peer->conn_handle;
    struct ble_gap_conn_desc desc;

    if (ble_gap_conn_find(conn, &desc) == 0 && desc.sec_state.encrypted) {
        rx_push(conn, RX_SECURED, 0, 0, NULL, 0);
        return 0;
    }

    // Bond with LE Secure Connections, "Just Works" (the EOM has no way to show or enter a
    // passkey). Set here, not at boot, so devices that never ask for this pair exactly as before.
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ctx->secure_requested = true;
    int rc = ble_gap_security_initiate(conn);

    if (rc == 0 || rc == BLE_HS_EALREADY) return 0; // result arrives via ENC_CHANGE

    ctx->secure_requested = false;
    return nimble_err(rc);
}

static ble_conn_ctx_t* peer_ctx(peer_t* peer) {
    if (peer == NULL || peer->driver_state == NULL) return NULL;
    return (ble_conn_ctx_t*)mta_driver_instance_get_device((mta_driver_instance_t*)peer->driver_state);
}

void plugin_driver_on_enc_change(peer_t* peer, int status) {
    ble_conn_ctx_t* ctx = peer_ctx(peer);

    if (status == BLE_HS_HCI_ERR(BLE_ERR_PINKEY_MISSING)) {
        // The peer forgot our bond (e.g. it was reset or revoked us). Drop ours as well so the
        // next ble_secure() pairs from scratch instead of failing the same way again.
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(peer->conn_handle, &desc) == 0) {
            ESP_LOGW(TAG, "Peer '%s' lost its bond; deleting ours", peer->name);
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
    }

    if (ctx == NULL || !ctx->secure_requested) return;
    ctx->secure_requested = false;
    rx_push(peer->conn_handle, RX_SECURED, 0, status == 0 ? 0 : nimble_err(status), NULL, 0);
}

// --- Notifications ---------------------------------------------------------------------------

void plugin_driver_on_notify(peer_t* peer, uint16_t attr_handle, struct os_mbuf* om) {
    ble_conn_ctx_t* ctx = peer_ctx(peer);
    if (ctx == NULL || !ctx->rx_enabled || _rx_queue == NULL || om == NULL) return;

    uint8_t data[PLUGIN_DRIVER_RX_MAX];
    int len = OS_MBUF_PKTLEN(om);
    if (len > PLUGIN_DRIVER_RX_MAX) len = PLUGIN_DRIVER_RX_MAX;
    os_mbuf_copydata(om, 0, len, data);

    rx_push(peer->conn_handle, RX_NOTIFY, attr_handle, len, data, len);
}

// --- Delivery (plugin task) ------------------------------------------------------------------

typedef struct {
    uint16_t conn_handle;
    mta_driver_instance_t* instance;
} find_conn_t;

static void find_conn_cb(mta_driver_instance_t* instance, void* arg) {
    find_conn_t* f = (find_conn_t*)arg;
    ble_conn_ctx_t* ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(instance);
    if (ctx && ctx->peer && ctx->peer->conn_handle == f->conn_handle) f->instance = instance;
}

static void rx_deliver_all(void) {
    if (_rx_queue == NULL) return;

    for (int i = 0; i < RX_QUEUE_LEN && xQueueReceive(_rx_queue, _rx_item, 0) == pdTRUE; i++) {
        find_conn_t f = { .conn_handle = _rx_item->conn_handle, .instance = NULL };
        mta_driver_instance_foreach(find_conn_cb, &f);
        if (f.instance == NULL) continue; // disconnected meanwhile

        const char* event = NULL;
        switch (_rx_item->kind) {
        case RX_READ: event = "ble_read"; break;
        case RX_NOTIFY: event = "ble_notify"; break;
        case RX_SUBSCRIBED: event = "ble_subscribed"; break;
        case RX_SECURED: event = "ble_secured"; break;
        case RX_MTU: event = "ble_mtu"; break;
        default: continue;
        }

        _rx_current = _rx_item;
        _rx_current_ctx = (ble_conn_ctx_t*)mta_driver_instance_get_device(f.instance);
        dispatch_to(f.instance, event, _rx_item->value);
        _rx_current = NULL;
        _rx_current_ctx = NULL;
    }
}

const uint8_t* plugin_driver_rx_data(ble_conn_ctx_t* ctx, int* len, uint16_t* attr_handle) {
    if (_rx_current == NULL || ctx == NULL || ctx != _rx_current_ctx) return NULL;
    if (_rx_current->kind != RX_READ && _rx_current->kind != RX_NOTIFY) return NULL;

    if (len) *len = _rx_current->len;
    if (attr_handle) *attr_handle = _rx_current->attr_handle;
    return _rx_current->data;
}
