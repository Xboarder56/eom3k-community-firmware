#ifndef __drivers__plugin_driver_h
#define __drivers__plugin_driver_h

#ifdef __cplusplus
extern "C" {
#endif

#include "bluetooth_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "mt_actions.h"
#include "util/ble_tx_queue.h"
#include <stdbool.h>

/**
 * @brief Maximum TX buffer size for plugin-driven BLE writes (one more than fits a write)
 */
#define PLUGIN_DRIVER_TX_MAX (BLE_TX_FRAME_MAX + 1)

/**
 * @brief Maximum bytes kept from one GATT read or notification
 */
#define PLUGIN_DRIVER_RX_MAX 128

/**
 * @brief GATT procedures a plugin can request (one at a time per connection)
 */
typedef enum {
    BLE_OP_NONE = 0,
    BLE_OP_READ,
    BLE_OP_SUBSCRIBE, // descriptor discovery, then CCCD write
    BLE_OP_MTU,
} ble_op_t;

/**
 * @brief BLE-specific connection context
 *
 * Owns the GATT characteristic handles and the async TX pipe for a single
 * BLE connection. Attached to an mta_driver_instance_t via the I/O backend
 * context pointer. Freed when the I/O backend close callback fires.
 */
typedef struct ble_conn_ctx {
    peer_t* peer; // BLE peer handle (not owned)

    // TX characteristics discovered during GATT service discovery
    struct ble_gatt_chr tx_chr;
    bool has_tx_chr;
    struct ble_gatt_chr tx_no_rsp_chr;
    bool has_tx_no_rsp_chr;

    // Async TX pipe: plugin writes queue here (plugin_driver_queue_tx, any task), flushed in tick
    ble_tx_queue_t tx_queue; // every access under tx_mutex
    SemaphoreHandle_t tx_mutex;
    bool pending_tx_flag;   // true = GATT write in flight
    TickType_t retry_after; // Tick count before which flush retries are suppressed

    // Connected just now: its plugin gets the present speed once ("speed_change", 0 included), when
    // the writes of its "connect" handler are out. A toy paired again may still be running.
    volatile bool tell_speed;

    // To be disconnected (any task sets leave_asked): the plugin task gives its plugin speed 0, and ends
    // the link once that has gone out (util/toy_leave.h).
    volatile bool leave_asked;
    bool leaving, left;
    TickType_t leave_since;
    uint32_t leave_tick;

    // Opt-in extensions (ble_use_characteristic, ble_read, ble_subscribe, ble_secure,
    // ble_request_mtu). All zero unless a plugin calls them, so existing drivers behave as before.
    uint16_t tx_select_handle; // write target chosen by ble_use_characteristic (0 = default)
    uint8_t tx_select_props;   // its GATT properties

    ble_op_t op_requested;   // waiting to start on the plugin task
    ble_op_t op_running;     // in flight in NimBLE
    uint16_t op_handle;      // characteristic value handle (read / subscribe)
    uint16_t op_end_handle;  // last handle to search for the CCCD (subscribe)
    uint16_t op_cccd_handle; // CCCD found by descriptor discovery
    uint16_t op_cccd_value;  // 0 off, 1 notify, 2 indicate
    uint8_t read_buf[PLUGIN_DRIVER_RX_MAX];
    uint16_t read_len;

    bool rx_enabled;       // route notifications/indications to the plugin
    bool secure_requested; // deliver ble_secured on the next encryption change

    // Closed while a GATT procedure was in flight: kept until its callback (plugin_driver.c).
    bool orphaned;
    uint32_t stack_run; // which run of the Bluetooth stack the context belongs to
    struct ble_conn_ctx* next_orphan;
} ble_conn_ctx_t;

/**
 * @brief Initialize the plugin driver subsystem.
 *
 * Registers event handlers for driver-relevant events (EVT_SPEED_CHANGE, etc.)
 * so that connected driver instances receive events through their persistent
 * scope rather than the generic action_manager broadcast.
 */
void plugin_driver_init(void);

/**
 * @brief Attempt to claim a BLE peer for a loaded ble_driver plugin.
 *
 * Iterates loaded plugins looking for type="ble_driver" with a matching
 * bleName or bleNamePrefix. If found, performs GATT service discovery,
 * creates a ble_conn_ctx_t and an mta_driver_instance_t, and fires the
 * plugin's "connect" event.
 *
 * Call only on the main task, right after bluetooth_manager_connect() succeeded, between
 * plugin_driver_claim_begin() and plugin_driver_claim_end(). If no plugin claims the peer, the
 * connection is terminated here; either way the caller must not touch the peer after
 * plugin_driver_claim_end() (it is freed on the plugin task once the link is down).
 *
 * @param peer BLE peer to claim
 * @return true if a plugin claimed the peer, false if no match
 */
bool plugin_driver_try_claim(peer_t* peer);

/**
 * @brief Keep a peer that is being connected and claimed (main task) from being freed.
 *
 * Call before bluetooth_manager_connect(): the link can drop as soon as it is up, and the plugin
 * task would otherwise free the peer before plugin_driver_try_claim() runs. A peer whose link
 * drops meanwhile stays queued and is released on the first tick after plugin_driver_claim_end(),
 * which must be called on every path (also when connecting failed, before freeing the peer).
 */
void plugin_driver_claim_begin(peer_t* peer);
void plugin_driver_claim_end(void);

/**
 * @brief Called by the GAP handler (NimBLE host task) when a connection has ended.
 *
 * Marks the peer as disconnected so no further GATT operation is started for it, and hands it
 * to the plugin task, which fires the plugin's "disconnect" event, frees the driver instance and
 * BLE context, and then frees the peer (bluetooth_manager_free_peer). No plugin code runs on the
 * host task, and nothing is freed while another task may still be using it.
 *
 * @param peer The connection's peer (takes ownership)
 */
void plugin_driver_peer_disconnected(peer_t* peer);

/**
 * @brief After nimble_port_stop() (main task): the stack calls back no more. Frees the BLE
 * contexts that were kept for a GATT procedure the stack never finished.
 */
void plugin_driver_bluetooth_stopped(void);

/**
 * @brief Request disconnection of a peer obtained from plugin_driver_enumerate().
 *
 * Safe even if the peer has gone away since it was enumerated: does nothing then. The plugin task does
 * it: the toy's plugin gets speed 0, and the link ends once that is sent, after 1 s at most.
 */
void plugin_driver_disconnect_peer(peer_t* peer);

/** "aa:bb:cc:dd:ee:ff" and its end. */
#define PLUGIN_DRIVER_ADDRESS_LEN 18
void plugin_driver_address(char out[PLUGIN_DRIVER_ADDRESS_LEN], const ble_addr_t* addr);

/**
 * @brief As plugin_driver_disconnect_peer(), for the bound device with this address.
 *
 * Any task; only asks. Works while the main task is held up.
 *
 * @return false if no bound device has the address
 */
bool plugin_driver_request_disconnect(const char* address);

/**
 * @brief Tick all active plugin connections.
 *
 * Releases connections that have ended, then flushes pending TX buffers for each connection.
 * Called from the plugin task loop.
 */
void plugin_driver_tick(void);

/**
 * @brief Wait until what the driver plugins have just queued has gone out.
 *
 * A plugin's write is only queued by its handler (on any task) and sent by plugin_driver_tick().
 * Call after an event that makes plugins write (EVT_SPEED_CHANGE), before blocking the main task
 * or dropping the link. Covers plugins that write from "tick" at up to 10 Hz. A write with
 * response has then been answered by the toy; one without is with the Bluetooth stack.
 *
 * Main task, not from a plugin's handler. Returns at once if no toy is connected.
 * @return false if writes were still pending after timeout_ms.
 */
bool plugin_driver_wait_sent(uint32_t timeout_ms);

/**
 * @brief Enumerate connected plugin-driven BLE peers.
 *
 * Calls cb for each active connection's peer, those being disconnected left out. The peer pointer is only valid during cb; to act
 * on it later use plugin_driver_disconnect_peer(), which checks it is still connected.
 *
 * @param cb Callback receiving each peer
 * @param arg Opaque argument passed through to cb
 */
typedef void (*plugin_driver_enum_cb_t)(peer_t* peer, void* arg);
void plugin_driver_enumerate(plugin_driver_enum_cb_t cb, void* arg);

/**
 * @brief Append one object per bound BLE device ({"name", "plugin", "address"}) to a cJSON array.
 *
 * Safe to call from any task: reads a small table kept by try_claim / release_peer rather
 * than walking live driver instances.
 */
void plugin_driver_list_devices(cJSON* array);

/**
 * @brief Pre-filter: check if any loaded ble_driver plugin can handle a device name.
 *
 * Used at scan time to avoid showing unpairable devices in the list.
 *
 * @param name Advertised BLE device name
 * @return true if at least one plugin matches
 */
bool plugin_driver_can_handle_name(const char* name);

/**
 * @brief Queue a write for a connection; the plugin task sends it (plugin_driver_tick).
 *
 * It goes to the characteristic chosen with ble_use_characteristic, or else to the default one,
 * as chosen at the time of this call. Only the newest write of each kind waits
 * (util/ble_tx_queue.h). At most BLE_TX_FRAME_MAX bytes are sent.
 *
 * @param no_response without response where the characteristic can
 * @return 0 if queued, -1 if the peer has no characteristic for it, -2 if the queue stayed locked
 */
int plugin_driver_queue_tx(ble_conn_ctx_t* ctx, const void* data, size_t len, bool no_response);

/**
 * @brief Whether a write is waiting to go out, or has not been answered yet. Any task.
 */
bool plugin_driver_tx_waiting(ble_conn_ctx_t* ctx);

/**
 * @brief What ble_tx_busy() tells a plugin: as plugin_driver_tx_waiting(), but false once the
 * Bluetooth stack has not taken the write BLE_TX_FAST_TRIES times (util/ble_tx_retry.h).
 */
bool plugin_driver_tx_busy(ble_conn_ctx_t* ctx);

/**
 * @brief Queue a GATT procedure for a connection (started from the plugin task).
 * @return 0 if queued, -1 if another procedure is pending or running
 */
int plugin_driver_request_op(ble_conn_ctx_t* ctx, ble_op_t op, uint16_t handle, uint16_t cccd_value);

/**
 * @brief Start link encryption (bonding with LE Secure Connections, "Just Works").
 * The result arrives as the plugin's "ble_secured" event.
 * @return 0 if started or already encrypted, negative NimBLE error otherwise
 */
int plugin_driver_secure(ble_conn_ctx_t* ctx);

/**
 * @brief Whether NimBLE may be called for this connection: it has not ended and Bluetooth is
 * running. A plugin's "disconnect" handler runs after the connection has ended (possibly after
 * Bluetooth was stopped), so actions that query the stack must check this first.
 */
bool plugin_driver_ctx_connected(const ble_conn_ctx_t* ctx);

/**
 * @brief Find a discovered characteristic by UUID text ("150A", "0x150A", 8-hex 32-bit, or a
 * 36-character 128-bit UUID). Returns NULL if the peer has no such characteristic.
 */
const struct ble_gatt_chr* plugin_driver_find_chr(
    ble_conn_ctx_t* ctx, const char* uuid_text, uint16_t* end_handle
);

/**
 * @brief Received data being delivered to a plugin (inside ble_read / ble_notify), or NULL.
 *
 * Only valid on the plugin task during dispatch, and only for the connection that is ctx.
 */
const uint8_t* plugin_driver_rx_data(ble_conn_ctx_t* ctx, int* len, uint16_t* attr_handle);

/**
 * @brief UUID text of the characteristic whose data is being delivered ("" if none).
 * @param buf At least BLE_UUID_STR_LEN bytes
 */
const char* plugin_driver_rx_uuid(ble_conn_ctx_t* ctx, char* buf);

/**
 * @brief Called by the GAP handler (NimBLE host task) for notifications and indications.
 */
void plugin_driver_on_notify(peer_t* peer, uint16_t attr_handle, struct os_mbuf* om);

/**
 * @brief Called by the GAP handler (NimBLE host task) when link encryption changes.
 */
void plugin_driver_on_enc_change(peer_t* peer, int status);

#ifdef __cplusplus
}
#endif

#endif
