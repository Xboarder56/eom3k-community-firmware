/**
 * Phone Link: phone control over Bluetooth LE (doc/BLE.md, protocol 1.0). Users see it as "Bluetooth
 * Remote".
 *
 * Threads. Everything that touches the phone's connection runs on the NimBLE host task: the GAP
 * callback, the GATT access callbacks, a 250 ms timer (lease, advertising, the deferred check
 * after encryption, the security and prompt timers, the command watchdog) and three events (send
 * the next frame, send a Live reading, apply a change). Other tasks only post those events and
 * read or set small fields under _mux, a critical section that takes no other lock and runs no
 * other code. Nothing posted after the stack stops: _active and _posts (phone_link_stack_stopped).
 *
 * Commands run where the WebSocket's run (D12, doc/BLE.md 13.7): on the web server's task when it
 * runs, else on a task of Phone Link's own, created at the first command and ended once the
 * phone has gone. The host task never waits for a command. Each message runs once: whoever runs
 * it first takes it from the job slot (state and dispatch number checked under _mux).
 *
 * Heap: a message being received (its announced size), the one waiting, replies until sent, and
 * up to 4 broadcasts of at most 512 bytes. The Stop write and Live readings need none.
 */
#include "system/phone_link.h"

#include "bluetooth_manager.h"
#include "config.h"
#include "data_logger.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "nimble/nimble_port.h"
#include "nvs.h"
#include "orgasm_control.h"
#include "orgasm_detection.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "assets/icons.h"
#include "system/motor_output.h"
#include "system/phone_link_ble.h"
#include "system/websocket_handler.h"
#include "ui/control_lock.h"
#include "ui/graphics.h"
#include "util/console_policy.h"
#include "util/json_print.h"
#include "util/phone_frame.h"
#include "util/phone_lease.h"
#include "util/phone_policy.h"
#include "util/phone_wire.h"
#include <string.h>

static const char* TAG = "phone_link";

extern uint16_t edging_stats_page_get_denial_count(void);

const char* const PHONE_LINK_LOCK_OWNER = "Bluetooth Remote";

// Below this much free heap a message is answered no_memory unparsed (doc/BLE.md 11.1).
#define PHONE_MIN_FREE_HEAP (16 * 1024)
// Broadcast queue (doc/BLE.md 7.2).
#define PHONE_BCAST_SLOTS 4
#define PHONE_BCAST_MAX 512
// Replies and top-level errors waiting to be sent: one per message at most, plus errors.
#define PHONE_REPLY_SLOTS 4
// Packet buffers that must stay free for a frame (7.2) and for a Live reading (7.3).
#define PHONE_MSYS_FRAME 6
#define PHONE_MSYS_LIVE 8
#define PHONE_SEND_LIMIT_MS 5000
#define PHONE_RETRY_MS 20
#define PHONE_FAST_ADV_MS 30000
// JSON readings over Bluetooth: at most 2 Hz (11.2).
#define PHONE_READINGS_MIN_INTERVAL_MS 500
// A command not taken by its executor within this time is dispatched again.
#define PHONE_JOB_WATCHDOG_MS 2000
// Phone Link's own command task (while the web server does not run).
#define PHONE_TASK_STACK 6144
// After a disconnect, the advertising interval is fast for 30 s (section 3).
#define PHONE_NVS_NAMESPACE "phone_link"
#define PHONE_LIST_MAX 2
// Tries, 250 ms apart, to ask the phone for its name while NimBLE has no room for one more procedure.
#define PHONE_NAME_TRIES 20
#define PHONE_UUID_DEVICE_NAME 0x2A00

/* ---- State (see the top of the file for who touches what) ---- */

static portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;

typedef struct {
    bool used;
    phone_addr_t addr;
    uint32_t number; // pairing order
} phone_entry_t;

// The phone list (13.6): changed under _mux by the main task (the knob, Forget) and the host task
// (the prune at the Bluetooth start); the main task saves it to NVS. Any task reads, under _mux.
static phone_entry_t _list[PHONE_LIST_MAX];
static uint32_t _next_number = 1;
// The phones' names, under _mux: the host task (read from the phone) and the task that runs phoneName
// change them, the main task saves them. In NVS under keys of their own: the blobs of _list keep the
// size every version reads. A name counts only for the entry with its pairing number, so one left by an
// older version, or of a phone forgotten since, is never another phone's.
static phone_name_t _names[PHONE_LIST_MAX];
// The phone asking "Allow this phone?", kept in NVS while it asks (main task): its new bond is
// deleted at the next Bluetooth start if the device restarted before the answer (13.2 rule 6).
static bool _pend_saved;
static bool _pend_loaded; // from NVS at boot: a prompt the last run never answered
static phone_addr_t _pend_addr;
static bool _pend_erase; // set on the host task once handled; the main task erases the key
static bool _list_save_pending;

// The connection. Host task writes; others read under _mux.
static uint16_t _conn = BLE_HS_CONN_HANDLE_NONE;
static uint32_t _gen; // connection number: a reply for an older connection is dropped
static phone_addr_t _peer;
static bool _had_bond;
// The phone was allowed on this connection: by the gate (a listed phone) or with the knob.
static bool _allowed_here;
static bool _encrypted;
static bool _enc_check;
static uint8_t _link_state = PHONE_LINK_REFUSED;
static uint32_t _connected_ms;
static uint16_t _mtu = 23;
static bool _sub_tx, _sub_live;
// The question for the phone's own name (_name_read), host task only: still to be asked on this
// connection, how often there was no room for it, and whether a name came.
static bool _name_due, _name_got;
static uint8_t _name_tries;
static bool _closing; // phone_link_on went off: end the link once the replies are out
static uint32_t _closing_since;
static uint32_t _fast_adv_until;

// Pairing (13.2, 12.1). _answer: main task to host task.
static bool _window;
static uint32_t _window_until;
static bool _asking;
static uint32_t _prompt_until;
static phone_pair_state_t _pair_state = PHONE_PAIR_WAITING;
static int _answer = -1;

// Lease (section 10), under _mux.
static phone_lease_t _lease;
static bool _lock_release_pending;

// Receiving (host task only). The buffer for one write is there while a phone is connected, so that
// nobody else pays for it.
static uint8_t* _rx_buf;
static phone_frame_rx_t _rx = PHONE_FRAME_RX_INIT;

// The job slot (7.1): one message waiting, one running.
typedef enum { JOB_EMPTY = 0, JOB_QUEUED, JOB_RUNNING } job_state_t;
static job_state_t _job_state;
static char* _job_msg; // the message waiting (QUEUED) or being run
static size_t _job_len;
static uint32_t _job_gen;
static uint32_t _job_dispatch;
static uint32_t _job_since;
// The web server's work queue was full: _kick tries it again from the next tick, and after
// PHONE_JOB_WATCHDOG_MS of that uses Phone Link's own task.
static bool _job_retry;
static uint32_t _job_busy_since;
// Stop characteristic writes so far (section 8): a message that arrived before the latest one
// never runs, and a command that was already running when it came does nothing to the motor.
static uint32_t _stop_epoch;
static uint32_t _job_epoch, _run_epoch;
static char* _next_msg; // a second message that waits while one runs
static size_t _next_len;
static uint32_t _run_gen; // the connection of the message running
static TaskHandle_t _task;
static bool _task_exiting;

// Sending: replies first, then broadcasts (7.2). _mux.
typedef struct {
    char* text;      // NULL for a static error
    const char* err; // the static error text
    uint16_t len;
    uint32_t gen;
} phone_msg_t;
static phone_msg_t _replies[PHONE_REPLY_SLOTS];
static uint8_t _reply_head, _reply_count;
static phone_msg_t _bcasts[PHONE_BCAST_SLOTS];
static uint8_t _bcast_head, _bcast_count;
static bool _bcast_dropped;

// The message on the air (host task only).
static phone_msg_t _cur;
static bool _cur_busy;
static phone_frame_tx_t _tx;
static uint8_t _tx_counter;
static uint32_t _cur_deadline;

// Live (section 9).
static phone_live_t _live;
static bool _live_ready;
static uint8_t _live_rate = PHONE_LIVE_DEFAULT_HZ;
static uint32_t _live_last_ms;
static bool _live_urgent;
static uint32_t _live_seen_stops;
static int _live_seen_mode = -1;

// JSON readings over Bluetooth (2 Hz).
static bool _readings_take;

// The Phone Link client: never in the WebSocket client list.
static websocket_client_t _client;

// Host task plumbing.
static uint16_t _h_info, _h_rx, _h_tx, _h_stop, _h_live;
static struct ble_npl_callout _tick_co, _retry_co;
static struct ble_npl_event _ev_pump, _ev_live, _ev_apply;
static bool _npl_ready;
static bool _active;
static int _posts;
static bool _synced;

static uint32_t _now(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static size_t _free_heap(void) {
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static void _post(struct ble_npl_event* ev) {
    portENTER_CRITICAL(&_mux);
    bool ok = _active;
    if (ok) _posts++;
    portEXIT_CRITICAL(&_mux);
    if (!ok) return;
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), ev);
    portENTER_CRITICAL(&_mux);
    _posts--;
    portEXIT_CRITICAL(&_mux);
}

static void _to_addr(phone_addr_t* out, const ble_addr_t* in) {
    out->type = in->type;
    memcpy(out->val, in->val, 6);
}

static void _from_addr(ble_addr_t* out, const phone_addr_t* in) {
    out->type = in->type;
    memcpy(out->val, in->val, 6);
}

/* ---- Phone list (13.6) ---- */

static int _list_find_locked(const phone_addr_t* a) {
    for (int i = 0; i < PHONE_LIST_MAX; i++) {
        if (_list[i].used && phone_addr_eq(&_list[i].addr, a)) return i;
    }
    return -1;
}

// Main task. NVS writes only what differs from what it has.
static void _list_save(void) {
    phone_entry_t copy[PHONE_LIST_MAX];
    phone_name_t names[PHONE_LIST_MAX];
    portENTER_CRITICAL(&_mux);
    memcpy(copy, _list, sizeof(copy));
    memcpy(names, _names, sizeof(names));
    uint32_t next = _next_number;
    portEXIT_CRITICAL(&_mux);

    nvs_handle_t nvs;
    if (nvs_open(PHONE_NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) {
        ESP_LOGE(TAG, "Phone list not saved");
        return;
    }
    char key[4] = "p0";
    for (int i = 0; i < PHONE_LIST_MAX; i++) {
        key[1] = (char)('0' + i);
        if (copy[i].used) {
            nvs_set_blob(nvs, key, &copy[i], sizeof(copy[i]));
        } else {
            nvs_erase_key(nvs, key);
        }
        char name_key[4] = { 'n', key[1], '\0' };
        if (copy[i].used && phone_name_keep(&names[i], copy[i].number)) {
            nvs_set_blob(nvs, name_key, &names[i], sizeof(names[i]));
        } else {
            nvs_erase_key(nvs, name_key);
        }
    }
    nvs_set_u32(nvs, "next", next);
    nvs_commit(nvs);
    nvs_close(nvs);
}

static void _list_load(void) {
    nvs_handle_t nvs;
    if (nvs_open(PHONE_NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) return;
    phone_entry_t loaded[PHONE_LIST_MAX];
    memset(loaded, 0, sizeof(loaded));
    phone_name_t names[PHONE_LIST_MAX];
    memset(names, 0, sizeof(names));
    char key[4] = "p0";
    for (int i = 0; i < PHONE_LIST_MAX; i++) {
        key[1] = (char)('0' + i);
        size_t len = sizeof(loaded[i]);
        if (nvs_get_blob(nvs, key, &loaded[i], &len) != ESP_OK || len != sizeof(loaded[i])) {
            memset(&loaded[i], 0, sizeof(loaded[i]));
        }
        char name_key[4] = { 'n', key[1], '\0' };
        phone_name_t stored;
        len = sizeof(stored);
        if (nvs_get_blob(nvs, name_key, &stored, &len) == ESP_OK && len == sizeof(stored)) {
            stored.name[PHONE_NAME_MAX] = '\0';
            names[i].number = stored.number;
            names[i].read = stored.read != 0;
            names[i].unanswered = stored.unanswered;
            phone_policy_name(stored.name, names[i].name);
        }
    }
    uint32_t next = 1;
    nvs_get_u32(nvs, "next", &next);
    phone_addr_t pend;
    size_t plen = sizeof(pend);
    bool pending = nvs_get_blob(nvs, "pend", &pend, &plen) == ESP_OK && plen == sizeof(pend);
    nvs_close(nvs);
    // _pend_saved stays false: the key is erased only once _pending_cleanup has run (_pend_erase),
    // so a restart before Bluetooth syncs keeps it for the next start.
    _pend_loaded = pending;
    if (pending) _pend_addr = pend;
    portENTER_CRITICAL(&_mux);
    memcpy(_list, loaded, sizeof(_list));
    memcpy(_names, names, sizeof(_names));
    _next_number = next;
    portEXIT_CRITICAL(&_mux);
}

// Host task, at the Bluetooth start: removes entries whose bond is gone (the main task saves).
static void _list_prune(void) {
    bool changed = false;
    for (int i = 0; i < PHONE_LIST_MAX; i++) {
        portENTER_CRITICAL(&_mux);
        phone_entry_t e = _list[i];
        portEXIT_CRITICAL(&_mux);
        if (!e.used) continue;
        union ble_store_key key;
        union ble_store_value value;
        memset(&key, 0, sizeof(key));
        _from_addr(&key.sec.peer_addr, &e.addr);
        if (ble_store_read_peer_sec(&key.sec, &value.sec) != 0) {
            portENTER_CRITICAL(&_mux);
            _list[i].used = false;
            portEXIT_CRITICAL(&_mux);
            changed = true;
        }
    }
    if (changed) {
        ESP_LOGI(TAG, "Removed a phone without a bond from the list");
        portENTER_CRITICAL(&_mux);
        _list_save_pending = true;
        portEXIT_CRITICAL(&_mux);
    }
}

// Host task, at the Bluetooth start: the device restarted while "Allow this phone?" was asked.
// That phone's bond is not on the list and nothing else would delete it (13.2 rule 5): one it created,
// or a left-over one that nobody had allowed.
static void _pending_cleanup(void) {
    portENTER_CRITICAL(&_mux);
    bool pending = _pend_loaded;
    phone_addr_t a = _pend_addr;
    _pend_loaded = false;
    bool listed = pending && _list_find_locked(&a) >= 0;
    if (pending) _pend_erase = true;
    portEXIT_CRITICAL(&_mux);
    if (!pending || listed) return;
    ble_addr_t id;
    _from_addr(&id, &a);
    ble_store_util_delete_peer(&id);
    ESP_LOGI(TAG, "Deleted the bond of a phone left unanswered at a restart");
}

bool phone_link_is_listed_addr(const ble_addr_t* id) {
    phone_addr_t a;
    _to_addr(&a, id);
    portENTER_CRITICAL(&_mux);
    bool listed = _list_find_locked(&a) >= 0;
    portEXIT_CRITICAL(&_mux);
    return listed;
}

bool phone_link_is_phone_addr(const ble_addr_t* id) {
    phone_addr_t a;
    _to_addr(&a, id);
    portENTER_CRITICAL(&_mux);
    bool phone = _list_find_locked(&a) >= 0 ||
                 (_conn != BLE_HS_CONN_HANDLE_NONE && phone_addr_eq(&_peer, &a));
    portEXIT_CRITICAL(&_mux);
    return phone;
}

int phone_link_paired_count(void) {
    int n = 0;
    portENTER_CRITICAL(&_mux);
    for (int i = 0; i < PHONE_LIST_MAX; i++) n += _list[i].used;
    portEXIT_CRITICAL(&_mux);
    return n;
}

// The list's entries in pairing order: index 0 is the older one.
static int _ordered(int index) {
    int a = -1, b = -1;
    for (int i = 0; i < PHONE_LIST_MAX; i++) {
        if (!_list[i].used) continue;
        if (a < 0) {
            a = i;
        } else {
            b = i;
        }
    }
    if (a >= 0 && b >= 0 && _list[b].number < _list[a].number) {
        int t = a;
        a = b;
        b = t;
    }
    return index == 0 ? a : (index == 1 ? b : -1);
}

bool phone_link_paired_connected(int index) {
    portENTER_CRITICAL(&_mux);
    int i = _ordered(index);
    bool yes = i >= 0 && _conn != BLE_HS_CONN_HANDLE_NONE && _link_state == PHONE_LINK_ALLOWED &&
               phone_addr_eq(&_list[i].addr, &_peer);
    portEXIT_CRITICAL(&_mux);
    return yes;
}

void phone_link_paired_name(int index, char* name, size_t size) {
    portENTER_CRITICAL(&_mux);
    int i = _ordered(index);
    strlcpy(name, i >= 0 ? phone_name_of(&_names[i], _list[i].number) : "", size);
    portEXIT_CRITICAL(&_mux);
}

bool phone_link_forget(int index) {
    phone_addr_t forget[PHONE_LIST_MAX];
    int n = 0;
    portENTER_CRITICAL(&_mux);
    for (int k = 0; k < PHONE_LIST_MAX; k++) {
        int i = index < 0 ? (_list[k].used ? k : -1) : (k == 0 ? _ordered(index) : -1);
        if (i < 0) continue;
        forget[n++] = _list[i].addr;
        _list[i].used = false;
    }
    portEXIT_CRITICAL(&_mux);
    if (n == 0) return false;
    _list_save();
    for (int k = 0; k < n; k++) {
        ble_addr_t a;
        _from_addr(&a, &forget[k]);
        // Ends the link if this phone is connected and deletes the bond (13.6).
        if (bluetooth_manager_is_running()) ble_gap_unpair(&a);
    }
    return true;
}

/* ---- Small accessors ---- */

uint16_t phone_link_conn_handle(void) {
    portENTER_CRITICAL(&_mux);
    uint16_t c = _conn;
    portEXIT_CRITICAL(&_mux);
    return c;
}

static bool _allowed_locked(void) {
    return _conn != BLE_HS_CONN_HANDLE_NONE && _link_state == PHONE_LINK_ALLOWED;
}

bool phone_link_connected(void) {
    portENTER_CRITICAL(&_mux);
    bool c = _allowed_locked();
    portEXIT_CRITICAL(&_mux);
    return c;
}

bool phone_link_linked(void) {
    return phone_link_conn_handle() != BLE_HS_CONN_HANDLE_NONE;
}

bool phone_link_running(void) {
    if (!bluetooth_manager_is_running()) return false;
    return phone_link_conn_handle() != BLE_HS_CONN_HANDLE_NONE ||
           (Config.phone_link_on && ble_gap_adv_active());
}

bool phone_link_drives(void) {
    portENTER_CRITICAL(&_mux);
    bool d = _lease.drives;
    portEXIT_CRITICAL(&_mux);
    return d;
}

const struct websocket_client* phone_link_client(void) {
    return phone_link_connected() ? &_client : NULL;
}

static bool _is_phone(const struct websocket_client* c) {
    return c != NULL && c == &_client;
}

/* ---- Sending (7.2) ---- */

static void _msg_free(phone_msg_t* m) {
    if (m->text != NULL) cJSON_free(m->text);
    m->text = NULL;
    m->err = NULL;
}

// Under _mux. Drops everything queued (a new connection, a send that ran out of time).
static void _queues_clear_locked(phone_msg_t* out, size_t* n) {
    while (_reply_count) {
        out[(*n)++] = _replies[_reply_head];
        _reply_head = (uint8_t)((_reply_head + 1) % PHONE_REPLY_SLOTS);
        _reply_count--;
    }
    while (_bcast_count) {
        out[(*n)++] = _bcasts[_bcast_head];
        _bcast_head = (uint8_t)((_bcast_head + 1) % PHONE_BCAST_SLOTS);
        _bcast_count--;
    }
}

static void _queues_clear(void) {
    phone_msg_t dropped[PHONE_REPLY_SLOTS + PHONE_BCAST_SLOTS];
    size_t n = 0;
    portENTER_CRITICAL(&_mux);
    _queues_clear_locked(dropped, &n);
    portEXIT_CRITICAL(&_mux);
    for (size_t i = 0; i < n; i++) _msg_free(&dropped[i]);
}

// A reply (text, which this takes over) or a static error, for connection gen. Any task.
static void _reply(char* text, const char* err, uint32_t gen) {
    size_t len = text != NULL ? strlen(text) : strlen(err);
    if (text != NULL && len > PHONE_FRAME_MAX_MESSAGE_OUT) {
        // The commands have run; only the reply cannot go (7.2).
        cJSON_free(text);
        text = NULL;
        err = PHONE_ERR_REPLY_TOO_LARGE;
        len = strlen(err);
    }
    bool queued = false;
    portENTER_CRITICAL(&_mux);
    if (gen == _gen && _allowed_locked() && _reply_count < PHONE_REPLY_SLOTS) {
        phone_msg_t* m = &_replies[(_reply_head + _reply_count) % PHONE_REPLY_SLOTS];
        m->text = text;
        m->err = err;
        m->len = (uint16_t)len;
        m->gen = gen;
        _reply_count++;
        queued = true;
    }
    portEXIT_CRITICAL(&_mux);
    if (!queued) {
        if (text != NULL) cJSON_free(text);
        return;
    }
    _post(&_ev_pump);
}

// Host task: the next message to send, if any.
static bool _take_next(void) {
    portENTER_CRITICAL(&_mux);
    bool got = true;
    if (_reply_count) {
        _cur = _replies[_reply_head];
        _reply_head = (uint8_t)((_reply_head + 1) % PHONE_REPLY_SLOTS);
        _reply_count--;
    } else if (_bcast_count) {
        _cur = _bcasts[_bcast_head];
        _bcast_head = (uint8_t)((_bcast_head + 1) % PHONE_BCAST_SLOTS);
        _bcast_count--;
    } else {
        got = false;
    }
    portEXIT_CRITICAL(&_mux);
    return got;
}

static void _cur_drop(void) {
    if (_cur_busy) _msg_free(&_cur);
    _cur_busy = false;
}

// Host task: hands frames to the stack while it has buffers to spare.
static void _pump(void) {
    for (;;) {
        bool ok = _conn != BLE_HS_CONN_HANDLE_NONE && _link_state == PHONE_LINK_ALLOWED;
        if (!ok) {
            _cur_drop();
            return;
        }
        if (!_cur_busy) {
            if (!_take_next()) return;
            if (_cur.gen != _gen) {
                _msg_free(&_cur);
                continue;
            }
            _cur_busy = true;
            _cur_deadline = _now() + PHONE_SEND_LIMIT_MS;
            phone_frame_tx_begin(&_tx, (const uint8_t*)(_cur.text ? _cur.text : _cur.err), _cur.len);
        }
        if (!_sub_tx) {
            // Nobody listens: what would be sent is lost, as on a closed socket.
            _cur_drop();
            continue;
        }
        if ((int32_t)(_now() - _cur_deadline) >= 0) {
            // Could not be sent within 5 s: dropped with everything behind it (7.2).
            ESP_LOGW(TAG, "Send took too long, dropping the queue");
            _cur_drop();
            _queues_clear();
            return;
        }
        if (os_msys_num_free() < PHONE_MSYS_FRAME) {
            ble_npl_callout_reset(&_retry_co, ble_npl_time_ms_to_ticks32(PHONE_RETRY_MS));
            return;
        }
        uint8_t frame[PHONE_FRAME_MAX_FRAME_OUT];
        size_t n = phone_frame_tx_build(&_tx, _tx_counter, phone_frame_size(_mtu, false), frame);
        if (n == 0) {
            _cur_drop();
            continue;
        }
        struct os_mbuf* om = ble_hs_mbuf_from_flat(frame, (uint16_t)n);
        if (om == NULL) {
            ble_npl_callout_reset(&_retry_co, ble_npl_time_ms_to_ticks32(PHONE_RETRY_MS));
            return;
        }
        // Consumes om whatever the outcome.
        if (ble_gattc_notify_custom(_conn, _h_tx, om) != 0) {
            ble_npl_callout_reset(&_retry_co, ble_npl_time_ms_to_ticks32(PHONE_RETRY_MS));
            return;
        }
        phone_frame_tx_commit(&_tx, &_tx_counter, n);
        if (phone_frame_tx_done(&_tx)) _cur_drop();
    }
}

/* ---- Broadcasts (11.2) ---- */

// Whether the phone takes this broadcast, and the number of its connection.
static bool _bcast_wanted(int broadcast_flags, uint32_t* gen) {
    portENTER_CRITICAL(&_mux);
    bool want = _allowed_locked() && (_client.broadcast_flags & broadcast_flags) != 0;
    bool readings = (broadcast_flags & WS_BROADCAST_READINGS) != 0;
    if (want && readings) {
        // Only the frames phone_link_readings_wanted() asked for (2 Hz).
        want = _readings_take;
        _readings_take = false;
    }
    *gen = _gen;
    portEXIT_CRITICAL(&_mux);
    return want;
}

// Queues a broadcast's text, which this takes over. NULL: there was no memory for it.
static void _bcast_put(char* text, uint32_t gen) {
    if (text != NULL) console_sanitize_utf8(text); // as websocket_process_text()
    size_t len = text ? strlen(text) : 0;
    bool queued = false;
    portENTER_CRITICAL(&_mux);
    if (text != NULL && len <= PHONE_BCAST_MAX && gen == _gen && _bcast_count < PHONE_BCAST_SLOTS) {
        phone_msg_t* m = &_bcasts[(_bcast_head + _bcast_count) % PHONE_BCAST_SLOTS];
        m->text = text;
        m->err = NULL;
        m->len = (uint16_t)len;
        m->gen = gen;
        _bcast_count++;
        queued = true;
    } else {
        _bcast_dropped = true;
    }
    portEXIT_CRITICAL(&_mux);
    if (!queued) {
        free(text);
        return;
    }
    _post(&_ev_pump);
}

void phone_link_broadcast(cJSON* root, int broadcast_flags) {
    uint32_t gen;
    if (!_bcast_wanted(broadcast_flags, &gen)) return;
    _bcast_put(_free_heap() >= PHONE_MIN_FREE_HEAP ? json_print_compact(root) : NULL, gen);
}

void phone_link_broadcast_text(
    void (*write)(json_text_t* text, void* arg), void* arg, int broadcast_flags
) {
    uint32_t gen;
    if (!_bcast_wanted(broadcast_flags, &gen)) return;
    bool room = _free_heap() >= PHONE_MIN_FREE_HEAP;
    _bcast_put(room ? json_text_build(0, false, write, arg, NULL) : NULL, gen);
}

bool phone_link_knob_light_wanted(void) {
    portENTER_CRITICAL(&_mux);
    bool events = _allowed_locked() && (_client.broadcast_flags & WS_BROADCAST_EVENTS) != 0;
    bool wanted = !events || _bcast_count == 0;
    portEXIT_CRITICAL(&_mux);
    return wanted;
}

bool phone_link_readings_wanted(void) {
    int64_t now = esp_timer_get_time() / 1000;
    portENTER_CRITICAL(&_mux);
    bool want = _allowed_locked() && (_client.broadcast_flags & WS_BROADCAST_READINGS) != 0;
    if (want) {
        uint16_t interval = _client.readings_interval_ms;
        if (interval < PHONE_READINGS_MIN_INTERVAL_MS) interval = PHONE_READINGS_MIN_INTERVAL_MS;
        if (now < _client.readings_next_ms) {
            want = false;
        } else {
            int64_t next = _client.readings_next_ms + interval;
            if (next <= now) next = now + interval;
            _client.readings_next_ms = next;
        }
    }
    _readings_take = want;
    portEXIT_CRITICAL(&_mux);
    return want;
}

void phone_link_state_read(const struct websocket_client* client) {
    if (!_is_phone(client)) return;
    portENTER_CRITICAL(&_mux);
    _bcast_dropped = false;
    portEXIT_CRITICAL(&_mux);
}

/* ---- Commands (7.1, 13.7) ---- */

static void _kick(void);

/**
 * A stop from the phone, now, ahead of everything it sent before it (section 8): a message waiting
 * is dropped (answered "stopped"), and one running does nothing to the motor or the mode
 * (phone_link_command_stopped). Host task; no wait, no memory.
 *
 * The epoch first: a setMotor of that phone that starts from here on refuses to run, so none can
 * come between the stop and the epoch and end the stop.
 */
static void _stop_now(void) {
    char* queued = NULL;
    portENTER_CRITICAL(&_mux);
    _stop_epoch++;
    if (_job_state == JOB_QUEUED) {
        queued = _job_msg;
        _job_msg = NULL;
        _job_state = JOB_EMPTY;
        _job_retry = false;
    }
    char* next = _next_msg;
    _next_msg = NULL;
    portEXIT_CRITICAL(&_mux);

    orgasm_control_stop();

    portENTER_CRITICAL(&_mux);
    phone_lease_end(&_lease);
    _live_urgent = true;
    portEXIT_CRITICAL(&_mux);
    if (queued != NULL) _reply(NULL, PHONE_ERR_STOPPED, _gen);
    if (next != NULL) _reply(NULL, PHONE_ERR_STOPPED, _gen);
    free(queued);
    free(next);
}

// Host task: a message that cannot run (no memory for it, or no place to wait). A "stop" in it is
// made all the same, as over a WebSocket.
static void _stop_in(const char* msg, size_t len) {
    if (websocket_has_stop(msg, len)) _stop_now();
}

// Runs a waiting message, on the web server's task or Phone Link's own. dispatch: the number the
// message was dispatched with; a stale dispatch (the watchdog or a stopping server sent it again
// elsewhere) finds nothing to do.
static bool _job_run(uint32_t dispatch) {
    portENTER_CRITICAL(&_mux);
    bool mine = _job_state == JOB_QUEUED && _job_dispatch == dispatch;
    char* msg = _job_msg;
    size_t len = _job_len;
    uint32_t gen = _job_gen;
    if (mine) {
        _job_state = JOB_RUNNING;
        _run_gen = gen;
        _run_epoch = _job_epoch;
    }
    portEXIT_CRITICAL(&_mux);
    if (!mine) return false;

    bool no_memory = false;
    char* text = websocket_process_text(msg, len, true, &_client, 0, &no_memory); // frees msg
    if (text != NULL || no_memory) _reply(text, text ? NULL : PHONE_ERR_NO_MEMORY, gen);

    bool more = false;
    portENTER_CRITICAL(&_mux);
    if (gen != _gen) {
        // It ran for a connection that has ended: whatever it subscribed is not the new phone's
        // (that phone's messages wait while this one runs, so nothing of its own is undone).
        _client.broadcast_flags = 0;
        _client.readings_interval_ms = 0;
        _client.readings_next_ms = 0;
    }
    _job_msg = NULL;
    if (_next_msg != NULL) {
        _job_msg = _next_msg;
        _job_len = _next_len;
        _job_gen = _gen;
        _job_epoch = _stop_epoch; // a Stop since it arrived would have dropped it
        _next_msg = NULL;
        _job_state = JOB_QUEUED;
        more = true;
    } else {
        _job_state = JOB_EMPTY;
    }
    portEXIT_CRITICAL(&_mux);
    if (more) _kick();
    return true;
}

static void _job_work(void* arg) {
    _job_run((uint32_t)(uintptr_t)arg);
    websocket_job_done();
}

static void _phone_task(void* arg) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
        portENTER_CRITICAL(&_mux);
        uint32_t d = _job_dispatch;
        portEXIT_CRITICAL(&_mux);
        _job_run(d);

        // Ends once the phone has gone and nothing waits for it (13.7).
        portENTER_CRITICAL(&_mux);
        bool done = _conn == BLE_HS_CONN_HANDLE_NONE && _job_state == JOB_EMPTY;
        bool me = _task == xTaskGetCurrentTaskHandle();
        if (done || !me) {
            if (me) _task_exiting = true;
        }
        portEXIT_CRITICAL(&_mux);
        if (done || !me) break;
    }
    portENTER_CRITICAL(&_mux);
    if (_task == xTaskGetCurrentTaskHandle()) {
        _task = NULL;
        _task_exiting = false;
    }
    portEXIT_CRITICAL(&_mux);
    vTaskDelete(NULL);
}

// Sends the waiting message to an executor: the web server if it runs, else Phone Link's task.
static void _kick(void) {
    uint32_t now = _now();
    portENTER_CRITICAL(&_mux);
    bool queued = _job_state == JOB_QUEUED;
    uint32_t d = ++_job_dispatch;
    _job_since = now;
    bool was_busy = _job_retry;
    _job_retry = false;
    if (!was_busy) _job_busy_since = now;
    bool busy_long = now - _job_busy_since >= PHONE_JOB_WATCHDOG_MS;
    portEXIT_CRITICAL(&_mux);
    if (!queued) return;

    // While Wi-Fi is up the web server's task runs it: no task of our own then (a full work
    // queue empties within milliseconds; only one that stays full for 2 s falls through).
    ws_job_result_t r = websocket_queue_job(_job_work, (void*)(uintptr_t)d);
    if (r == WS_JOB_QUEUED) return;
    if (r == WS_JOB_BUSY && !busy_long) {
        portENTER_CRITICAL(&_mux);
        if (_job_state == JOB_QUEUED) _job_retry = true;
        portEXIT_CRITICAL(&_mux);
        return;
    }

    portENTER_CRITICAL(&_mux);
    TaskHandle_t t = _task_exiting ? NULL : _task;
    portEXIT_CRITICAL(&_mux);
    if (t != NULL) {
        xTaskNotifyGive(t);
        return;
    }
    TaskHandle_t created = NULL;
    // On core 0, where the web server's task runs these commands otherwise. Made for either core by
    // the host task, it started on core 1 and would interrupt the control loop there (main.c,
    // CONTROL_CORE).
    if (xTaskCreatePinnedToCore(_phone_task, "PHONE", PHONE_TASK_STACK, NULL, 5, &created, 0) !=
        pdPASS) {
        // No task: the message is lost, and one behind it; say so (the watchdog does not retry
        // this). Not a stop in them.
        ESP_LOGE(TAG, "No memory for the command task");
        char* msg = NULL;
        char* next = NULL;
        size_t len = 0, next_len = 0;
        uint32_t gen = 0;
        portENTER_CRITICAL(&_mux);
        if (_job_state == JOB_QUEUED) {
            msg = _job_msg;
            len = _job_len;
            gen = _job_gen;
            next = _next_msg;
            next_len = _next_len;
            _job_msg = _next_msg = NULL;
            _job_state = JOB_EMPTY;
        }
        portEXIT_CRITICAL(&_mux);
        if (msg != NULL && (websocket_has_stop(msg, len) ||
                            (next != NULL && websocket_has_stop(next, next_len)))) {
            orgasm_control_stop();
        }
        if (msg != NULL) _reply(NULL, PHONE_ERR_NO_MEMORY, gen);
        if (next != NULL) _reply(NULL, PHONE_ERR_NO_MEMORY, gen);
        free(msg);
        free(next);
        return;
    }
    portENTER_CRITICAL(&_mux);
    _task = created;
    _task_exiting = false;
    portEXIT_CRITICAL(&_mux);
    xTaskNotifyGive(created);
}

void phone_link_server_stopping(void) {
    // A job queued on the server that stops would never run.
    _kick();
}

// Host task: a complete message from the phone.
static void _message(uint8_t* msg, size_t len) {
    if (_free_heap() < PHONE_MIN_FREE_HEAP) {
        _stop_in((const char*)msg, len);
        free(msg);
        _reply(NULL, PHONE_ERR_NO_MEMORY, _gen);
        return;
    }
    bool start = false, busy = false;
    portENTER_CRITICAL(&_mux);
    if (_job_state == JOB_EMPTY) {
        _job_msg = (char*)msg;
        _job_len = len;
        _job_gen = _gen;
        _job_epoch = _stop_epoch;
        _job_state = JOB_QUEUED;
        start = true;
    } else if (_next_msg == NULL) {
        _next_msg = (char*)msg;
        _next_len = len;
    } else {
        busy = true;
    }
    portEXIT_CRITICAL(&_mux);
    if (busy) {
        _stop_in((const char*)msg, len);
        free(msg);
        _reply(NULL, PHONE_ERR_BUSY, _gen);
    } else if (start) {
        _kick();
    }
}

/* ---- Lease (section 10) and API hooks ---- */

// Host task (or the API's): the latched stop, with a cause of its own (user_stop "link").
static void _link_stop(void) {
    orgasm_control_stop_for(OC_STOP_PHONE_LOST);
    portENTER_CRITICAL(&_mux);
    _live_urgent = true;
    portEXIT_CRITICAL(&_mux);
    ESP_LOGW(TAG, "Phone lease ended: stopped");
}

// What the lease compares. Read before _mux is taken, the mode last (phone_lease_seen).
static phone_motor_t _motor_now(void) {
    phone_motor_t m;
    m.stops = orgasm_control_stop_count();
    m.speeds = orgasm_control_hand_speed_count();
    m.manual = orgasm_control_get_output_mode() == OC_MANUAL_CONTROL;
    return m;
}

// A command from a connection that has ended since it arrived (it was running then).
static bool _stale_locked(void) {
    return _run_gen != _gen || !_allowed_locked();
}

bool phone_link_command_stopped(const struct websocket_client* client) {
    portENTER_CRITICAL(&_mux);
    bool stopped = _is_phone(client) && _run_epoch != _stop_epoch;
    portEXIT_CRITICAL(&_mux);
    return stopped;
}

void phone_link_motor_command(const struct websocket_client* client, int speed) {
    phone_motor_t motor = _motor_now();
    bool stop = false, undo = false;
    portENTER_CRITICAL(&_mux);
    if (!_is_phone(client)) {
        phone_lease_end(&_lease);
    } else if (_run_epoch != _stop_epoch) {
        // A Stop write came while this command ran, after its check: the stop wins (section 8).
        undo = true;
    } else if (_stale_locked()) {
        // Nobody holds a lease for this motor any more: the link-loss rule (section 10).
        stop = speed > 0;
    } else {
        phone_lease_phone_motor(&_lease, speed, &motor);
    }
    portEXIT_CRITICAL(&_mux);
    if (undo) orgasm_control_stop();
    if (stop) _link_stop();
}

void phone_link_mode_command(const struct websocket_client* client, bool manual) {
    bool undo = false;
    portENTER_CRITICAL(&_mux);
    if (!_is_phone(client)) {
        phone_lease_end(&_lease);
    } else if (_run_epoch != _stop_epoch) {
        undo = true; // as in phone_link_motor_command
    } else {
        phone_lease_phone_mode(&_lease, manual);
    }
    portEXIT_CRITICAL(&_mux);
    if (undo) orgasm_control_stop();
}

void phone_link_lock_command(const struct websocket_client* client, bool locked) {
    portENTER_CRITICAL(&_mux);
    // A lock taken by a link that has gone meanwhile is released at once.
    if (_is_phone(client) && locked && _stale_locked()) _lock_release_pending = true;
    portEXIT_CRITICAL(&_mux);
}

bool phone_link_set_name(const struct websocket_client* client, const char* name) {
    portENTER_CRITICAL(&_mux);
    // Only the entry of the phone this command came from, and only while it is connected.
    int i = _is_phone(client) && !_stale_locked() ? _list_find_locked(&_peer) : -1;
    if (i >= 0 && phone_name_take(&_names[i], _list[i].number, name, false)) _list_save_pending = true;
    portEXIT_CRITICAL(&_mux);
    return i >= 0;
}

static void _lease_write(void) {
    uint32_t now = _now();
    portENTER_CRITICAL(&_mux);
    phone_lease_write(&_lease, now);
    portEXIT_CRITICAL(&_mux);
}


/* ---- Advertising (section 3), host task ---- */

static bool _adv_fast;
static uint32_t _hold_until;
static bool _hold;

void phone_link_hold_advertising(void) {
    portENTER_CRITICAL(&_mux);
    _hold = true;
    _hold_until = _now() + 10000;
    portEXIT_CRITICAL(&_mux);
    // Thread-safe in NimBLE (host lock); EALREADY when not advertising.
    if (bluetooth_manager_is_running()) ble_gap_adv_stop();
}

static int _gap_event(struct ble_gap_event* event, void* arg);

static void _adv_start(bool fast) {
    struct ble_hs_adv_fields f;
    memset(&f, 0, sizeof(f));
    static ble_uuid128_t svc;
    svc.u.type = BLE_UUID_TYPE_128;
    memcpy(svc.value, phone_wire_uuid_service, 16);
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.uuids128 = &svc;
    f.num_uuids128 = 1;
    f.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&f);
    if (rc != 0) {
        ESP_LOGE(TAG, "Advertising data not set: %d", rc);
        return;
    }

    // The name as the vectors have it: complete, or shortened to 29 bytes (whole characters).
    uint8_t sr[31];
    size_t n = phone_wire_scan_response(Config.bt_display_name, sr);
    struct ble_hs_adv_fields r;
    memset(&r, 0, sizeof(r));
    if (n >= 2) {
        r.name = sr + 2;
        r.name_len = (uint8_t)(sr[0] - 1);
        r.name_is_complete = sr[1] == 0x09;
    }
    rc = ble_gap_adv_rsp_set_fields(&r);
    if (rc != 0) {
        ESP_LOGE(TAG, "Scan response not set: %d", rc);
        return;
    }

    struct ble_gap_adv_params p;
    memset(&p, 0, sizeof(p));
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    // 0.625 ms units: 100-150 ms fast, 1000-1285 ms slow.
    p.itvl_min = fast ? 160 : 1600;
    p.itvl_max = fast ? 240 : 2056;
    uint8_t own;
    if (ble_hs_id_infer_auto(0, &own) != 0) own = BLE_OWN_ADDR_PUBLIC;
    rc = ble_gap_adv_start(own, NULL, BLE_HS_FOREVER, &p, _gap_event, NULL);
    if (rc == 0) {
        _adv_fast = fast;
    } else if (rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "Advertising not started: %d", rc);
    }
}

static void _adv_reconcile(void) {
    uint32_t now = _now();
    portENTER_CRITICAL(&_mux);
    if (_hold && (int32_t)(now - _hold_until) >= 0) _hold = false;
    bool hold = _hold;
    bool window = _window;
    portEXIT_CRITICAL(&_mux);
    bool want = _synced && !hold && Config.phone_link_on && _conn == BLE_HS_CONN_HANDLE_NONE &&
                bluetooth_manager_toy_links() < CONFIG_BT_NIMBLE_MAX_CONNECTIONS;
    bool fast = window || (int32_t)(_fast_adv_until - now) > 0;
    bool active = ble_gap_adv_active();
    if (active && (!want || fast != _adv_fast)) {
        ble_gap_adv_stop();
        active = false;
    }
    if (want && !active) _adv_start(fast);
}

/* ---- The gate (13.2), host task ---- */

static void _terminate(void) {
    if (_conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(_conn, BLE_ERR_REM_USER_CONN_TERM);
}

static bool _on_list(const ble_addr_t* id) {
    phone_addr_t a;
    _to_addr(&a, id);
    portENTER_CRITICAL(&_mux);
    bool on = _list_find_locked(&a) >= 0;
    portEXIT_CRITICAL(&_mux);
    return on;
}

static void _set_link_state(uint8_t state) {
    portENTER_CRITICAL(&_mux);
    _link_state = state;
    if (state == PHONE_LINK_ALLOWED) _live_urgent = true;
    portEXIT_CRITICAL(&_mux);
}

static void _refuse(phone_pair_state_t shown) {
    portENTER_CRITICAL(&_mux);
    bool show = _pair_state == PHONE_PAIR_ASK || (_window && _pair_state == PHONE_PAIR_WAITING);
    _asking = false;
    if (show) _pair_state = shown;
    portEXIT_CRITICAL(&_mux);
    _set_link_state(PHONE_LINK_REFUSED);
    // The DISCONNECT handler deletes a bond this connection made.
    _terminate();
}

static void _allowed(void) {
    portENTER_CRITICAL(&_mux);
    _allowed_here = true;
    portEXIT_CRITICAL(&_mux);
    _set_link_state(PHONE_LINK_ALLOWED);
    _name_due = true; // the next _service() asks: this may run in an access callback
    // Interval 30-50 ms, latency 0, supervision timeout 2 s (section 10). The phone may refuse.
    struct ble_gap_upd_params up;
    memset(&up, 0, sizeof(up));
    up.itvl_min = 24;
    up.itvl_max = 40;
    up.latency = 0;
    up.supervision_timeout = 200;
    ble_gap_update_params(_conn, &up);
    // Replies waiting since before: sent from the event (this may run in an access callback).
    _post(&_ev_pump);
}

// The check after encryption (13.2 rule 5). Runs after the ENC_CHANGE callback has returned:
// 4.4 stores the keys after it.
static void _gate_check(void) {
    _enc_check = false;
    struct ble_gap_conn_desc d;
    if (_conn == BLE_HS_CONN_HANDLE_NONE || ble_gap_conn_find(_conn, &d) != 0) return;

    union ble_store_key key;
    union ble_store_value value;
    memset(&key, 0, sizeof(key));
    key.sec.peer_addr = d.peer_id_addr;
    bool stored = ble_store_read_peer_sec(&key.sec, &value.sec) == 0;
    // A new bond counts only if this connection wrote it (the store guard kept any other record
    // with that identity): otherwise the record read above is someone else's.
    ble_addr_t created_id;
    bool created = bluetooth_manager_conn_created_bond(_conn, &created_id) &&
                   ble_addr_cmp(&created_id, &d.peer_id_addr) == 0;

    phone_addr_t id;
    _to_addr(&id, &d.peer_id_addr); // 4.4 sets the identity with the keys
    portENTER_CRITICAL(&_mux);
    // The bond found at CONNECT was another identity's: it says nothing about the one handed out since.
    if (!phone_addr_eq(&_peer, &id)) _had_bond = false;
    _peer = id;
    bool window = _window;
    portEXIT_CRITICAL(&_mux);

    phone_gate_in_t in = {
        .encrypted = d.sec_state.encrypted,
        .key_size = d.sec_state.key_size,
        .bonded = d.sec_state.bonded && stored && (_had_bond || created),
        .sc = stored && value.sec.sc,
        .had_bond = _had_bond,
        .on_list = _on_list(&d.peer_id_addr),
        .window_open = window,
        .other_waiting = false, // one phone connection at a time
    };
    uint8_t state = phone_policy_after_encryption(&in);
    if (state == PHONE_LINK_ALLOWED) {
        ESP_LOGI(TAG, "Phone allowed");
        _allowed();
    } else if (state == PHONE_LINK_WAITING) {
        ESP_LOGI(TAG, "New phone: asking on the device");
        portENTER_CRITICAL(&_mux);
        _asking = true;
        _answer = -1;
        _prompt_until = _now() + PHONE_GATE_PROMPT_MS;
        _pair_state = PHONE_PAIR_ASK;
        portEXIT_CRITICAL(&_mux);
        _set_link_state(PHONE_LINK_WAITING);
    } else {
        ESP_LOGW(
            TAG, "Phone not allowed: encrypted %d, key %u, bonded %d, stored %d, new %d, secure %d, old bond %d, "
            "on the list %d, Pair a Phone open %d", d.sec_state.encrypted, (unsigned)d.sec_state.key_size,
            d.sec_state.bonded, stored, created, in.sc, _had_bond, in.on_list, window
        );
        _refuse(PHONE_PAIR_FAILED);
    }
}

/* ---- GAP events of the phone's connection (13.2 rule 1), host task ---- */

static void _connection_reset(void) {
    phone_frame_rx_reset(&_rx);
    free(_rx_buf);
    _rx_buf = NULL;
    _cur_drop();
    _queues_clear();
    _tx_counter = 0;
    _mtu = 23;
    _sub_tx = _sub_live = false;
    _encrypted = false;
    _enc_check = false;
    _closing = false;
    _name_due = _name_got = false;
    _name_tries = 0;
}

static void _connected(uint16_t conn) {
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d) != 0) return;
    if (_conn != BLE_HS_CONN_HANDLE_NONE) {
        // Advertising stops at a connection; a second phone cannot normally get here.
        bluetooth_manager_conn_refused(conn);
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        return;
    }
    portENTER_CRITICAL(&_mux);
    bool window = _window;
    portEXIT_CRITICAL(&_mux);
    if (!phone_policy_connect_ok(window, _on_list(&d.peer_id_addr))) {
        ESP_LOGI(TAG, "Unknown phone turned away");
        // It may pair before the link is down: nothing it pairs is stored (13.2 rule 7).
        bluetooth_manager_conn_refused(conn);
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        return;
    }
    union ble_store_key key;
    union ble_store_value value;
    memset(&key, 0, sizeof(key));
    key.sec.peer_addr = d.peer_id_addr;
    bool had_bond = ble_store_read_peer_sec(&key.sec, &value.sec) == 0;

    _connection_reset();
    _rx_buf = malloc(PHONE_FRAME_MAX_FRAME_IN);
    if (_rx_buf == NULL) {
        ESP_LOGE(TAG, "No memory for a phone");
        bluetooth_manager_conn_refused(conn);
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        return;
    }
    uint32_t now = _now();
    portENTER_CRITICAL(&_mux);
    _conn = conn;
    _gen++;
    _to_addr(&_peer, &d.peer_id_addr);
    _had_bond = had_bond;
    _allowed_here = false;
    _link_state = PHONE_LINK_REFUSED; // not encrypted yet: NimBLE refuses every access
    _connected_ms = now;
    _live_rate = PHONE_LIVE_DEFAULT_HZ;
    _client.broadcast_flags = 0;
    _client.readings_interval_ms = 0;
    _client.readings_next_ms = 0;
    _client.connected_ms = now;
    _client.last_command_ms = 0;
    _client.id = 0x80000000u | _gen;
    _bcast_dropped = false;
    phone_lease_connect(&_lease, now);
    portEXIT_CRITICAL(&_mux);
    ESP_LOGI(TAG, "Phone connected (%s)", had_bond ? "bonded" : "new");
}

static void _disconnected(void) {
    bool stop;
    // A bond this connection created (the store guard saw it written), under that identity.
    ble_addr_t created_id;
    bool created = bluetooth_manager_conn_created_bond(_conn, &created_id);
    phone_motor_t motor = _motor_now();
    portENTER_CRITICAL(&_mux);
    phone_lease_seen(&_lease, &motor);
    stop = phone_lease_link_lost(&_lease);
    phone_lease_end(&_lease);
    // Allowed here: by the gate, or by the knob (pair_answer, even if the host task has not seen
    // the answer yet). Never decided by the list alone (13.2 rule 5).
    bool allowed_here = _allowed_here;
    bool delete_bond = phone_policy_delete_bond(created, allowed_here);
    // Left during "Allow this phone?", or after the answer and before the host task saw it.
    if (_asking || (_pair_state == PHONE_PAIR_ASK && _answer >= 0)) {
        _pair_state = allowed_here ? PHONE_PAIR_DONE : PHONE_PAIR_FAILED;
        _answer = -1;
    }
    _asking = false;
    _conn = BLE_HS_CONN_HANDLE_NONE;
    _link_state = PHONE_LINK_REFUSED;
    _lock_release_pending = true; // released only if the phone took it (main tick)
    // Not run any more: a message that waited. One that runs finishes; its reply is dropped.
    char* queued = NULL;
    if (_job_state == JOB_QUEUED) {
        queued = _job_msg;
        _job_msg = NULL;
        _job_state = JOB_EMPTY;
        _job_retry = false;
    }
    char* next = _next_msg;
    _next_msg = NULL;
    _fast_adv_until = _now() + PHONE_FAST_ADV_MS;
    portEXIT_CRITICAL(&_mux);
    free(queued);
    free(next);

    // The phone drove the motor: the device stops at once (section 10).
    if (stop) _link_stop();
    if (delete_bond) {
        // A bond this connection made and nobody allowed (13.2 rule 5). Never another.
        ble_store_util_delete_peer(&created_id);
    }
    _connection_reset();
    // The command task, if there is one, sees within a second that the phone has gone. Not told: it may be
    // deleting itself just now.
    ESP_LOGI(TAG, "Phone disconnected");
}

static int _gap_event(struct ble_gap_event* event, void* arg) {
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            // For the store guard (13.2 rule 8), before anything can pair.
            bluetooth_manager_conn_note(event->connect.conn_handle);
            _connected(event->connect.conn_handle);
        }
        _adv_reconcile();
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        if (event->disconnect.conn.conn_handle == _conn) _disconnected();
        bluetooth_manager_conn_gone(event->disconnect.conn.conn_handle);
        _adv_reconcile();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        _adv_reconcile();
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.conn_handle != _conn) return 0;
        if (event->enc_change.status == 0) {
            _encrypted = true;
            // Never here (13.2 rule 5): the event runs it after this callback has returned.
            _enc_check = true;
            _post(&_ev_apply);
        } else {
            // "PIN or key missing" and the like; the security timer closes the link.
            portENTER_CRITICAL(&_mux);
            if (_window && _pair_state == PHONE_PAIR_WAITING) _pair_state = PHONE_PAIR_FAILED;
            portEXIT_CRITICAL(&_mux);
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc d;
        bool found = event->repeat_pairing.conn_handle == _conn && ble_gap_conn_find(_conn, &d) == 0;
        portENTER_CRITICAL(&_mux);
        bool window = _window;
        portEXIT_CRITICAL(&_mux);
        if (found && phone_policy_repeat_pairing_ok(window, _on_list(&d.peer_id_addr), _encrypted) &&
            ble_store_util_delete_peer(&d.peer_id_addr) == 0) {
            // An old bond that nobody allowed: the phone has lost its key, so it pairs as a new one.
            ESP_LOGI(TAG, "Replacing an old bond that is not on the list");
            _had_bond = false;
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        // Else always keep the existing bond (13.2 rule 4).
        portENTER_CRITICAL(&_mux);
        if (_window && _pair_state == PHONE_PAIR_WAITING) _pair_state = PHONE_PAIR_ALREADY;
        portEXIT_CRITICAL(&_mux);
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }

    case BLE_GAP_EVENT_MTU:
        if (event->mtu.conn_handle == _conn) _mtu = event->mtu.value;
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.conn_handle != _conn) return 0;
        _lease_write();
        if (event->subscribe.attr_handle == _h_tx) _sub_tx = event->subscribe.cur_notify;
        if (event->subscribe.attr_handle == _h_live) _sub_live = event->subscribe.cur_notify;
        _pump();
        return 0;

    case BLE_GAP_EVENT_NOTIFY_TX:
        // Raised inside ble_gattc_notify_custom(): only ask for the next frame.
        if (event->notify_tx.conn_handle == _conn && _cur_busy) _post(&_ev_pump);
        return 0;

    default: return 0;
    }
}

/* ---- GATT service (section 4), host task ---- */

enum { CHR_INFO = 2, CHR_RX = 3, CHR_TX = 4, CHR_STOP = 5, CHR_LIVE = 6 };

static void _rx_frame(const uint8_t* data, size_t n) {
    phone_frame_result_t r;
    phone_frame_rx_write(&_rx, data, n, _now(), PHONE_FRAME_MAX_MESSAGE_IN, &r);
    for (uint8_t i = 0; i < r.count; i++) {
        switch (r.out[i]) {
        case PHONE_FRAME_OUT_MESSAGE: _message(r.message, r.message_len); break;
        case PHONE_FRAME_OUT_KEEPALIVE: break;
        case PHONE_FRAME_OUT_FRAME_ERROR: _reply(NULL, PHONE_ERR_FRAME, _gen); break;
        case PHONE_FRAME_OUT_TOO_LARGE: _reply(NULL, PHONE_ERR_TOO_LARGE, _gen); break;
        case PHONE_FRAME_OUT_NO_MEMORY:
            // A message of one frame is all here (section 6); a lone stop is one.
            if (n > PHONE_FRAME_FIRST_HEADER && (data[0] & PHONE_FRAME_E)) {
                _stop_in((const char*)data + PHONE_FRAME_FIRST_HEADER, n - PHONE_FRAME_FIRST_HEADER);
            }
            _reply(NULL, PHONE_ERR_NO_MEMORY, _gen);
            break;
        }
    }
}

static int _access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt* ctxt, void* arg) {
    int chr = (int)(uintptr_t)arg;
    // Another connection (a toy acting as a client): never.
    if (conn != _conn) return PHONE_ATT_ERR_NOT_ALLOWED;
    // A deferred check not run yet: run it now, before answering (its event may still wait).
    if (_enc_check) _gate_check();

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        if (chr != CHR_INFO) return BLE_ATT_ERR_UNLIKELY;
        uint8_t info[PHONE_INFO_LEN];
        phone_wire_info(info, _mtu, phone_lease_ms(Config.phone_link_lease_ms), _link_state);
        return os_mbuf_append(ctxt->om, info, sizeof(info)) == 0 ? 0
                                                                 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;

    // Every write refreshes the lease, whatever the outcome (13.4).
    _lease_write();
    int refused = phone_policy_write_access(_link_state);
    if (refused != 0) return refused;

    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    switch (chr) {
    case CHR_STOP: {
        // Inline: no queue, no memory, not refused during an update or a lock (section 8). What
        // the phone sent before it is dropped, a message half received too.
        _stop_now();
        bool partial = phone_frame_rx_busy(&_rx);
        phone_frame_rx_reset(&_rx);
        if (partial) _reply(NULL, PHONE_ERR_STOPPED, _gen);
        return 0;
    }

    case CHR_RX: {
        if (len > PHONE_FRAME_MAX_FRAME_IN) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        uint16_t got = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, _rx_buf, PHONE_FRAME_MAX_FRAME_IN, &got) != 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        _rx_frame(_rx_buf, got);
        return 0;
    }

    case CHR_LIVE: {
        uint8_t b[3] = { 0 };
        uint16_t got = 0;
        if (len > 2) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        ble_hs_mbuf_to_flat(ctxt->om, b, sizeof(b), &got);
        uint8_t rate = 0;
        int rc = phone_wire_live_write(b, got, &rate);
        if (rc != 0) return rc;
        portENTER_CRITICAL(&_mux);
        _live_rate = rate;
        portEXIT_CRITICAL(&_mux);
        return 0;
    }

    default: return BLE_ATT_ERR_UNLIKELY;
    }
}

#ifdef BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC
#define PHONE_NOTIFY_ENC BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC // 6.1 (13.4); 4.4 has none
#else
#define PHONE_NOTIFY_ENC 0
#endif

static ble_uuid128_t _uuid_svc, _uuid_info, _uuid_rx, _uuid_tx, _uuid_stop, _uuid_live;

static const struct ble_gatt_chr_def _chrs[] = {
    { .uuid = &_uuid_info.u,
      .access_cb = _access,
      .arg = (void*)CHR_INFO,
      .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC,
      .val_handle = &_h_info },
    { .uuid = &_uuid_rx.u,
      .access_cb = _access,
      .arg = (void*)CHR_RX,
      .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC,
      .val_handle = &_h_rx },
    { .uuid = &_uuid_tx.u,
      .access_cb = _access,
      .arg = (void*)CHR_TX,
      .flags = BLE_GATT_CHR_F_NOTIFY | PHONE_NOTIFY_ENC,
      .val_handle = &_h_tx },
    { .uuid = &_uuid_stop.u,
      .access_cb = _access,
      .arg = (void*)CHR_STOP,
      .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC,
      .val_handle = &_h_stop },
    { .uuid = &_uuid_live.u,
      .access_cb = _access,
      .arg = (void*)CHR_LIVE,
      .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
               PHONE_NOTIFY_ENC,
      .val_handle = &_h_live },
    { 0 },
};

static const struct ble_gatt_svc_def _svcs[] = {
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &_uuid_svc.u, .characteristics = _chrs },
    { 0 },
};

static void _uuid(ble_uuid128_t* u, uint8_t id) {
    u->u.type = BLE_UUID_TYPE_128;
    phone_wire_uuid(id, u->value);
}

/* ---- The phone's own name (13.6), host task ---- */

// The name itself is never logged.
static int _name_cb(uint16_t conn, const struct ble_gatt_error* error, struct ble_gatt_attr* attr, void* arg) {
    // Only for the connection that asked. (When a link ends this comes before its DISCONNECT event.)
    if (conn != _conn || (uint32_t)(uintptr_t)arg != _gen) return 0;
    char name[PHONE_NAME_MAX + 1] = "";
    int status = error->status;
    if (status == 0) {
        if (_name_got || attr == NULL || attr->om == NULL) return 0; // a second one
        _name_got = true;
        char raw[96]; // longer ones are cut below anyway
        int len = OS_MBUF_PKTLEN(attr->om);
        if (len > (int)sizeof(raw) - 1) len = sizeof(raw) - 1;
        if (os_mbuf_copydata(attr->om, 0, len, raw) != 0) return 0;
        raw[len] = '\0';
        size_t kept = phone_policy_name(raw, name);
        ESP_LOGI(
            TAG, "Read the phone's name: %d bytes, %u kept%s", OS_MBUF_PKTLEN(attr->om), (unsigned)kept,
            phone_policy_name_generic(name) ? ", only the kind of phone" : ""
        );
    } else if (status != BLE_HS_EDONE) {
        ESP_LOGI(TAG, "The phone's name was not read: %d", status);
    } else if (!_name_got) {
        ESP_LOGI(TAG, "The phone's name was not read: none there");
    }
    phone_ask_t how = status == BLE_HS_ETIMEOUT   ? PHONE_ASK_TIMEOUT
                      : status == BLE_HS_ENOTCONN ? PHONE_ASK_LINK_LOST
                                                  : PHONE_ASK_ANSWERED;
    portENTER_CRITICAL(&_mux);
    int i = _list_find_locked(&_peer);
    if (i >= 0) {
        bool changed = phone_name_asked(&_names[i], _list[i].number, how);
        if (status == 0 && phone_name_take(&_names[i], _list[i].number, name, true)) changed = true;
        if (changed) _list_save_pending = true;
    }
    portEXIT_CRITICAL(&_mux);
    return 0;
}

/**
 * Asks the phone, once per connection and only when it is allowed, what it is called: its GAP Device
 * Name. Nothing waits for the answer; what the phone writes and what it is sent go on meanwhile. But
 * NimBLE closes a link whose question stays open for 30 s: phone_name_may_ask() keeps that from
 * happening again.
 */
static void _name_read(void) {
    portENTER_CRITICAL(&_mux);
    int i = _list_find_locked(&_peer);
    bool ask = i >= 0 && phone_name_may_ask(&_names[i], _list[i].number);
    portEXIT_CRITICAL(&_mux);
    if (!ask) {
        _name_due = false;
        ESP_LOGI(TAG, "The phone is not asked for its name: it did not answer before");
        return;
    }
    static const ble_uuid16_t uuid = BLE_UUID16_INIT(PHONE_UUID_DEVICE_NAME);
    int rc = ble_gattc_read_by_uuid(_conn, 1, 0xffff, &uuid.u, _name_cb, (void*)(uintptr_t)_gen);
    if (rc == BLE_HS_ENOMEM && ++_name_tries < PHONE_NAME_TRIES) return; // at the next tick
    _name_due = false;
    if (rc != 0) ESP_LOGI(TAG, "The phone was not asked for its name: %d", rc);
}

/* ---- Timer and events, host task ---- */

static void _toy_trim_check(void);
static bool _toy_trim_pending;    // under _mux
static size_t _toy_trim_keep = PHONE_POLICY_TOY_BONDS;

// The 250 ms timer's work, and what a posted change needs (_ev_apply).
static void _service(void) {
    uint32_t now = _now();

    // Phone Link turned on by configSet (the menu's phone_link_apply does the same at once).
    static bool sec_on;
    if (Config.phone_link_on && !sec_on) bluetooth_manager_apply_security_settings();
    sec_on = Config.phone_link_on;

    if (_enc_check) _gate_check();
    _toy_trim_check();

    if (_conn != BLE_HS_CONN_HANDLE_NONE) {
        // "The phone drives" ends once anything else has changed the motor or the mode (section 10).
        phone_motor_t motor = _motor_now();
        bool lease_stop;
        portENTER_CRITICAL(&_mux);
        phone_lease_seen(&_lease, &motor);
        lease_stop = phone_lease_tick(&_lease, now, phone_lease_ms(Config.phone_link_lease_ms));
        portEXIT_CRITICAL(&_mux);
        if (lease_stop) _link_stop();

        // Rule 4 without a write to trigger it.
        if (phone_frame_rx_poll(&_rx, now)) _reply(NULL, PHONE_ERR_FRAME, _gen);

        portENTER_CRITICAL(&_mux);
        bool window = _window;
        int answer = _answer;
        _answer = -1;
        bool prompt_over = _asking && (int32_t)(now - _prompt_until) >= 0;
        portEXIT_CRITICAL(&_mux);

        if (phone_policy_security_expired(_encrypted, window, _connected_ms, now)) {
            ESP_LOGW(TAG, "Phone did not encrypt: disconnecting");
            _terminate();
        }

        if (answer == 1 && _link_state == PHONE_LINK_WAITING) {
            // The main task has put the phone on the list.
            portENTER_CRITICAL(&_mux);
            bool on = _list_find_locked(&_peer) >= 0;
            if (on) _pair_state = PHONE_PAIR_DONE;
            portEXIT_CRITICAL(&_mux);
            if (on) {
                ESP_LOGI(TAG, "Phone paired");
                _allowed();
            } else {
                _refuse(PHONE_PAIR_FAILED);
            }
        } else if (answer == 0 || (prompt_over && _link_state == PHONE_LINK_WAITING)) {
            _refuse(PHONE_PAIR_REFUSED);
        }

        // Phone Link turned off: the link ends once the reply has gone (section 2), 2 s at most.
        if (!Config.phone_link_on && !_closing) {
            _closing = true;
            _closing_since = now;
        }
        if (_closing) {
            portENTER_CRITICAL(&_mux);
            bool idle = !_cur_busy && _reply_count == 0 && _job_state == JOB_EMPTY;
            portEXIT_CRITICAL(&_mux);
            if (idle || now - _closing_since >= 2000) _terminate();
        }

        // A command no executor took (a server that stopped under it).
        portENTER_CRITICAL(&_mux);
        bool stuck = _job_state == JOB_QUEUED &&
                     (_job_retry || now - _job_since >= PHONE_JOB_WATCHDOG_MS);
        portEXIT_CRITICAL(&_mux);
        if (stuck) _kick();

        if (_cur_busy) _pump();

        if (_name_due && _link_state == PHONE_LINK_ALLOWED) _name_read();
    }

    // The window closes after 60 s (an asking phone keeps its own 30 s).
    portENTER_CRITICAL(&_mux);
    if (_window && (int32_t)(now - _window_until) >= 0) {
        _window = false;
        if (_pair_state == PHONE_PAIR_WAITING) _pair_state = PHONE_PAIR_TIMEOUT;
    }
    portEXIT_CRITICAL(&_mux);

    _adv_reconcile();
}

static void _tick_cb(struct ble_npl_event* ev) {
    _service();
    ble_npl_callout_reset(&_tick_co, ble_npl_time_ms_to_ticks32(PHONE_LEASE_TICK_MS));
}

static void _retry_cb(struct ble_npl_event* ev) {
    _pump();
}

static void _pump_cb(struct ble_npl_event* ev) {
    _pump();
}

static void _apply_cb(struct ble_npl_event* ev) {
    _service();
}

static void _live_cb(struct ble_npl_event* ev) {
    uint8_t out[PHONE_LIVE_LEN];
    portENTER_CRITICAL(&_mux);
    bool ready = _live_ready;
    _live_ready = false;
    phone_live_t r = _live;
    portEXIT_CRITICAL(&_mux);
    // Never queued: skipped without buffers to spare (7.3); the sample number shows the gap.
    if (!ready || _conn == BLE_HS_CONN_HANDLE_NONE || _link_state != PHONE_LINK_ALLOWED ||
        !_sub_live || os_msys_num_free() < PHONE_MSYS_LIVE) {
        return;
    }
    phone_wire_live(out, &r);
    struct os_mbuf* om = ble_hs_mbuf_from_flat(out, sizeof(out));
    if (om != NULL) ble_gattc_notify_custom(_conn, _h_live, om);
}

// Host task: the store's bond lists are changed only here and by NimBLE itself (13.6).
static void _toy_trim_check(void) {
    portENTER_CRITICAL(&_mux);
    bool pending = _toy_trim_pending;
    size_t keep = _toy_trim_keep;
    _toy_trim_pending = false;
    _toy_trim_keep = PHONE_POLICY_TOY_BONDS;
    portEXIT_CRITICAL(&_mux);
    if (pending) bluetooth_manager_trim_toy_bonds(keep);
}

void phone_link_request_toy_trim(size_t keep) {
    portENTER_CRITICAL(&_mux);
    _toy_trim_pending = true;
    if (keep < _toy_trim_keep) _toy_trim_keep = keep;
    portEXIT_CRITICAL(&_mux);
    _post(&_ev_apply);
}

void phone_link_toy_encrypted(void) {
    // Not now: 4.4 stores the toy's keys after this event (13.1).
    phone_link_request_toy_trim(PHONE_POLICY_TOY_BONDS);
}

/* ---- Stack lifecycle ---- */

int phone_link_stack_init(void) {
    _uuid(&_uuid_svc, 0x01);
    _uuid(&_uuid_info, CHR_INFO);
    _uuid(&_uuid_rx, CHR_RX);
    _uuid(&_uuid_tx, CHR_TX);
    _uuid(&_uuid_stop, CHR_STOP);
    _uuid(&_uuid_live, CHR_LIVE);

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(_svcs);
    if (rc == 0) rc = ble_gatts_add_svcs(_svcs);

    struct ble_npl_eventq* q = nimble_port_get_dflt_eventq();
    ble_npl_callout_init(&_tick_co, q, _tick_cb, NULL);
    ble_npl_callout_init(&_retry_co, q, _retry_cb, NULL);
    ble_npl_event_init(&_ev_pump, _pump_cb, NULL);
    ble_npl_event_init(&_ev_live, _live_cb, NULL);
    ble_npl_event_init(&_ev_apply, _apply_cb, NULL);
    _synced = false;
    portENTER_CRITICAL(&_mux);
    _toy_trim_pending = false;
    _toy_trim_keep = PHONE_POLICY_TOY_BONDS;
    _npl_ready = true;
    _active = true;
    _hold = false;
    portEXIT_CRITICAL(&_mux);
    return rc;
}

void phone_link_on_sync(void) {
    _synced = true;
    // Once per start; a later change of the setting applies them in phone_link_apply.
    if (Config.phone_link_on) bluetooth_manager_apply_security_settings();
    // Store work here, on the host task (13.6); the NVS writes are the main task's
    // (phone_link_main_tick), off the host task's stack.
    _pending_cleanup();
    _list_prune();
    _fast_adv_until = _now() + PHONE_FAST_ADV_MS;
    _service();
    ble_npl_callout_reset(&_tick_co, ble_npl_time_ms_to_ticks32(PHONE_LEASE_TICK_MS));
}

void phone_link_stack_stopped(void) {
    portENTER_CRITICAL(&_mux);
    _active = false;
    portEXIT_CRITICAL(&_mux);
    // A post in progress on another task finishes first.
    for (;;) {
        portENTER_CRITICAL(&_mux);
        int posts = _posts;
        portEXIT_CRITICAL(&_mux);
        if (posts == 0) break;
        vTaskDelay(1);
    }
    // No DISCONNECT came (the stop ended the link): the same rules as for one.
    if (_conn != BLE_HS_CONN_HANDLE_NONE) _disconnected();
    _connection_reset();
    _synced = false;
    portENTER_CRITICAL(&_mux);
    _window = false;
    if (_pair_state == PHONE_PAIR_WAITING || _pair_state == PHONE_PAIR_ASK) {
        _pair_state = PHONE_PAIR_FAILED;
    }
    _asking = false;
    _hold = false;
    bool ready = _npl_ready;
    _npl_ready = false;
    portEXIT_CRITICAL(&_mux);
    if (!ready) return;
    ble_npl_callout_stop(&_tick_co);
    ble_npl_callout_stop(&_retry_co);
    ble_npl_callout_deinit(&_tick_co);
    ble_npl_callout_deinit(&_retry_co);
#if ESP_IDF_VERSION_MAJOR >= 5
    // 6.1 draws events from a pool; 4.4's hold nothing.
    ble_npl_event_deinit(&_ev_pump);
    ble_npl_event_deinit(&_ev_live);
    ble_npl_event_deinit(&_ev_apply);
#endif
}

/* ---- Main task ---- */

void phone_link_init(void) {
    _list_load();
    memset(&_client, 0, sizeof(_client));
    _client.fd = -1;
    _client.transport = WS_TRANSPORT_BLE;
    // Paired at the device: never a foreign page (configSet remote_update_url).
    _client.own_page = true;
}

void phone_link_apply(void) {
    if (Config.phone_link_on) bluetooth_manager_apply_security_settings();
    _post(&_ev_apply);
}

phone_pair_start_t phone_link_pair_begin(void) {
    if (!bluetooth_manager_is_running() || !Config.phone_link_on) return PHONE_PAIR_OFF;
    if (phone_link_paired_count() >= PHONE_LIST_MAX) return PHONE_PAIR_LIST_FULL;
    if (phone_link_conn_handle() != BLE_HS_CONN_HANDLE_NONE) return PHONE_PAIR_PHONE_CONNECTED;
    if (bluetooth_manager_toy_links() >= CONFIG_BT_NIMBLE_MAX_CONNECTIONS) return PHONE_PAIR_NO_LINK;
    portENTER_CRITICAL(&_mux);
    _window = true;
    _window_until = _now() + PHONE_GATE_WINDOW_MS;
    _pair_state = PHONE_PAIR_WAITING;
    _asking = false;
    _answer = -1;
    portEXIT_CRITICAL(&_mux);
    _post(&_ev_apply);
    return PHONE_PAIR_STARTED;
}

void phone_link_pair_end(void) {
    portENTER_CRITICAL(&_mux);
    _window = false;
    if (_asking) _answer = 0; // a phone still waiting is refused
    portEXIT_CRITICAL(&_mux);
    _post(&_ev_apply);
}

phone_pair_state_t phone_link_pair_state(int* seconds_left, uint32_t* question) {
    uint32_t now = _now();
    portENTER_CRITICAL(&_mux);
    phone_pair_state_t st = _pair_state;
    uint32_t until = st == PHONE_PAIR_ASK ? _prompt_until : _window_until;
    if (question != NULL) *question = _gen; // a connection asks once at most
    portEXIT_CRITICAL(&_mux);
    if (seconds_left != NULL) {
        int32_t left = (int32_t)(until - now);
        *seconds_left = left <= 0 ? 0 : (int)((left + 999) / 1000);
    }
    return st;
}

void phone_link_pair_answer(bool allow, uint32_t question) {
    bool save = false;
    portENTER_CRITICAL(&_mux);
    if (_asking && _answer < 0 && question == _gen) {
        if (allow) {
            // On the list first (in memory, under the lock the DISCONNECT handler takes too), so
            // a phone leaving now keeps or loses its bond consistently with the list.
            int slot = _list_find_locked(&_peer); // never twice (the gate refuses that case)
            for (int i = 0; i < PHONE_LIST_MAX && slot < 0; i++) {
                if (!_list[i].used) slot = i;
            }
            if (slot >= 0 && !_list[slot].used) {
                _list[slot].used = true;
                _list[slot].addr = _peer;
                _list[slot].number = _next_number++;
                save = true;
            }
            _answer = slot >= 0 ? 1 : 0;
            _allowed_here = slot >= 0;
        } else {
            _answer = 0;
        }
        _asking = false;
    }
    portEXIT_CRITICAL(&_mux);
    if (save) _list_save();
    _post(&_ev_apply);
}

static uint32_t _live_last_seq;

void phone_link_main_tick(void) {
    portENTER_CRITICAL(&_mux);
    bool save = _list_save_pending;
    _list_save_pending = false;
    bool asking = _asking;
    phone_addr_t asking_addr = _peer;
    bool pend_erase = _pend_erase;
    _pend_erase = false;
    portEXIT_CRITICAL(&_mux);
    if (save) _list_save();
    // The phone being asked about, kept while it is asked (13.2 rule 6); _pending_cleanup deletes
    // its bond at the next start if the device restarts first.
    if (asking != _pend_saved || pend_erase) {
        nvs_handle_t nvs;
        if (nvs_open(PHONE_NVS_NAMESPACE, NVS_READWRITE, &nvs) == ESP_OK) {
            if (asking) {
                nvs_set_blob(nvs, "pend", &asking_addr, sizeof(asking_addr));
            } else {
                nvs_erase_key(nvs, "pend");
            }
            nvs_commit(nvs);
            nvs_close(nvs);
            _pend_saved = asking;
        }
    }

    // Every pass of the main loop, not only the 250 ms check: AUTO and back to MANUAL on the device
    // could fit in between.
    phone_motor_t motor = _motor_now();
    portENTER_CRITICAL(&_mux);
    phone_lease_seen(&_lease, &motor);
    bool release = _lock_release_pending;
    _lock_release_pending = false;
    bool allowed = _allowed_locked();
    bool sub = _sub_live;
    uint8_t rate = _live_rate;
    bool urgent = _live_urgent;
    portEXIT_CRITICAL(&_mux);
    if (release) control_lock_release_if_owner(PHONE_LINK_LOCK_OWNER);

    // The status bar's Bluetooth icon gets its mark while a phone is connected (12.2).
    static int8_t icon = -2;
    int8_t want = !bluetooth_manager_is_running() ? -1
                  : allowed                       ? BT_ICON_ISCONNECTED
                                                  : BT_ICON_ACTIVE;
    if (want != icon) {
        icon = want;
        ui_set_icon(UI_ICON_BT, want);
    }

    if (!allowed || !sub) return;

    // Live readings (section 9): a new sample when due, or at once after a stop, a run-mode
    // change or a lease stop.
    uint32_t now = _now();
    orgasm_control_sample_info_t info;
    orgasm_control_get_sample_info(&info);
    uint32_t stops = orgasm_control_stop_count();
    int mode = (int)orgasm_control_get_output_mode();
    if (stops != _live_seen_stops || mode != _live_seen_mode) urgent = true;
    bool due = info.seq != _live_last_seq && now - _live_last_ms >= 1000u / (rate ? rate : 1);
    if (!urgent && !due) return;

    phone_live_t r;
    memset(&r, 0, sizeof(r));
    r.seq = info.seq;
    r.sample_ms = info.sample_ms;
    r.pressure = orgasm_control_get_last_pressure();
    r.arousal = orgasm_control_get_arousal();
    r.threshold = info.threshold;
    r.motor = motor_output_speed();
    r.run_mode = mode == OC_AUTOMAITC_CONTROL ? PHONE_LIVE_RUN_AUTOMATIC
                 : mode == OC_PLUGIN_CONTROL  ? PHONE_LIVE_RUN_PLUGIN
                                              : PHONE_LIVE_RUN_MANUAL;
    r.ctl = info.ctl != NULL && strcmp(info.ctl, "cooldown") == 0   ? PHONE_LIVE_CTL_COOLDOWN
            : info.ctl != NULL && strcmp(info.ctl, "resuming") == 0 ? PHONE_LIVE_CTL_RESUMING
                                                                    : PHONE_LIVE_CTL_RUNNING;
    r.denials = edging_stats_page_get_denial_count();
    r.ctl_left_ms = info.ctl_left_ms;
    bool latched = orgasm_control_stop_latched();
    uint8_t flags = 0;
    if (latched) flags |= PHONE_LIVE_F_STOP_LATCHED;
    if (data_logger_is_recording()) flags |= PHONE_LIVE_F_RECORDING;
    if (control_lock_is_locked()) flags |= PHONE_LIVE_F_LOCKED;
    if (orgasm_detection_last_was_rhythmic()) flags |= PHONE_LIVE_F_RHYTHMIC;
    if (orgasm_control_sensor_fault()) flags |= PHONE_LIVE_F_SENSOR_FAULT;
    if (latched && orgasm_control_last_stop_cause() == OC_STOP_PHONE_LOST) {
        flags |= PHONE_LIVE_F_LINK_STOP;
    }
    portENTER_CRITICAL(&_mux);
    if (_lease.drives) flags |= PHONE_LIVE_F_PHONE_DRIVES;
    if (_bcast_dropped) flags |= PHONE_LIVE_F_BROADCAST_DROPPED;
    r.flags = flags;
    _live = r;
    _live_ready = true;
    _live_urgent = false;
    portEXIT_CRITICAL(&_mux);

    _live_seen_stops = stops;
    _live_seen_mode = mode;
    _live_last_seq = info.seq;
    _live_last_ms = now;
    _post(&_ev_live);
}

/* ---- API ---- */

void phone_link_add_state(cJSON* response) {
    cJSON* o = cJSON_AddObjectToObject(response, "phoneLink");
    if (o == NULL) return;
    cJSON_AddBoolToObject(o, "on", Config.phone_link_on);
    cJSON_AddBoolToObject(o, "running", phone_link_running());
    cJSON_AddBoolToObject(o, "connected", phone_link_connected());
    cJSON_AddBoolToObject(o, "drives", phone_link_drives());
    cJSON_AddNumberToObject(o, "paired", phone_link_paired_count());
}

void phone_link_add_info(cJSON* response, const struct websocket_client* client) {
    if (!_is_phone(client)) return;
    cJSON* o = cJSON_AddObjectToObject(response, "ble");
    if (o == NULL) return;
    portENTER_CRITICAL(&_mux);
    uint16_t mtu = _mtu;
    portEXIT_CRITICAL(&_mux);
    cJSON_AddStringToObject(o, "proto", PHONE_PROTO_STR);
    cJSON_AddNumberToObject(o, "mtu", mtu);
    cJSON_AddNumberToObject(o, "maxReply", PHONE_FRAME_MAX_MESSAGE_OUT);
    cJSON_AddNumberToObject(o, "liveMaxHz", PHONE_LIVE_MAX_HZ);
    cJSON_AddNumberToObject(o, "leaseMs", phone_lease_ms(Config.phone_link_lease_ms));
}
