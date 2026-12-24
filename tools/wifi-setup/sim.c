/**
 * WiFi Setup on a computer: the device's own code behind real sockets, with a pretended device.
 *
 * Built from the firmware's files as they are: the rules (src/util/wifi_setup_core.c), the page's
 * requests (src/util/wifi_setup_http.c), the name answers (src/util/dns_catch.c), the meeting
 * point of the tasks (src/system/wifi_setup.c), the sockets (src/system/wifi_setup_net.c) and the
 * page (include/assets/setup_page.h). Only the ESP-IDF calls (src/system/wifi_setup_hw.c) are
 * replaced, by the port below. It listens on this computer's own address (127.0.0.1) and nowhere
 * else.
 *
 *   sim HTTP_PORT DNS_PORT [--demo] [--strict]
 *
 * --demo: for a look in a browser. A phone "joins" when the page is first asked for, and the
 *         network "Home" takes the password "correct horse"; any other password is wrong.
 * --strict: refuse what does not come over the device's own network, as the device does. On a
 *         computer that is everything: the test for "closed without an answer".
 *
 * It is steered by lines on its input, and answers each with one line (see command() below);
 * every call the rules make to the device is printed as "call ...".
 */
#include "assets/setup_page.h"
#include "system/wifi_setup.h"
#include "system/wifi_setup_net.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>

static struct {
    uint32_t skipped; // milliseconds the clock was moved ahead
    ws_device_t dev;
    bool demo;
    bool scan_auto;
    bool scan_running;
    uint32_t scan_at;
    bool scan_reported;
    bool scan_lost;    // the next scan's result cannot be had
    ws_seen_t air[64]; // the access points a scan hears
    unsigned air_count;
    char saved[WS_SSID_MAX + 1]; // the network the device has
    bool ap_ok, ap_up, serve_ok;
    unsigned phones;
    bool try_ok, sta_up, trying;
    uint32_t try_at;
    uint8_t sta_failure;
    char tried_key[WS_KEY_MAX + 1];
    uint32_t seed;
} sim;

static uint32_t real_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint32_t)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
}

static uint32_t p_now(void) {
    return real_ms() + sim.skipped;
}

static void p_device(ws_device_t* d) {
    *d = sim.dev;
}

static bool p_bt_stop(void) {
    puts("call bt_stop");
    sim.dev.bt_running = false;
    return true;
}

static ws_bt_t p_bt_restore(bool joined) {
    printf("call bt_restore joined=%d\n", joined);
    return WS_BT_SAME;
}

static void p_saved(char ssid[WS_SSID_MAX + 1]) {
    snprintf(ssid, WS_SSID_MAX + 1, "%s", sim.saved);
}

static void p_random(uint8_t* out, size_t n) {
    for (size_t i = 0; i < n; i++) {
        sim.seed = sim.seed * 1103515245u + 12345u;
        out[i] = (uint8_t)(sim.seed >> 16);
    }
}

static bool p_scan_start(void) {
    puts("call scan_start");
    sim.scan_running = true;
    sim.scan_reported = false;
    sim.scan_at = p_now();
    return true;
}

static ws_take_t p_scan_take(uint16_t* count, bool* all) {
    if (sim.scan_running && sim.scan_auto && p_now() - sim.scan_at >= 400) sim.scan_reported = true;
    if (!sim.scan_reported) return WS_TAKE_NOT_YET;
    sim.scan_reported = false;
    sim.scan_running = false;
    if (sim.scan_lost) {
        sim.scan_lost = false;
        puts("call scan_take lost");
        return WS_TAKE_LOST;
    }
    *count = (uint16_t)(sim.air_count < WS_SCAN_MAX ? sim.air_count : WS_SCAN_MAX);
    *all = sim.air_count <= WS_SCAN_MAX;
    return WS_TAKE_READY;
}

static void p_scan_read(uint16_t i, ws_seen_t* out) {
    if (i < sim.air_count) *out = sim.air[i];
}

static void p_scan_done(void) {
}

static bool p_ap_open(const char* ssid, const char* pass, uint8_t channel) {
    // The password of a setup that exists on this computer only.
    printf("call ap_open ssid=%s pass=%s channel=%u\n", ssid, pass, (unsigned)channel);
    sim.ap_up = sim.ap_ok;
    return sim.ap_ok;
}

static void p_ap_close(void) {
    puts("call ap_close");
    sim.ap_up = false;
    sim.phones = 0;
}

static bool p_ap_up(void) {
    return sim.ap_up;
}

static unsigned p_phones(void) {
    return sim.phones;
}

static uint16_t http_port, dns_port;
static char host[32];
static bool strict;

static bool p_serve_start(void) {
    puts("call serve_start");
    if (!sim.serve_ok) return false;
    const ws_net_config_t config = {
        .address = { 127, 0, 0, 1 },
        .http_port = http_port,
        .dns_port = dns_port,
        .host = host,
        .own_network_only = strict,
        .page = SETUP_PAGE_GZ,
        .page_len = SETUP_PAGE_GZ_LEN,
        .now_ms = p_now,
    };
    return ws_net_open(&config);
}

static void p_serve_stop(void) {
    puts("call serve_stop");
    ws_net_close(); // on the device its task does this a moment later
}

static void p_sta_idle(void) {
    puts("call sta_idle");
}

static bool p_sta_try(const char* ssid, const char* key) {
    // Never the password itself, here as on the device.
    printf("call sta_try ssid=%s key_len=%u\n", ssid, (unsigned)strlen(key));
    snprintf(sim.tried_key, sizeof(sim.tried_key), "%s", key);
    sim.trying = true;
    sim.try_at = p_now();
    if (sim.demo) {
        sim.sta_up = false;
        sim.sta_failure = WS_FAIL_NONE;
    }
    return sim.try_ok;
}

static bool p_sta_up(char ip[WS_ADDRESS_SIZE], uint8_t* failure) {
    if (sim.demo && sim.trying && p_now() - sim.try_at >= 2000) {
        bool right = strcmp(sim.tried_key, "correct horse") == 0 || sim.tried_key[0] == '\0';
        sim.sta_up = right;
        sim.sta_failure = right ? WS_FAIL_NONE : WS_FAIL_WRONG_PASSWORD;
    }
    *failure = sim.sta_failure;
    if (!sim.sta_up) return false;
    snprintf(ip, 20, "192.168.1.20");
    return true;
}

static void p_sta_drop(void) {
    puts("call sta_drop");
    sim.trying = false;
}

static void p_save(const char* ssid, const char* key) {
    printf("call save ssid=%s key_len=%u\n", ssid, (unsigned)strlen(key));
    sim.trying = false;
}

static void p_sta_keep(void) {
    puts("call sta_keep");
}

static void p_sta_restore(void) {
    puts("call sta_restore");
}

static bool p_offer_spent(void) {
    return false;
}

static void p_offer_spend(void) {
}

const ws_port_t WIFI_SETUP_PORT = {
    .now_ms = p_now,
    .device = p_device,
    .bt_stop = p_bt_stop,
    .bt_restore = p_bt_restore,
    .random = p_random,
    .saved = p_saved,
    .scan_start = p_scan_start,
    .scan_take = p_scan_take,
    .scan_read = p_scan_read,
    .scan_done = p_scan_done,
    .ap_open = p_ap_open,
    .ap_close = p_ap_close,
    .ap_up = p_ap_up,
    .phones = p_phones,
    .serve_start = p_serve_start,
    .serve_stop = p_serve_stop,
    .sta_idle = p_sta_idle,
    .sta_try = p_sta_try,
    .sta_up = p_sta_up,
    .sta_drop = p_sta_drop,
    .save = p_save,
    .sta_keep = p_sta_keep,
    .sta_restore = p_sta_restore,
    .offer_spent = p_offer_spent,
    .offer_spend = p_offer_spend,
};

static void add_net(const char* name, int rssi, ws_sec_t sec, uint8_t channel) {
    if (sim.air_count >= sizeof(sim.air) / sizeof(sim.air[0])) return;
    ws_seen_t* a = &sim.air[sim.air_count++];
    memset(a, 0, sizeof(*a));
    size_t n = strlen(name);
    memcpy(a->ssid, name, n < sizeof(a->ssid) ? n : sizeof(a->ssid));
    a->rssi = (int8_t)rssi;
    a->sec = (uint8_t)sec;
    a->channel = channel;
}

static void say_state(const char* word) {
    ws_view_t v;
    wifi_setup_view(&v);
    printf(
        "%s state=%s result=%s phones=%u ssid=%s failure=%s ip=%s scan=%u nets=%u\n",
        word,
        ws_state_name(v.state),
        ws_result_name(v.result),
        (unsigned)v.phones,
        v.ssid,
        ws_failure_name(v.failure),
        v.ip,
        (unsigned)v.scan,
        (unsigned)v.list.count
    );
}

// One line of input. Every command is answered with one line that begins with "ok" or "error".
static bool command(char* line) {
    char* arg = strchr(line, ' ');
    if (arg != NULL) *arg++ = '\0';
    int n = arg != NULL ? atoi(arg) : 0;
    if (strcmp(line, "begin") == 0) {
        ws_begin_t why = wifi_setup_begin();
        ws_view_t v;
        wifi_setup_view(&v);
        printf("ok begin=%d ssid=%s pass=%s\n", (int)why, v.ap_ssid, v.ap_pass);
    } else if (strcmp(line, "end") == 0) {
        wifi_setup_end();
        say_state("ok");
    } else if (strcmp(line, "state") == 0) {
        say_state("ok");
    } else if (strcmp(line, "skip") == 0) {
        sim.skipped += (uint32_t)n;
        wifi_setup_main_tick();
        say_state("ok");
    } else if (strcmp(line, "phones") == 0) {
        sim.phones = (unsigned)n;
        puts("ok");
    } else if (strcmp(line, "scan") == 0) { // auto | hold | report | lost
        if (arg != NULL && strcmp(arg, "report") == 0) sim.scan_reported = true;
        if (arg != NULL && strcmp(arg, "lost") == 0) sim.scan_lost = true;
        if (arg != NULL && strcmp(arg, "hold") == 0) sim.scan_auto = false;
        if (arg != NULL && strcmp(arg, "auto") == 0) sim.scan_auto = true;
        puts("ok");
    } else if (strcmp(line, "nets") == 0) { // none | more | many
        if (arg != NULL && strcmp(arg, "none") == 0) sim.air_count = 0;
        if (arg != NULL && strcmp(arg, "more") == 0) add_net("Garden", -52, WS_SEC_PSK, 1);
        if (arg != NULL && strcmp(arg, "many") == 0) {
            // A busy place: more than the device reads, and the strongest of all has no password.
            add_net("Free WiFi", -30, WS_SEC_OPEN, 1);
            for (int i = 0; i < 56; i++) {
                char name[16];
                snprintf(name, sizeof(name), "Crowd %d", i);
                add_net(name, -55 - i / 2, WS_SEC_PSK, (uint8_t)(1 + i % 11));
            }
        }
        puts("ok");
    } else if (strcmp(line, "sta") == 0) { // up | fail N | none | refuse
        sim.sta_up = arg != NULL && strcmp(arg, "up") == 0;
        sim.sta_failure =
            arg != NULL && strncmp(arg, "fail ", 5) == 0 ? (uint8_t)atoi(arg + 5) : WS_FAIL_NONE;
        sim.try_ok = !(arg != NULL && strcmp(arg, "refuse") == 0);
        puts("ok");
    } else if (strcmp(line, "ap") == 0) { // down
        sim.ap_up = false;
        puts("ok");
    } else if (strcmp(line, "motor") == 0) {
        sim.dev.motor = (uint8_t)n;
        puts("ok");
    } else if (strcmp(line, "manual") == 0) {
        sim.dev.manual = n != 0;
        puts("ok");
    } else if (strcmp(line, "card") == 0) {
        sim.dev.card = n != 0;
        puts("ok");
    } else if (strcmp(line, "saved") == 0) { // the network the device has: saved NAME
        snprintf(sim.saved, sizeof(sim.saved), "%s", arg != NULL ? arg : "");
        puts("ok");
    } else if (strcmp(line, "bt") == 0) {
        sim.dev.bt_running = n != 0;
        puts("ok");
    } else if (strcmp(line, "opened") == 0) {
        wifi_setup_page_opened();
        puts("ok");
    } else if (strcmp(line, "quit") == 0) {
        puts("ok");
        return false;
    } else {
        puts("error unknown command");
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: sim HTTP_PORT DNS_PORT [--demo] [--strict]\n");
        return 2;
    }
    http_port = (uint16_t)atoi(argv[1]);
    dns_port = (uint16_t)atoi(argv[2]);
    snprintf(host, sizeof(host), "127.0.0.1:%u", (unsigned)http_port);
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) sim.demo = true;
        if (strcmp(argv[i], "--strict") == 0) strict = true;
    }
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);

    sim.dev = (ws_device_t){ .manual = true, .card = true, .free_heap = 80 * 1024 };
    sim.scan_auto = sim.ap_ok = sim.serve_ok = sim.try_ok = true;
    sim.seed = 20261223;
    // An open network that uses the home network's name, heard first and with the strongest
    // signal: it must change nothing below (the list, the channel, what is joined).
    add_net("Home", -30, WS_SEC_OPEN, 1);
    add_net("Home", -48, WS_SEC_PSK, 6);
    add_net("Home", -71, WS_SEC_PSK, 11); // a second access point of the same network
    add_net("Caf\xc3\xa9 \"Q\" & <b>", -63, WS_SEC_PSK, 1);
    add_net("Guests", -70, WS_SEC_OPEN, 11);
    add_net("Old router", -80, WS_SEC_UNSUPPORTED, 3);

    if (sim.demo) {
        ws_begin_t why = wifi_setup_begin();
        ws_view_t v;
        wifi_setup_view(&v);
        printf(
            "demo begin=%d: open http://%s/ (the network \"Home\" takes \"correct horse\")\n",
            (int)why,
            host
        );
    }
    puts("ready");

    char line[256];
    size_t have = 0;
    bool run = true;
    bool seen = false;
    while (run) {
        ws_net_poll(20);
        wifi_setup_main_tick();
        if (sim.demo && !seen) {
            // A phone "joins" when the setup's network is open; in the demo nobody has to scan a
            // code.
            ws_view_t v;
            wifi_setup_view(&v);
            if (v.state == WS_WAIT_PHONE) {
                sim.phones = 1;
                seen = true;
            }
        }
        fd_set in;
        FD_ZERO(&in);
        FD_SET(0, &in);
        struct timeval none = { 0, 0 };
        if (select(1, &in, NULL, NULL, &none) > 0) {
            long n = (long)read(0, line + have, sizeof(line) - 1 - have);
            if (n <= 0) break; // whoever started it has gone
            have += (size_t)n;
            line[have] = '\0';
            char* nl;
            while (run && (nl = strchr(line, '\n')) != NULL) {
                *nl = '\0';
                run = command(line);
                have -= (size_t)(nl + 1 - line);
                memmove(line, nl + 1, have + 1);
            }
            if (have >= sizeof(line) - 1) have = 0;
        }
    }
    wifi_setup_end();
    ws_net_close();
    return 0;
}
