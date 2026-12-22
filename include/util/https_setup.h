#ifndef __util__https_setup_h
#define __util__https_setup_h

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The HTTPS server's choices (system/http_server.c), without dependencies for the native tests.
 */

/**
 * The port for HTTPS. websocket_port as set, except that 80, the setting's default and the plain
 * HTTP port, stands for 443: that is where HTTPS always listened, and https://<name>/ finds it.
 */
uint16_t https_setup_port(int websocket_port);

/** The port for plain HTTP when HTTPS cannot start: as set, but 80 for 443 (https://'s own). */
uint16_t https_setup_fallback_port(int websocket_port);

/**
 * Whether a file read from the card holds a PEM certificate and a PEM private key at all: a
 * missing or empty file, or one of another kind, would start a server no browser can connect to.
 * The contents are not checked further. NULL: no.
 */
bool https_setup_is_certificate(const char* text);
bool https_setup_is_private_key(const char* text);

#ifdef __cplusplus
}
#endif

#endif
