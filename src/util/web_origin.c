#include "util/web_origin.h"
#include <string.h>
#include <strings.h>

static bool _is(const char* host, size_t len, const char* name) {
    return strlen(name) == len && strncasecmp(host, name, len) == 0;
}

static bool _single_label(const char* name) {
    if (name == NULL || name[0] == '\0') return false;
    for (const char* c = name; *c != '\0'; c++) {
        bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
                  *c == '-' || *c == '_';
        if (!ok) return false;
    }
    return true;
}

/** <name>.local */
static bool _is_local(const char* host, size_t len, const char* name) {
    static const char suffix[] = ".local";
    size_t n = sizeof(suffix) - 1;
    return len > n && strncasecmp(host + len - n, suffix, n) == 0 && _is(host, len - n, name);
}

web_origin_t web_origin_check(const char* origin, const web_origin_self_t* self) {
    if (origin == NULL) return WEB_ORIGIN_NONE;

    const char* scheme = self->https ? "https://" : "http://";
    size_t scheme_len = strlen(scheme);
    if (strncasecmp(origin, scheme, scheme_len) != 0) return WEB_ORIGIN_FOREIGN;

    // What follows the host is the port or nothing: a path, a user name or a space is no origin.
    const char* host = origin + scheme_len;
    size_t len = strcspn(host, ":");
    uint32_t port = self->https ? 443 : 80;
    if (host[len] == ':') {
        const char* digits = host + len + 1;
        size_t n = strlen(digits);
        if (n == 0 || n > 5 || strspn(digits, "0123456789") != n) return WEB_ORIGIN_FOREIGN;
        port = 0;
        for (size_t i = 0; i < n; i++) port = port * 10 + (uint32_t)(digits[i] - '0');
    }
    if (port != self->port) return WEB_ORIGIN_FOREIGN;

    if (len > 0 && host[len - 1] == '.') len--;
    if (len == 0) return WEB_ORIGIN_FOREIGN;
    if (self->ip != NULL && _is(host, len, self->ip)) return WEB_ORIGIN_OWN;
    if (_single_label(self->mdns_name) && _is_local(host, len, self->mdns_name)) return WEB_ORIGIN_OWN;
    return WEB_ORIGIN_FOREIGN;
}

bool web_origin_may_update(const char* origin, const char* peer, const web_origin_self_t* self) {
    // Not known who it is, or the device: by its own address or the loopback one.
    if (peer == NULL || peer[0] == '\0' || strncmp(peer, "127.", 4) == 0) return false;
    if (self->ip != NULL && strcmp(peer, self->ip) == 0) return false;
    return web_origin_check(origin, self) != WEB_ORIGIN_FOREIGN;
}
