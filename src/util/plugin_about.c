#include "util/plugin_about.h"
#include "util/json_scan.h"

void plugin_about_read(plugin_parts_read_t read, void* user, size_t size, plugin_about_t* about) {
    json_capture_t members[] = {
        { .key = "version", .out = about->version, .out_size = sizeof(about->version) },
        { .key = "warning_id", .out = about->warning_id, .out_size = sizeof(about->warning_id) },
    };
    json_check_t check;
    char window[128];

    json_check_init(&check, TRANSFER_PLUGIN_MAX_DEPTH, true);
    json_check_capture(&check, members, 2);

    for (size_t at = 0; at < size && !(members[0].found && members[1].found); at += sizeof(window)) {
        size_t len = size - at < sizeof(window) ? size - at : sizeof(window);
        if (read(user, at, window, len) != len || !json_check_feed(&check, window, len)) break;
    }

    // A read or a text that ends inside a value leaves a part of it.
    for (int i = 0; i < 2; i++) {
        if (!members[i].found) members[i].out[0] = '\0';
    }
}
