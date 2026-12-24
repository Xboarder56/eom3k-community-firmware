#ifndef __system__wifi_setup_net_h
#define __system__wifi_setup_net_h

/**
 * WiFi Setup: the sockets of the device's own network. One listener for the page
 * (TCP) and one for names (UDP), served from one loop. Plain sockets, the same calls on the device
 * (lwIP) and on a computer, where tools/wifi-setup/sim.c runs this file as it is.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t address[4];    // the device's address in its own network; both sockets listen there
    uint16_t http_port;    // 80 on the device
    uint16_t dns_port;     // 53 on the device
    const char* host;      // the address as a browser writes it, with the port if it is not 80
    bool own_network_only; // refuse what did not come over the device's own network
    const uint8_t* page;   // the page as it is sent (gzip)
    size_t page_len;
    uint32_t (*now_ms)(void);
} ws_net_config_t;

// Open both sockets. False: nothing is open.
bool ws_net_open(const ws_net_config_t* config);
// One pass: wait up to `wait_ms` for something to do, and do it.
void ws_net_poll(int wait_ms);
void ws_net_close(void);

#endif
