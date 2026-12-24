#ifndef __util__wifi_setup_core_h
#define __util__wifi_setup_core_h

/**
 * WiFi Setup: the device opens a network of its own for a few minutes, a phone joins it
 * from a QR code on the screen, and a page served by the device takes the name and password of the
 * home network. This file is all of it that decides anything, in plain C: no ESP-IDF, no tasks.
 *
 * What it wants done, and what it wants to know, it asks of a ws_port_t. The device's port is
 * system/wifi_setup_hw.c (the real calls, the part that has never run); the tests' port is in
 * test/test_native/test_wifi_setup.c (pretended calls that can be late, repeat themselves or never
 * answer). Nothing is told to this file by events: it asks the port on every tick how things are,
 * so an event that comes late, twice or not at all cannot put it out of step.
 *
 * One task only (the main task). The web server's task works on a copy of the view and hands in
 * what the page asked for (system/wifi_setup.c).
 *
 * Two things are kept apart here, for a second way in later (an app over Bluetooth, Phone Link):
 *   - what is the same whoever asks: the list of networks and what stands for a name, what may be
 *     joined without a password, one attempt at a time, saving only after a join, every ending,
 *     no setup during a session. A request is a ws_ask_t, wherever it came from.
 *   - what belongs to this way in, the device's own network: ws_begin's Bluetooth off, the
 *     network's name and password, open_network and close_network, the count of phones on it,
 *     and the waiting for a phone to read "joined" before it closes. A way in that needs no such
 *     network would skip these five and use the rest as it is.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WS_SSID_MAX 32
#define WS_KEY_MAX 64
#define WS_LIST_MAX 12
// Access points looked at from one scan (the port's side holds them for a moment: about 100
// bytes each). A scan that heard more is not known whole: see ws_list_cut_short.
#define WS_SCAN_MAX 48
// Names heard with a password during this setup, each kept as a hash (ws_list_t): as many as one
// scan can bring.
#define WS_GUARD_MAX 48
#define WS_AP_NAME_LEN 8  // "EOM-7K4Q"
#define WS_AP_PASS_LEN 14 // "kmqw-hxtf-cnpa": 12 of 23 letters, 54 bits
#define WS_TOKEN_LEN 12
#define WS_AP_CHANNEL 1 // when no network was heard to go by
// The device's address in its own network, with the 253 beside it for phones. Not ESP-IDF's
// 192.168.4.1: some home routers use that range, and the device is in both networks for a moment.
#define WS_AP_ADDRESS "192.168.71.1"
#define WS_AP_ADDRESS_BYTES { 192, 168, 71, 1 }
#define WS_AP_MAX_PHONES 2

// Time limits, in milliseconds.
#define WS_SCAN_WAIT_MS 8000 // a scan that does not report is given up
// A scan that cannot start as the setup begins (the station was in the middle of an attempt at
// the saved network, and the driver does one or the other) is asked for again this often, for
// this long.
#define WS_SCAN_RETRY_MS 250
#define WS_SCAN_START_MS 3000
#define WS_IDLE_MS (5 * 60 * 1000)   // no sign of a phone for this long: the setup ends
#define WS_TOTAL_MS (15 * 60 * 1000) // and it never stays open longer than this
#define WS_JOIN_MS 30000             // one attempt to join
#define WS_FAILURE_SETTLE_MS 8000    // a failure the driver reports is believed after this long
#define WS_FAILURE_SLOW_MS 15000     // and "not found" or an unnamed one after this: another try may do it
#define WS_ADDRESS_SIZE 32           // "https://255.255.255.255:65535"
// Joined: the device's network stays this long after the page has read the result, at most this
// long when no page reads it, and this long with no phone connected to read it.
#define WS_RESULT_READ_MS 3000
#define WS_RESULT_WAIT_MS 15000
#define WS_NOBODY_MS 3000
// A page that asked this recently is a phone, whatever the driver counts.
#define WS_PAGE_ALIVE_MS 5000
#define WS_DONE_MS (5 * 60 * 1000) // the last screen (address and code) stays this long
// Joined: Bluetooth comes back this long after the device's network has closed. By then that
// network's memory is free again and the usual web server has taken its share, so that
// Bluetooth's own check for memory (bluetooth_manager_start) counts what is really there.
#define WS_BT_BACK_MS 2000

// Free memory the setup wants before it begins. Bluetooth is turned off for it and gives about
// this much back. Both are estimates: free memory cannot be measured without a device.
#define WS_MIN_HEAP (40 * 1024)
#define WS_BT_HEAP (30 * 1024)

typedef enum {
    WS_OFF = 0,
    WS_STARTING,   // Bluetooth off, looking for networks, opening the device's network
    WS_WAIT_PHONE, // the network is open and nobody is on it: the screen shows its QR code
    WS_WAIT_PAGE,  // a phone has joined; the page has not been fetched yet
    WS_CHOOSE,     // the page is open on a phone
    WS_JOINING,    // trying the home network
    WS_FAILED,     // it did not work; the phone may try again
    WS_JOINED,     // on the home network, saved; the device's own network is about to close
    WS_DONE,       // the device's network is closed; the screen shows where the page is now
} ws_state_t;

typedef enum {
    WS_RESULT_NONE = 0,
    WS_RESULT_DONE,    // joined and saved
    WS_RESULT_ENDED,   // BACK on the device, or Cancel on the page
    WS_RESULT_TIMEOUT, // nobody came, or nobody went on
    WS_RESULT_SESSION, // a session or the motor started
    WS_RESULT_ERROR,   // the device's network could not be opened, or went away
} ws_result_t;

typedef enum {
    WS_BEGUN = 0,
    WS_NO_SESSION, // automatic mode, a plugin mode, or the motor runs
    WS_NO_LOCKED,
    WS_NO_UPDATE,
    WS_NO_CARD, // nowhere to keep the network
    WS_NO_MEMORY,
    WS_NO_BT_OFF, // Bluetooth could not be turned off
} ws_begin_t;

typedef enum { WS_SEC_OPEN = 0, WS_SEC_PSK, WS_SEC_UNSUPPORTED } ws_sec_t;
// WS_SCAN_FAILED: the last look for networks could not start, never reported, or its result
// could not be had. The list is the one from before.
typedef enum { WS_SCAN_IDLE = 0, WS_SCAN_RUNNING, WS_SCAN_DONE, WS_SCAN_FAILED } ws_scan_t;

// What became of Bluetooth when the setup gave it back (only a setup that turned it off does).
typedef enum {
    WS_BT_SAME = 0,  // as before the setup: it was off, or it runs again
    WS_BT_OFF_RULE,  // the settings keep it off beside Wi-Fi (Bluetooth With WiFi is off)
    WS_BT_NO_MEMORY, // it should run again and does not fit beside what runs now
    WS_BT_FAILED,    // it should run again and did not start
} ws_bt_t;

// Why a network was not joined. The numbers are wifi_join_failure_t's (util/wifi_join.h); the
// tests hold the two together.
enum {
    WS_FAIL_NONE = 0,
    WS_FAIL_OTHER,
    WS_FAIL_NOT_FOUND,
    WS_FAIL_SECURITY,
    WS_FAIL_NEEDS_PASSWORD,
    WS_FAIL_WRONG_PASSWORD,
};

typedef struct {
    char ssid[WS_SSID_MAX + 1];
    int8_t rssi;
    uint8_t sec;     // ws_sec_t
    uint8_t channel; // 0: not known
} ws_net_t;

// One access point as a scan heard it, in the port's hands.
typedef struct {
    uint8_t ssid[WS_SSID_MAX]; // not terminated when it is 32 bytes long
    int8_t rssi;
    uint8_t sec; // ws_sec_t
    uint8_t channel;
} ws_seen_t;

typedef struct {
    ws_net_t entry[WS_LIST_MAX]; // strongest first, one per name
    uint8_t count;
    uint16_t seen; // access points heard, listed or not
    // A scan's result is in it, an empty one too. False: nothing is known of the air yet, and
    // nothing in it counts as open (ws_open_refusal).
    bool filled;
    // Names that were heard with a password, or with security the device does not join, and are
    // not listed now: too weak for the list, pushed out of it, or heard by an earlier look of
    // this setup and not by the last one. A hash of the name (14 bits), the kind of security in
    // its two low bits. An open network of such a name is not listed in its place and not joined
    // (ws_list_heard). More of them than fit, or a scan that was not looked at whole
    // (guarded_count above WS_GUARD_MAX): every name that is not listed counts as heard with a
    // password, for the rest of the setup.
    uint16_t guarded[WS_GUARD_MAX];
    uint8_t guarded_count;
} ws_list_t;

// What the screen and the page show. Copied whole for the web server's task.
typedef struct {
    ws_state_t state;
    ws_result_t result; // with WS_OFF: how the last one ended
    char ap_ssid[WS_AP_NAME_LEN + 1];
    char ap_pass[WS_AP_PASS_LEN + 1];
    char token[WS_TOKEN_LEN + 1]; // the page sends it back with every change it asks for
    uint8_t phones;               // connected to the device's network
    bool bt_paused;               // Bluetooth was on and is off for the setup
    uint8_t bt_after;             // ws_bt_t: what became of it when it was given back
    char saved[WS_SSID_MAX + 1];  // the network the device had when the setup began, "" if none
    char ssid[WS_SSID_MAX + 1];   // the network tried or joined
    uint8_t failure;              // WS_FAIL_*, with WS_FAILED
    char ip[WS_ADDRESS_SIZE];     // the control page (ws_page_address), with WS_JOINED and WS_DONE
    uint8_t scan;                 // ws_scan_t
    uint16_t heap_low_kb;         // least free memory seen during this setup, in KB
    ws_list_t list;
} ws_view_t;

typedef struct {
    bool manual;
    uint8_t motor;
    bool locked;
    bool updating;
    bool card; // an SD card is in: the settings are kept on it
    bool bt_running;
    size_t free_heap;
} ws_device_t;

// What may be asked of the setup from outside, carried to the main task. Today the setup's page
// asks (util/wifi_setup_http.c decides which); nothing below knows that it is a web page.
typedef enum {
    WS_REQ_NONE = 0,
    WS_REQ_PAGE, // whoever sets it up is there: the page was fetched, or asks how things are
    WS_REQ_READ, // "joined" has been told
    WS_REQ_SCAN,
    WS_REQ_JOIN,
    WS_REQ_END,
} ws_req_t;

typedef struct {
    ws_req_t request; // WS_REQ_NONE: nothing
    char ssid[WS_SSID_MAX + 1];
    char key[WS_KEY_MAX + 1];
} ws_ask_t;

// What a scan has brought (the port's scan_take).
typedef enum {
    WS_TAKE_NOT_YET = 0, // none has reported
    WS_TAKE_READY,       // its access points can be read
    WS_TAKE_LOST,        // it reported, and its result could not be had, or it did not end well
} ws_take_t;

// The word a scan gives when it ends (ESP-IDF: the status in its event, 0 for success; told is
// false when the event came without one). Only a plain success is a result. Anything else is
// WS_TAKE_LOST for the port's scan_take, and what the driver holds is dropped unread: a scan
// that failed with nothing heard must not read as a scan that heard nothing.
bool ws_scan_ended_well(bool told, uint32_t status);

// The device's side. Every function is called on the main task, and none may wait long.
typedef struct {
    uint32_t (*now_ms)(void);
    void (*device)(ws_device_t* out);
    bool (*bt_stop)(void); // true: Bluetooth is off now
    // On again, if the settings still say so, and what became of it. Joined: called once the
    // usual web server has had time to start (WS_BT_BACK_MS), or at once if the setup is left
    // before that.
    ws_bt_t (*bt_restore)(bool joined);
    void (*random)(uint8_t* out, size_t n);
    // The network the settings name now, whether Wi-Fi is on or not; "" if none.
    void (*saved)(char ssid[WS_SSID_MAX + 1]);

    bool (*scan_start)(void); // false: no scan now
    // Once for a scan that has reported. WS_TAKE_READY: *count access points (WS_SCAN_MAX at
    // most) can be read with scan_read, 0 to *count - 1, until scan_done; *all is false if the
    // scan heard more than these.
    ws_take_t (*scan_take)(uint16_t* count, bool* all);
    void (*scan_read)(uint16_t i, ws_seen_t* out);
    void (*scan_done)(void);

    bool (*ap_open)(const char* ssid, const char* pass, uint8_t channel);
    void (*ap_close)(void);
    bool (*ap_up)(void);       // the device's network is still there
    unsigned (*phones)(void);  // connected to it now
    bool (*serve_start)(void); // the setup's page and its DNS answers
    void (*serve_stop)(void);

    void (*sta_idle)(void); // leave the saved network; no attempts by itself
    bool (*sta_try)(const char* ssid, const char* key);
    bool (*sta_up)(
        char ip[WS_ADDRESS_SIZE], uint8_t* failure
    ); // joined, with the control page's address (ws_page_address); else why not, if known
    void (*sta_drop)(void); // give the attempt up
    void (*save)(const char* ssid, const char* key);
    void (*sta_keep)(void);    // joined: the usual web server may start now
    void (*sta_restore)(void); // not joined: back to the saved network, if there is one

    // The offer at the first start (ws_offer): kept in the device, not on the card.
    bool (*offer_spent)(void);
    void (*offer_spend)(void);
} ws_port_t;

typedef struct {
    const ws_port_t* port;
    ws_view_t view;
    uint32_t begun;  // when the setup began
    uint32_t since;  // when this state began
    uint32_t active; // the last sign of a phone
    uint32_t scan_since;
    uint32_t scan_asked; // when a scan that would not start was last asked for
    uint32_t read_at;
    uint32_t nobody_since;
    uint32_t page_at; // the page's last request
    bool page_seen;
    bool scan_pending; // a scan was started and has not reported
    bool scan_wanted;  // the first scan has not started yet: it is asked for again
    bool bt_owed;      // the setup turned Bluetooth off and has not given it back
    bool read;         // the page has read "joined"
    bool nobody;       // joined, and no phone connected
    bool ap_open;
    bool serving;
    bool trying;              // the driver was given the network
    char key[WS_KEY_MAX + 1]; // only while it is being tried
} ws_t;

void ws_init(ws_t* s, const ws_port_t* port);
ws_begin_t ws_may_begin(const ws_device_t* d);
ws_begin_t ws_begin(ws_t* s, uint32_t now);
void ws_tick(ws_t* s, uint32_t now);

// What was asked for. ssid and key only with WS_REQ_JOIN.
void ws_request(ws_t* s, ws_req_t request, const char* ssid, const char* key, uint32_t now);
void ws_user_end(ws_t* s, uint32_t now);     // BACK or DONE on the device, or its page closed
void ws_control_page(ws_t* s, uint32_t now); // the control page was fetched over the home network

typedef enum { WS_INPUT_OK = 0, WS_BAD_NAME, WS_BAD_KEY } ws_input_t;
ws_input_t ws_check_input(const char* ssid, const char* key);

// A scan's result, one access point at a time. `ssid` need not be terminated (the driver's field
// is 32 bytes of name). Hidden networks and names that are not UTF-8 are left out.
//
// One entry per name. Where a name is heard with more than one kind of security, the stronger
// kind stands for it, whatever the signals and whichever was heard first: a password that the
// device can use (WS_SEC_PSK) before security it does not join (WS_SEC_UNSUPPORTED) before none.
// An open network that carries the name of a protected one, by mistake or to be taken for it, is
// never shown in its place. Signal and channel are those of the kind that stands.
void ws_list_clear(ws_list_t* list); // for a new setup: nothing known
// For the next scan of the same setup: empty, and every name that the list or its memory had with
// a password (or with security the device does not join) remembered. A name once heard with a
// password stays one that has a password for as long as the setup runs, also when a later look
// hears only an open network of that name.
void ws_list_renew(ws_list_t* list);
bool ws_list_add(
    ws_list_t* list, const uint8_t* ssid, size_t len, int8_t rssi, ws_sec_t sec, uint8_t channel
);
// The scan heard more access points than will be given to ws_list_add: what is not looked at
// may be a protected network of any name. Called before the first of them: from here on only
// networks with a password are listed, and no name counts as open (the same when more names
// had to be remembered than fit). ws_list_partial says so, for the page to explain it.
void ws_list_cut_short(ws_list_t* list);
bool ws_list_partial(const ws_list_t* list);
// The kind that stands for a name, listed or not. WS_SEC_OPEN: heard without a password only, or
// not heard at all (a hidden network).
ws_sec_t ws_list_heard(const ws_list_t* list, const char* ssid);
// May `ssid` be joined without a password? WS_FAIL_NONE: yes. Else why not, and it is not tried:
// WS_FAIL_NEEDS_PASSWORD or WS_FAIL_SECURITY, the name was heard with a password, or with
// security the device does not join (an open network of that name is not the one that is meant);
// WS_FAIL_NOT_FOUND, no scan of this setup has brought anything, so nothing is known to be open.
uint8_t ws_open_refusal(const ws_list_t* list, const char* ssid);
// The channel the device's network opens on: that of the strongest network heard, which is most
// likely the one to be joined. Joining a network on another channel moves the device's network
// there.
uint8_t ws_pick_channel(const ws_list_t* list);

// Name, password and token of one setup, from random bytes.
void ws_make_credentials(void (*random)(uint8_t* out, size_t n), ws_view_t* v);
// Where the control page is, as it is shown and typed: "192.168.1.20", with ":<port>" if it is not the
// usual one, and with "https://" before it if Use SSL is on.
void ws_page_address(char* out, size_t size, const char* ip, bool https, uint16_t port);
// What the QR codes say: "WIFI:T:WPA;S:<name>;P:<password>;;" and "http://<address>" (an address that
// begins with "https://" as it is). Returns the
// length, 0 if it does not fit.
size_t ws_wifi_qr_text(const ws_view_t* v, char* out, size_t size);
size_t ws_url_qr_text(const char* address, char* out, size_t size);

/* ---- the offer at the first start ---- */

// "Set up WiFi now?" is for a device that never had a network, and comes once at most.
typedef struct {
    bool card;     // an SD card is in
    bool settings; // its settings file was read, or the card had none and got a new one
    bool network;  // the settings name a network, whether Wi-Fi is on or not
    bool spent;    // kept in the device: the offer was answered, or a network was there before
} ws_offer_t;
// Offer it at this start? *spend: note in the device that it is not to come again.
//  - A network in the settings (set up before, or written into config.json by hand): no, and
//    never again, also if the network is taken out of the file later. Networking > WiFi Setup is
//    the way then.
//  - No card: no. Nothing could be saved, and it would come at every start. Not spent: it comes
//    at the first start with a card.
//  - A settings file that could not be read: no. It may name a network, and a setup would
//    write over it. Not spent.
bool ws_offer(const ws_offer_t* in, bool* spend);

const char* ws_state_name(ws_state_t state); // as the page reads it
const char* ws_sec_name(ws_sec_t sec);
const char* ws_scan_name(uint8_t scan);
const char* ws_failure_name(uint8_t failure);
const char* ws_result_name(ws_result_t result);

#endif
