#include "util/plugin_version.h"
#include "util/json_scan.h"
#include "util/transfer.h"

void plugin_version_read(
    plugin_parts_read_t read, void* user, size_t size, char* out, size_t out_size
) {
    json_capture_t version = { .key = "version", .out = out, .out_size = out_size };
    json_check_t check;
    char window[128];

    json_check_init(&check, TRANSFER_PLUGIN_MAX_DEPTH, true);
    json_check_capture(&check, &version, 1);

    for (size_t at = 0; at < size && !version.found; at += sizeof(window)) {
        size_t len = size - at < sizeof(window) ? size - at : sizeof(window);
        if (read(user, at, window, len) != len || !json_check_feed(&check, window, len)) break;
    }

    // A read or a text that ends inside the value leaves a part of it.
    if (!version.found && out_size > 0) out[0] = '\0';
}
