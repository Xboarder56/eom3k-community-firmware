/*
 * lwIP options on top of ESP-IDF's own: CMakeLists.txt puts this folder before ESP-IDF's in the
 * include path, and #include_next reads ESP-IDF's file. ESP-IDF 6 builds only.
 */
#include_next "lwipopts.h"

/*
 * ESP-IDF sets this to 1: every TCP segment gets a buffer for a full one, 1532 bytes, however little
 * it carries, and holds it until the other side has acknowledged it. The WebSocket sends every frame
 * as a segment of its own (TCP_NODELAY), so a 300-byte frame held 1552 bytes with its bookkeeping,
 * and a client that no longer answered up to 16 of them: 25 KB.
 *
 * 0 is lwIP's own default. On a TCP_NODELAY connection a segment's buffer is as long as what it
 * carries: 412 bytes for 300, 6.6 KB for 16 of them. Without TCP_NODELAY (the page, web_ui.c)
 * segments are still filled up (TCP_OVERSIZE), as before. If a segment does end up in several
 * buffers, ESP-IDF's Wi-Fi glue joins them in one while it sends (wlanif.c, low_level_output).
 */
#undef LWIP_NETIF_TX_SINGLE_PBUF
#define LWIP_NETIF_TX_SINGLE_PBUF 0
