#include "util/wifi_setup_core.h"
#include <stdio.h>
#include <string.h>

// Letters that are told apart on the device's screen and typed without a second keyboard: no i, l
// or o. The password is typed only where no camera reads the QR code.
static const char PASS_LETTERS[] = "abcdefghjkmnpqrstuvwxyz";
// The network's name is picked from a list, never typed: it only has to differ from a neighbour's.
static const char NAME_SIGNS[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
static const char TOKEN_SIGNS[] = "abcdefghijklmnopqrstuvwxyz234567";

static uint32_t elapsed(uint32_t now, uint32_t then) {
    return now - then; // wraps with the clock
}

static void wipe(char* p, size_t n) {
    volatile char* v = p;
    while (n--)
        *v++ = 0;
}

static void enter(ws_t* s, ws_state_t state, uint32_t now) {
    s->view.state = state;
    s->since = now;
}

/* ---- names for the page ---- */

const char* ws_state_name(ws_state_t state) {
    switch (state) {
    case WS_STARTING: return "starting";
    case WS_WAIT_PHONE: return "wait_phone";
    case WS_WAIT_PAGE: return "wait_page";
    case WS_CHOOSE: return "choose";
    case WS_JOINING: return "joining";
    case WS_FAILED: return "failed";
    case WS_JOINED: return "joined";
    case WS_DONE: return "done";
    default: return "off";
    }
}

const char* ws_sec_name(ws_sec_t sec) {
    switch (sec) {
    case WS_SEC_OPEN: return "open";
    case WS_SEC_PSK: return "psk";
    default: return "unsupported";
    }
}

bool ws_scan_ended_well(bool told, uint32_t status) {
    return told && status == 0;
}

const char* ws_scan_name(uint8_t scan) {
    switch (scan) {
    case WS_SCAN_RUNNING: return "scanning";
    case WS_SCAN_DONE: return "done";
    case WS_SCAN_FAILED: return "failed";
    default: return "idle";
    }
}

const char* ws_failure_name(uint8_t failure) {
    switch (failure) {
    case WS_FAIL_NONE: return "";
    case WS_FAIL_NOT_FOUND: return "not_found";
    case WS_FAIL_SECURITY: return "security";
    case WS_FAIL_NEEDS_PASSWORD: return "needs_password";
    case WS_FAIL_WRONG_PASSWORD: return "wrong_password";
    default: return "failed";
    }
}

const char* ws_result_name(ws_result_t result) {
    switch (result) {
    case WS_RESULT_DONE: return "done";
    case WS_RESULT_ENDED: return "ended";
    case WS_RESULT_TIMEOUT: return "timeout";
    case WS_RESULT_SESSION: return "session";
    case WS_RESULT_ERROR: return "error";
    default: return "";
    }
}

/* ---- what the phone sends ---- */

// Well-formed UTF-8 of `len` bytes, with no NUL in it: what the page can show and the settings
// can keep.
static bool utf8_ok(const uint8_t* s, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t c = s[i];
        size_t n;
        uint32_t cp;
        if (c == 0) return false;
        if (c < 0x80) {
            i++;
            continue;
        } else if ((c & 0xe0) == 0xc0) {
            n = 1;
            cp = c & 0x1f;
        } else if ((c & 0xf0) == 0xe0) {
            n = 2;
            cp = c & 0x0f;
        } else if ((c & 0xf8) == 0xf0) {
            n = 3;
            cp = c & 0x07;
        } else {
            return false;
        }
        if (i + n >= len) return false;
        for (size_t k = 1; k <= n; k++) {
            if ((s[i + k] & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (s[i + k] & 0x3f);
        }
        // No overlong forms, no surrogates, nothing past U+10FFFF.
        static const uint32_t least[] = { 0, 0x80, 0x800, 0x10000 };
        if (cp < least[n] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
        i += n + 1;
    }
    return true;
}

static bool is_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

ws_input_t ws_check_input(const char* ssid, const char* key) {
    size_t n = ssid != NULL ? strlen(ssid) : 0;
    if (n == 0 || n > WS_SSID_MAX || !utf8_ok((const uint8_t*)ssid, n)) return WS_BAD_NAME;
    size_t k = key != NULL ? strlen(key) : 0;
    if (k == 0) return WS_INPUT_OK; // an open network
    if (k == 64) {
        for (size_t i = 0; i < k; i++) {
            if (!is_hex(key[i])) return WS_BAD_KEY;
        }
        return WS_INPUT_OK;
    }
    if (k < 8 || k > 63) return WS_BAD_KEY;
    // A passphrase is printable ASCII (IEEE 802.11, annex on passphrases).
    for (size_t i = 0; i < k; i++) {
        if (key[i] < 32 || key[i] > 126) return WS_BAD_KEY;
    }
    return WS_INPUT_OK;
}

/* ---- the list of networks ---- */

void ws_list_clear(ws_list_t* list) {
    memset(list, 0, sizeof(*list));
}

static void swap_entries(ws_list_t* list, size_t a, size_t b) {
    ws_net_t t = list->entry[a];
    list->entry[a] = list->entry[b];
    list->entry[b] = t;
}

// Move entry `i` to where it belongs, strongest first. Up for a new or a stronger one; down for
// one whose signal is now that of a weaker access point with the stronger kind of security.
static void settle(ws_list_t* list, size_t i) {
    while (i > 0 && list->entry[i].rssi > list->entry[i - 1].rssi) {
        swap_entries(list, i, i - 1);
        i--;
    }
    while (i + 1 < list->count && list->entry[i].rssi < list->entry[i + 1].rssi) {
        swap_entries(list, i, i + 1);
        i++;
    }
}

// Which kind stands for a name that is heard with more than one: 2 a password the device can
// use, 1 security it does not join, 0 none. Anything that is not one of the three is not open.
static uint8_t sec_rank(uint8_t sec) {
    return sec == WS_SEC_OPEN ? 0 : sec == WS_SEC_PSK ? 2 : 1;
}

static ws_sec_t rank_sec(uint8_t rank) {
    return rank == 2 ? WS_SEC_PSK : rank == 1 ? WS_SEC_UNSUPPORTED : WS_SEC_OPEN;
}

// A name as the guarded names are kept: FNV-1a folded to 14 bits, the two low bits free for the
// kind. Two names with one hash (one pair in 16,000): an open network is then taken for a
// protected one, which is the careful side.
static uint16_t name_hash(const uint8_t* ssid, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h ^= ssid[i];
        h *= 16777619u;
    }
    h ^= h >> 14;
    h ^= h >> 28;
    return (uint16_t)((h & 0x3fff) << 2);
}

// The kind (as sec_rank) that a name which is not listed was heard with. 0: open, or not heard.
static uint8_t guarded_rank(const ws_list_t* list, uint16_t hash) {
    if (list->guarded_count > WS_GUARD_MAX) return 2; // not all are known: any of them
    for (size_t i = 0; i < list->guarded_count; i++) {
        if ((list->guarded[i] & ~3u) == hash) return (uint8_t)(list->guarded[i] & 3);
    }
    return 0;
}

// A protected name that is heard and not listed, or no longer.
static void guard(ws_list_t* list, uint16_t hash, uint8_t rank) {
    if (rank == 0 || list->guarded_count > WS_GUARD_MAX) return;
    for (size_t i = 0; i < list->guarded_count; i++) {
        if ((list->guarded[i] & ~3u) != hash) continue;
        if (rank > (list->guarded[i] & 3)) list->guarded[i] = (uint16_t)(hash | rank);
        return;
    }
    if (list->guarded_count == WS_GUARD_MAX) {
        list->guarded_count = WS_GUARD_MAX + 1; // no room: from here on, all that is not listed
        return;
    }
    list->guarded[list->guarded_count++] = (uint16_t)(hash | rank);
}

void ws_list_renew(ws_list_t* list) {
    for (size_t i = 0; i < list->count && i < WS_LIST_MAX; i++) {
        const ws_net_t* e = &list->entry[i];
        guard(list, name_hash((const uint8_t*)e->ssid, strlen(e->ssid)), sec_rank(e->sec));
    }
    memset(list->entry, 0, sizeof(list->entry));
    list->count = 0;
    list->seen = 0;
    list->filled = true;
}

void ws_list_cut_short(ws_list_t* list) {
    list->guarded_count = WS_GUARD_MAX + 1;
}

bool ws_list_partial(const ws_list_t* list) {
    return list->guarded_count > WS_GUARD_MAX;
}

bool ws_list_add(
    ws_list_t* list, const uint8_t* ssid, size_t len, int8_t rssi, ws_sec_t sec, uint8_t channel
) {
    if (list->seen < UINT16_MAX) list->seen++;
    // The driver's field is 33 bytes with a terminator; a name may stop at a NUL before `len`.
    size_t n = 0;
    while (n < len && n < WS_SSID_MAX && ssid[n] != 0)
        n++;
    if (n == 0 || !utf8_ok(ssid, n)) return false;

    if (sec != WS_SEC_OPEN && sec != WS_SEC_PSK) sec = WS_SEC_UNSUPPORTED;
    uint8_t rank = sec_rank((uint8_t)sec);
    for (size_t i = 0; i < list->count; i++) {
        ws_net_t* e = &list->entry[i];
        if (strlen(e->ssid) != n || memcmp(e->ssid, ssid, n) != 0) continue;
        // Another access point of the same name. A weaker kind of security never takes the
        // place of a stronger one, however strong its signal: an open network of the home
        // network's name would else be shown, and joined, as one that needs no password. Of one
        // kind, the stronger signal is the one to show. Signal and channel are always those of
        // the kind that stands.
        uint8_t have = sec_rank(e->sec);
        if (rank < have || (rank == have && rssi <= e->rssi)) return false;
        e->rssi = rssi;
        e->sec = (uint8_t)sec;
        e->channel = channel;
        settle(list, i);
        return true;
    }

    // Not listed. Heard before with a stronger kind, by this scan or an earlier one of the same
    // setup, that is not in the list: this one is not listed in its place.
    uint16_t hash = name_hash(ssid, n);
    if (rank < guarded_rank(list, hash)) return false;

    size_t at;
    if (list->count < WS_LIST_MAX) {
        at = list->count++;
    } else {
        at = WS_LIST_MAX - 1; // the weakest
        if (rssi <= list->entry[at].rssi) {
            guard(list, hash, rank); // no room for it, but it was heard
            return false;
        }
        // The weakest makes room, and is remembered the same way.
        const ws_net_t* gone = &list->entry[at];
        guard(list, name_hash((const uint8_t*)gone->ssid, strlen(gone->ssid)), sec_rank(gone->sec));
    }
    ws_net_t* e = &list->entry[at];
    memset(e, 0, sizeof(*e));
    memcpy(e->ssid, ssid, n);
    e->rssi = rssi;
    e->sec = (uint8_t)sec;
    e->channel = channel;
    settle(list, at);
    return true;
}

ws_sec_t ws_list_heard(const ws_list_t* list, const char* ssid) {
    size_t n = strlen(ssid);
    for (size_t i = 0; i < list->count; i++) {
        const ws_net_t* e = &list->entry[i];
        if (strlen(e->ssid) == n && memcmp(e->ssid, ssid, n) == 0) return (ws_sec_t)e->sec;
    }
    return rank_sec(guarded_rank(list, name_hash((const uint8_t*)ssid, n)));
}

uint8_t ws_open_refusal(const ws_list_t* list, const char* ssid) {
    if (!list->filled) return WS_FAIL_NOT_FOUND;
    switch (ws_list_heard(list, ssid)) {
    case WS_SEC_OPEN: return WS_FAIL_NONE;
    case WS_SEC_PSK: return WS_FAIL_NEEDS_PASSWORD;
    default: return WS_FAIL_SECURITY;
    }
}

uint8_t ws_pick_channel(const ws_list_t* list) {
    // 1 to 11 only: an access point may not send on 12 and 13 everywhere.
    if (list->count > 0 && list->entry[0].channel >= 1 && list->entry[0].channel <= 11) {
        return list->entry[0].channel;
    }
    return WS_AP_CHANNEL;
}

/* ---- name, password and token of one setup ---- */

// One sign out of `count`, each as likely as the next.
static char draw(void (*random)(uint8_t* out, size_t n), const char* signs, unsigned count) {
    unsigned limit = 256 - 256 % count;
    uint8_t b = 0;
    for (int tries = 0; tries < 64; tries++) {
        random(&b, 1);
        if (b < limit) break;
    }
    return signs[b % count];
}

void ws_make_credentials(void (*random)(uint8_t* out, size_t n), ws_view_t* v) {
    memcpy(v->ap_ssid, "EOM-", 4);
    for (int i = 4; i < WS_AP_NAME_LEN; i++)
        v->ap_ssid[i] = draw(random, NAME_SIGNS, sizeof(NAME_SIGNS) - 1);
    v->ap_ssid[WS_AP_NAME_LEN] = '\0';
    // Three groups of four, with the dashes part of the password: what the screen shows is what is
    // typed.
    for (int i = 0; i < WS_AP_PASS_LEN; i++) {
        v->ap_pass[i] = i % 5 == 4 ? '-' : draw(random, PASS_LETTERS, sizeof(PASS_LETTERS) - 1);
    }
    v->ap_pass[WS_AP_PASS_LEN] = '\0';
    for (int i = 0; i < WS_TOKEN_LEN; i++)
        v->token[i] = draw(random, TOKEN_SIGNS, sizeof(TOKEN_SIGNS) - 1);
    v->token[WS_TOKEN_LEN] = '\0';
}

size_t ws_wifi_qr_text(const ws_view_t* v, char* out, size_t size) {
    // Neither part has a sign that this form would need escaped (\ ; , " :).
    int n = snprintf(out, size, "WIFI:T:WPA;S:%s;P:%s;;", v->ap_ssid, v->ap_pass);
    return n > 0 && (size_t)n < size ? (size_t)n : 0;
}

void ws_page_address(char* out, size_t size, const char* ip, bool https, uint16_t port) {
    const char* scheme = https ? "https://" : "";
    if (port == (https ? 443 : 80)) {
        snprintf(out, size, "%s%s", scheme, ip);
    } else {
        snprintf(out, size, "%s%s:%u", scheme, ip, (unsigned)port);
    }
}

size_t ws_url_qr_text(const char* address, char* out, size_t size) {
    if (address == NULL || address[0] == '\0') return 0;
    const char* scheme = strncmp(address, "https://", 8) == 0 ? "" : "http://";
    int n = snprintf(out, size, "%s%s", scheme, address);
    return n > 0 && (size_t)n < size ? (size_t)n : 0;
}

/* ---- the offer at the first start ---- */

bool ws_offer(const ws_offer_t* in, bool* spend) {
    // A device that has a network is not a new one, however it came by it.
    *spend = in->network && !in->spent;
    if (in->network || in->spent) return false;
    return in->card && in->settings;
}

/* ---- the setup ---- */

void ws_init(ws_t* s, const ws_port_t* port) {
    memset(s, 0, sizeof(*s));
    s->port = port;
}

ws_begin_t ws_may_begin(const ws_device_t* d) {
    if (!d->manual || d->motor > 0) return WS_NO_SESSION;
    if (d->locked) return WS_NO_LOCKED;
    if (d->updating) return WS_NO_UPDATE;
    if (!d->card) return WS_NO_CARD;
    if (d->free_heap + (d->bt_running ? WS_BT_HEAP : 0) < WS_MIN_HEAP) return WS_NO_MEMORY;
    return WS_BEGUN;
}

// Bluetooth back, if this setup turned it off, and what became of it for the screen to say.
static void bt_back(ws_t* s, bool joined) {
    if (!s->bt_owed) return;
    s->bt_owed = false;
    s->view.bt_after = (uint8_t)s->port->bt_restore(joined);
    s->view.bt_paused = false;
}

// The one way out of every state. The device's network, its page and an attempt under way all go;
// the station and Bluetooth go back to what the settings say.
static void end(ws_t* s, ws_result_t result, uint32_t now) {
    const ws_port_t* p = s->port;
    ws_state_t was = s->view.state;
    if (was == WS_OFF) return;
    bool joined = was == WS_JOINED || was == WS_DONE;
    if (s->trying) p->sta_drop();
    s->trying = false;
    wipe(s->key, sizeof(s->key));
    if (s->serving) p->serve_stop();
    s->serving = false;
    if (s->ap_open) p->ap_close();
    s->ap_open = false;
    if (was != WS_DONE) { // there, it was done when the device's network closed
        if (joined) {
            p->sta_keep();
        } else {
            p->sta_restore();
        }
    }
    bt_back(s, joined); // unless it is back already
    s->scan_pending = false;
    s->scan_wanted = false;
    s->view.result = joined ? WS_RESULT_DONE : result;
    s->view.bt_paused = false;
    s->view.phones = 0;
    s->view.scan = WS_SCAN_IDLE;
    // Nothing of this setup opens the next one.
    wipe(s->view.ap_pass, sizeof(s->view.ap_pass));
    wipe(s->view.token, sizeof(s->view.token));
    enter(s, WS_OFF, now);
}

// Joined: the device's network has done its work. The usual web server starts on the home network.
static void close_network(ws_t* s, uint32_t now) {
    const ws_port_t* p = s->port;
    if (s->serving) p->serve_stop();
    s->serving = false;
    if (s->ap_open) p->ap_close();
    s->ap_open = false;
    p->sta_keep();
    // Bluetooth follows in a moment (WS_BT_BACK_MS, ws_tick), or as the setup is left.
    s->view.phones = 0;
    wipe(s->view.ap_pass, sizeof(s->view.ap_pass));
    wipe(s->view.token, sizeof(s->view.token));
    enter(s, WS_DONE, now);
}

static void open_network(ws_t* s, uint32_t now) {
    const ws_port_t* p = s->port;
    if (!p->ap_open(s->view.ap_ssid, s->view.ap_pass, ws_pick_channel(&s->view.list))) {
        end(s, WS_RESULT_ERROR, now);
        return;
    }
    s->ap_open = true;
    if (!p->serve_start()) {
        end(s, WS_RESULT_ERROR, now);
        return;
    }
    s->serving = true;
    s->active = now;
    enter(s, WS_WAIT_PHONE, now);
}

ws_begin_t ws_begin(ws_t* s, uint32_t now) {
    const ws_port_t* p = s->port;
    if (s->view.state == WS_DONE) end(s, WS_RESULT_DONE, now);
    if (s->view.state != WS_OFF) return WS_BEGUN; // it runs already

    ws_device_t d;
    memset(&d, 0, sizeof(d));
    p->device(&d);
    ws_begin_t why = ws_may_begin(&d);
    if (why != WS_BEGUN) return why;
    if (d.bt_running && !p->bt_stop()) return WS_NO_BT_OFF;

    const ws_port_t* port = s->port;
    memset(s, 0, sizeof(*s));
    s->port = port;
    s->view.bt_paused = s->bt_owed = d.bt_running;
    s->view.heap_low_kb = UINT16_MAX;
    ws_make_credentials(p->random, &s->view);
    // What a join will replace, for the page and the screen to say before it. Until a join it
    // stays the device's network: nothing is saved, and every other ending goes back to it.
    p->saved(s->view.saved);
    s->view.saved[WS_SSID_MAX] = '\0';
    s->begun = now;
    enter(s, WS_STARTING, now);
    // The station is the setup's from here: an attempt at the saved network that is under way,
    // or due after a pause, would take the radio to other channels under the phone.
    p->sta_idle();
    // Look for networks before the device's own network opens: the list is there when the page
    // opens, and the network can open on the channel it will most likely have to move to anyway.
    s->scan_since = now;
    s->scan_asked = now;
    s->view.scan = WS_SCAN_RUNNING;
    if (p->scan_start()) {
        s->scan_pending = true;
    } else {
        // The driver does not scan while it is still letting go of an attempt (sta_idle, just
        // now). Asked again in a moment (ws_tick).
        s->scan_wanted = true;
    }
    return WS_BEGUN;
}

static void fail(ws_t* s, uint8_t failure, uint32_t now) {
    if (s->trying) s->port->sta_drop();
    s->trying = false;
    wipe(s->key, sizeof(s->key));
    s->view.failure = failure != WS_FAIL_NONE ? failure : WS_FAIL_OTHER;
    s->active = now; // as long to try again as to come at all
    enter(s, WS_FAILED, now);
}

static void try_now(ws_t* s, uint32_t now) {
    // No password, although the scan heard this name with one, or with security the device does
    // not join: an open network of that name is not the one that is meant, and joining it would
    // put the device and its control page into somebody else's network. Not tried. (With a
    // password the driver takes nothing below WPA2: station_config in wifi_manager.c.) Checked
    // here, the one place an attempt starts, so a scan that a join waited for counts too.
    // The same before any look for networks has brought a result: nothing is known to be open.
    if (s->key[0] == '\0') {
        uint8_t why = ws_open_refusal(&s->view.list, s->view.ssid);
        if (why != WS_FAIL_NONE) {
            fail(s, why, now);
            return;
        }
    }
    if (!s->port->sta_try(s->view.ssid, s->key)) {
        fail(s, WS_FAIL_OTHER, now);
        return;
    }
    s->trying = true;
    s->since = now; // the attempt's time starts here, not at the request
}

// A scan has reported: what it heard goes into the list. False: none has reported yet.
static bool scan_taken(ws_t* s) {
    const ws_port_t* p = s->port;
    uint16_t count = 0;
    bool all = true;
    ws_take_t take = p->scan_take(&count, &all);
    if (take == WS_TAKE_NOT_YET) return false;
    if (take != WS_TAKE_READY) {
        // Its result could not be had. The list stays the one from before, with all it
        // remembers: an empty list here would make every name look as if nothing with a
        // password had been heard of it.
        s->view.scan = WS_SCAN_FAILED;
        return true;
    }
    if (count > WS_SCAN_MAX) {
        count = WS_SCAN_MAX;
        all = false;
    }
    ws_list_t* list = &s->view.list;
    ws_list_renew(list);
    // More than can be looked at: one of the rest may be the protected network of a name that
    // looks open in what is read below. No open network is listed then (ws_list_add).
    if (!all) ws_list_cut_short(list);
    // Those with a password first, then the open ones. ws_list_add never lets an open network
    // stand for a protected one of the same name, in either order; in this order the list is
    // also exactly the strongest names.
    for (int open = 0; open <= 1; open++) {
        for (uint16_t i = 0; i < count; i++) {
            ws_seen_t seen;
            memset(&seen, 0, sizeof(seen));
            p->scan_read(i, &seen);
            if ((seen.sec == WS_SEC_OPEN) != (open == 1)) continue;
            ws_list_add(
                list, seen.ssid, sizeof(seen.ssid), seen.rssi, (ws_sec_t)seen.sec, seen.channel
            );
        }
    }
    p->scan_done();
    s->view.scan = WS_SCAN_DONE;
    return true;
}

static void scan_ended(ws_t* s, uint32_t now) {
    s->scan_pending = false;
    s->scan_wanted = false;
    if (s->view.state == WS_STARTING) {
        open_network(s, now);
    } else if (s->view.state == WS_JOINING && !s->trying) {
        try_now(s, now); // the request waited for the scan: the driver does one or the other
    }
}

static void join_tick(ws_t* s, uint32_t now) {
    const ws_port_t* p = s->port;
    if (!s->trying) return; // waits for a scan
    char ip[WS_ADDRESS_SIZE] = "";
    uint8_t failure = WS_FAIL_NONE;
    if (p->sta_up(ip, &failure)) {
        // It works: only now is anything saved.
        p->save(s->view.ssid, s->key);
        wipe(s->key, sizeof(s->key));
        s->trying = false;
        ip[sizeof(ip) - 1] = '\0';
        memcpy(s->view.ip, ip, sizeof(s->view.ip));
        s->read = false;
        s->nobody = s->view.phones == 0;
        s->nobody_since = now;
        enter(s, WS_JOINED, now);
        return;
    }
    uint32_t took = elapsed(now, s->since);
    // The driver tries a few times; its first reason is not yet the answer.
    // A wrong password stays wrong; a network not found may answer the next look for it.
    bool slow = failure == WS_FAIL_NOT_FOUND || failure == WS_FAIL_OTHER;
    bool told = failure != WS_FAIL_NONE &&
                took >= (slow ? WS_FAILURE_SLOW_MS : WS_FAILURE_SETTLE_MS);
    if (told || took >= WS_JOIN_MS) fail(s, failure, now);
}

static void joined_tick(ws_t* s, uint32_t now) {
    // The device's network stays for as long as a phone may still read how it ended.
    if (s->view.phones == 0) {
        if (!s->nobody) {
            s->nobody = true;
            s->nobody_since = now;
        }
    } else {
        s->nobody = false;
    }
    if ((s->read && elapsed(now, s->read_at) >= WS_RESULT_READ_MS) ||
        (s->nobody && elapsed(now, s->nobody_since) >= WS_NOBODY_MS) ||
        elapsed(now, s->since) >= WS_RESULT_WAIT_MS) {
        close_network(s, now);
    }
}

static void phones_now(ws_t* s, unsigned connected, uint32_t now) {
    uint8_t n = connected > 255 ? 255 : (uint8_t)connected;
    // A page that still asks is a phone: the driver's count may be behind, or wrong.
    if (n == 0 && s->page_seen && elapsed(now, s->page_at) < WS_PAGE_ALIVE_MS) n = 1;
    if (n > s->view.phones) s->active = now;
    s->view.phones = n;
    if (s->view.state == WS_WAIT_PHONE && n > 0) {
        enter(s, WS_WAIT_PAGE, now);
    } else if ((s->view.state == WS_WAIT_PAGE || s->view.state == WS_CHOOSE) && n == 0) {
        // Gone before anything was chosen: the screen shows the QR code again. The time that
        // counts is still that of the last sign of a phone.
        enter(s, WS_WAIT_PHONE, now);
    }
}

void ws_tick(ws_t* s, uint32_t now) {
    const ws_port_t* p = s->port;
    if (s->view.state == WS_OFF) return;

    // A session that begins ends the setup: the radio is the session's.
    ws_device_t d;
    memset(&d, 0, sizeof(d));
    p->device(&d);
    if (!d.manual || d.motor > 0) {
        end(s, WS_RESULT_SESSION, now);
        return;
    }
    // For the first runs on a device: what the setup leaves free at its worst (the page's status
    // carries it). It only ever falls, so it does not make the screen redraw.
    size_t free_kb = d.free_heap / 1024;
    if (free_kb < s->view.heap_low_kb) s->view.heap_low_kb = (uint16_t)free_kb;

    if (s->view.state == WS_DONE) {
        if (elapsed(now, s->since) >= WS_BT_BACK_MS) bt_back(s, true);
        if (elapsed(now, s->since) >= WS_DONE_MS) end(s, WS_RESULT_DONE, now);
        return;
    }

    if (s->scan_wanted) {
        // The first scan would not start. Asked again until it does; without one the device's
        // network opens all the same, and the page can ask to look again.
        if (elapsed(now, s->scan_asked) >= WS_SCAN_RETRY_MS) {
            s->scan_asked = now;
            if (p->scan_start()) {
                s->scan_wanted = false;
                s->scan_pending = true;
                s->scan_since = now;
            }
        }
        if (s->scan_wanted && elapsed(now, s->scan_since) >= WS_SCAN_START_MS) {
            s->view.scan = WS_SCAN_FAILED;
            scan_ended(s, now);
            if (s->view.state == WS_OFF) return;
        }
    }
    if (s->scan_pending) {
        bool reported = scan_taken(s);
        if (!reported && elapsed(now, s->scan_since) >= WS_SCAN_WAIT_MS) {
            s->view.scan = WS_SCAN_FAILED; // it never reported
            reported = true;
        }
        if (reported) {
            scan_ended(s, now);
            if (s->view.state == WS_OFF) return;
        }
    }

    if (s->ap_open) {
        if (!p->ap_up()) {
            // Gone without being closed here. Joined and saved: that stands.
            s->ap_open = false;
            if (s->view.state == WS_JOINED) {
                close_network(s, now);
            } else {
                end(s, WS_RESULT_ERROR, now);
            }
            return;
        }
        phones_now(s, p->phones(), now);
    }

    switch (s->view.state) {
    case WS_WAIT_PHONE:
    case WS_WAIT_PAGE:
    case WS_CHOOSE:
    case WS_FAILED:
        if (elapsed(now, s->active) >= WS_IDLE_MS || elapsed(now, s->begun) >= WS_TOTAL_MS) {
            end(s, WS_RESULT_TIMEOUT, now);
        }
        break;
    case WS_JOINING: join_tick(s, now); break;
    case WS_JOINED: joined_tick(s, now); break;
    default: break;
    }
}

void ws_request(ws_t* s, ws_req_t request, const char* ssid, const char* key, uint32_t now) {
    ws_state_t st = s->view.state;
    // The page is served only while the device's network is open.
    if (st == WS_OFF || st == WS_STARTING || st == WS_DONE || request == WS_REQ_NONE) return;
    s->active = now;
    s->page_at = now;
    s->page_seen = true;
    bool waiting = st == WS_WAIT_PHONE || st == WS_WAIT_PAGE;
    bool open = waiting || st == WS_CHOOSE || st == WS_FAILED; // a network may be chosen

    switch (request) {
    case WS_REQ_PAGE:
        // Somebody reads the page: that is a phone, whatever the driver's count says.
        if (waiting) enter(s, WS_CHOOSE, now);
        break;
    case WS_REQ_READ:
        if (st == WS_JOINED && !s->read) {
            s->read = true;
            s->read_at = now;
        }
        break;
    case WS_REQ_SCAN:
        if (!open) break;
        if (waiting) enter(s, WS_CHOOSE, now);
        if (s->scan_pending) break; // its result answers this request too
        if (s->port->scan_start()) {
            s->scan_pending = true;
            s->scan_since = now;
            s->view.scan = WS_SCAN_RUNNING;
        } else {
            s->view.scan = WS_SCAN_FAILED; // the list stays as it was
        }
        break;
    case WS_REQ_JOIN:
        if (!open || ws_check_input(ssid, key) != WS_INPUT_OK) break;
        memset(s->view.ssid, 0, sizeof(s->view.ssid));
        memcpy(s->view.ssid, ssid, strlen(ssid));
        memset(s->key, 0, sizeof(s->key));
        if (key != NULL) memcpy(s->key, key, strlen(key));
        s->view.failure = WS_FAIL_NONE;
        s->view.ip[0] = '\0';
        s->trying = false;
        enter(s, WS_JOINING, now);
        if (!s->scan_pending) try_now(s, now);
        break;
    case WS_REQ_END: end(s, WS_RESULT_ENDED, now); break;
    default: break;
    }
}

void ws_user_end(ws_t* s, uint32_t now) {
    end(s, WS_RESULT_ENDED, now);
}

void ws_control_page(ws_t* s, uint32_t now) {
    // The page that the last screen points to was opened: nothing is left to show.
    if (s->view.state == WS_DONE) end(s, WS_RESULT_DONE, now);
}
