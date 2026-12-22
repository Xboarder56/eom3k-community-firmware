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

/**
 * Whether a file read from the card holds a PEM certificate and a PEM private key at all: a
 * missing or empty file, or one of another kind, would start a server no browser can connect to.
 * The contents are not checked further. NULL: no.
 */
bool https_setup_is_certificate(const char* text);
bool https_setup_is_private_key(const char* text);

/**
 * What configSet leaves out so that HTTPS is not set up without its files, which would leave the
 * device without a web page at its next start.
 */
typedef enum {
    HTTPS_SETUP_TAKE,       // everything
    HTTPS_SETUP_DROP_SSL,   // use_ssl, which would turn it on
    HTTPS_SETUP_DROP_PATHS, // the file names, while HTTPS is on and stays on
} https_setup_drop_t;

/** Whether the files must be looked at: HTTPS is on afterwards, and it or a file name changes. */
bool https_setup_must_check(bool was_on, bool on, bool paths_change);
/** files_ok: the files it would use afterwards are on the card and usable. */
https_setup_drop_t
https_setup_check(bool was_on, bool on, bool paths_change, bool files_ok);

#ifdef __cplusplus
}
#endif

#endif
