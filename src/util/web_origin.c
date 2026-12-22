#include "util/web_origin.h"
#include <stddef.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char* host; // "eom3k.local", "[fe80::1]"
    size_t len;       // without a dot at the end
    uint32_t port;
} site_t;

static bool _name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_' || c == '.';
}

static bool _ipv6_char(char c) {
    return (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || (c >= '0' && c <= '9') || c == ':' ||
           c == '.';
}

/** Takes "host" or "host:port" apart. false for anything else: a path, a user name, a space, a list. */
static bool _site(const char* text, size_t size, uint32_t default_port, site_t* out) {
    size_t len = 0;
    if (size > 0 && text[0] == '[') {
        for (len = 1; len < size && _ipv6_char(text[len]); len++) {}
        if (len < 3 || len == size || text[len] != ']') return false;
        len++;
    } else {
        while (len < size && _name_char(text[len])) len++;
    }
    out->host = text;
    out->port = default_port;
    if (len < size) {
        size_t digits = size - len - 1;
        if (text[len] != ':' || digits == 0 || digits > 5) return false;
        out->port = 0;
        for (size_t i = len + 1; i < size; i++) {
            if (text[i] < '0' || text[i] > '9') return false;
            out->port = out->port * 10 + (uint32_t)(text[i] - '0');
        }
        if (out->port == 0 || out->port > 65535) return false;
    }
    if (len > 0 && text[len - 1] == '.') len--;
    out->len = len;
    return len > 0 && text[len - 1] != '.';
}

static bool _is_host(const site_t* site, const char* name, size_t len) {
    return site->len == len && strncasecmp(site->host, name, len) == 0;
}

/** `header` names the site: as it stands, or its first entry if it is a list. */
static bool _is_named(const site_t* site, const char* header, uint32_t default_port) {
    if (header == NULL) return false;
    size_t len = strcspn(header, ",");
    while (len > 0 && (*header == ' ' || *header == '\t')) header++, len--;
    while (len > 0 && (header[len - 1] == ' ' || header[len - 1] == '\t')) len--;
    site_t named;
    return _site(header, len, default_port, &named) && named.port == site->port &&
           _is_host(site, named.host, named.len);
}

/** <name>.local, of a name that is a single label. */
static bool _is_local(const site_t* site, const char* name) {
    static const char suffix[] = ".local";
    size_t n = sizeof(suffix) - 1;
    if (name == NULL || name[0] == '\0' || strchr(name, '.') != NULL || site->len <= n) return false;
    size_t len = site->len - n;
    return strncasecmp(site->host + len, suffix, n) == 0 && strlen(name) == len &&
           strncasecmp(site->host, name, len) == 0;
}

web_origin_t web_origin_check(const char* origin, const web_origin_self_t* self) {
    if (origin == NULL) return WEB_ORIGIN_NONE;

    bool https = strncasecmp(origin, "https://", 8) == 0;
    if (!https && strncasecmp(origin, "http://", 7) != 0) return WEB_ORIGIN_FOREIGN;
    const char* rest = origin + (https ? 8 : 7);
    uint32_t default_port = https ? 443 : 80;
    site_t site;
    if (!_site(rest, strlen(rest), default_port, &site)) return WEB_ORIGIN_FOREIGN;

    // Host is one name, never a list.
    if (self->host != NULL && strchr(self->host, ',') == NULL &&
        _is_named(&site, self->host, default_port)) {
        return WEB_ORIGIN_OWN;
    }
    if (_is_named(&site, self->forwarded_host, default_port)) return WEB_ORIGIN_OWN;

    if (https == self->https && site.port == self->port) {
        if (self->ip != NULL && self->ip[0] != '\0' && _is_host(&site, self->ip, strlen(self->ip))) {
            return WEB_ORIGIN_OWN;
        }
        if (_is_local(&site, self->mdns_name)) return WEB_ORIGIN_OWN;
    }
    return WEB_ORIGIN_FOREIGN;
}

bool web_origin_may_update(const char* origin, const char* peer, const web_origin_self_t* self) {
    // Not known who it is, or the device: by its own address or the loopback one.
    if (peer == NULL || peer[0] == '\0' || strncmp(peer, "127.", 4) == 0) return false;
    if (self->ip != NULL && strcmp(peer, self->ip) == 0) return false;
    return web_origin_check(origin, self) != WEB_ORIGIN_FOREIGN;
}
