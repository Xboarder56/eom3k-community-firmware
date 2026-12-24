#ifndef __system__wifi_setup_h
#define __system__wifi_setup_h

/**
 * WiFi Setup (since 2.1.3; not yet tried on a device): the device opens a network of its own for a
 * few minutes; a phone joins it from a QR code on the screen and gets a page from the device that
 * takes the home network's name and password. See util/wifi_setup_core.h for the rules.
 *
 * The parts, and what has run where:
 *   util/wifi_setup_core.c   the rules                       tests on a computer
 *   util/wifi_setup_http.c   the page's requests             tests on a computer
 *   util/dns_catch.c         the name answers                tests on a computer
 *   util/qr_small.c          the QR codes                    tests on a computer
 *   system/wifi_setup.c      this file's functions: the two tasks' meeting point
 *                                                            tests on a computer
 *   system/wifi_setup_net.c  the sockets                     runs on a computer (tools/wifi-setup)
 *   system/wifi_setup_hw.c   the ESP-IDF calls               compiled only
 *   menus/wifi_setup_menu.c  the device's screens            drawn on a computer (tools/ui-render)
 */

#include "util/wifi_setup_core.h"
#include "util/wifi_setup_http.h"
#include <stdbool.h>

// The device's side of the rules: system/wifi_setup_hw.c on the device.
extern const ws_port_t WIFI_SETUP_PORT;

// Main task.
// Would it begin now? WS_BEGUN, or why not. Changes nothing: asked before Bluetooth's accessories
// are disconnected for it.
ws_begin_t wifi_setup_may_begin(void);
ws_begin_t wifi_setup_begin(void);
void wifi_setup_end(void); // BACK or DONE, or the setup's page on the device closed
void wifi_setup_main_tick(void);
bool wifi_setup_active(void);

// Any task: a copy of what there is to show.
void wifi_setup_view(ws_view_t* out);

// Any task: what was asked for. Carried out by the next tick. Today the setup's web server task
// posts what the page asked; another way in (a command over Phone Link) would post the same.
void wifi_setup_post(const ws_ask_t* ask);

// The usual web server's task: the control page was fetched, so the last screen can go.
void wifi_setup_page_opened(void);

// The offer at the first start, for a device that never had a network (ws_offer). `card`: an SD
// card is in; `settings`: its settings file was read, or the card had none and got a new one.
// Main task, once at a start, after the settings are loaded.
bool wifi_setup_offer_due(bool card, bool settings);
void wifi_setup_offer_answered(void);

#endif
