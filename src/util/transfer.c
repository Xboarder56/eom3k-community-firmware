#include "util/transfer.h"
#include <string.h>

static bool is_alnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool transfer_valid_log_name(const char* name) {
    if (name == NULL) return false;
    size_t len = strlen(name);
    if (len < 5 || len > TRANSFER_LOG_NAME_MAX || name[0] == '.') return false;

    for (size_t i = 0; i < len; i++) {
        char c = name[i];
        if (!is_alnum(c) && c != '-' && c != '_' && c != '.') return false;
    }

    const char* ext = name + len - 4;
    return ext[0] == '.' && (ext[1] == 'c' || ext[1] == 'C') && (ext[2] == 's' || ext[2] == 'S') &&
           (ext[3] == 'v' || ext[3] == 'V');
}

bool transfer_valid_plugin_name(const char* name) {
    if (name == NULL) return false;
    size_t len = strlen(name);
    if (len < 1 || len > TRANSFER_PLUGIN_NAME_MAX || !is_alnum(name[0])) return false;

    for (size_t i = 0; i < len; i++) {
        char c = name[i];
        if (!is_alnum(c) && c != '-' && c != '_') return false;
    }

    return true;
}

// Half a byte at a time: bit by bit it took most of the time of a piece of a recording.
uint32_t transfer_crc32(uint32_t crc, const uint8_t* data, size_t len) {
    static const uint32_t table[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
        0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
    };
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return ~crc;
}

transfer_err_t transfer_upload_begin(
    transfer_upload_t* upload, uint32_t size, uint32_t max_size, bool has_crc, uint32_t crc
) {
    if (size == 0 || size > max_size) return TRANSFER_ERR_SIZE;

    memset(upload, 0, sizeof(*upload));
    upload->size = size;
    upload->has_crc = has_crc;
    upload->want_crc = crc;
    upload->captures[0] = (json_capture_t){
        .key = "name", .out = upload->name, .out_size = sizeof(upload->name),
    };
    upload->captures[1] = (json_capture_t){
        .key = "version", .out = upload->version, .out_size = sizeof(upload->version),
    };
    upload->captures[2] = (json_capture_t){
        .key = "permissions", .out = upload->permissions, .out_size = sizeof(upload->permissions),
        .array = true,
    };
    upload->captures[3] = (json_capture_t){
        .key = "warning_id", .out = upload->warning_id, .out_size = sizeof(upload->warning_id),
    };
    json_check_init(&upload->json, TRANSFER_PLUGIN_MAX_DEPTH, true);
    json_check_capture(&upload->json, upload->captures, 4);
    return TRANSFER_OK;
}

transfer_err_t
transfer_upload_chunk(transfer_upload_t* upload, uint32_t offset, const uint8_t* data, size_t len) {
    if (offset != upload->received) return TRANSFER_ERR_OFFSET;
    if (len == 0 || len > TRANSFER_CHUNK_MAX || len > upload->size - upload->received) {
        return TRANSFER_ERR_OVERFLOW;
    }
    if (!json_check_feed(&upload->json, (const char*)data, len)) return TRANSFER_ERR_CONTENT;

    upload->crc = transfer_crc32(upload->crc, data, len);
    upload->received += (uint32_t)len;
    return TRANSFER_OK;
}

transfer_err_t transfer_upload_finish(const transfer_upload_t* upload, const char* name) {
    if (upload->received != upload->size) return TRANSFER_ERR_INCOMPLETE;
    if (!json_check_complete(&upload->json)) return TRANSFER_ERR_CONTENT;
    // The loaders take the first member of a name, whatever its letter case; other readers of JSON
    // take the last. A file with two would be one thing to whoever looked at it and another here.
    if (upload->json.repeated) return TRANSFER_ERR_CONTENT;
    if (upload->has_crc && upload->crc != upload->want_crc) return TRANSFER_ERR_CRC;
    if (name == NULL || strcmp(upload->name, name) != 0) return TRANSFER_ERR_NAME;
    return TRANSFER_OK;
}

bool transfer_upload_permissions(const transfer_upload_t* upload, const char** json) {
    *json = upload->permissions;
    return upload->captures[2].found || !upload->captures[2].seen;
}

bool transfer_upload_warning_id(const transfer_upload_t* upload, const char** id) {
    *id = upload->warning_id;
    return upload->captures[3].found || !upload->captures[3].seen;
}
