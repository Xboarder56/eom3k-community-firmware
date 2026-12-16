#include "util/update_feed.h"
#include "util/json_scan.h"
#include <string.h>

bool update_feed_length_ok(long length) {
    return length > 0 && length <= UPDATE_FEED_MAX_BYTES;
}

bool update_feed_text_ok(const char* text, size_t len) {
    return text != NULL && len <= UPDATE_FEED_MAX_BYTES &&
           json_scan_depth(text, len) <= UPDATE_FEED_MAX_DEPTH;
}

const char* update_feed_image_url(const cJSON* feed) {
    if (!cJSON_IsObject(feed)) return NULL;

    const cJSON* assets = cJSON_GetObjectItemCaseSensitive(feed, "assets");
    if (!cJSON_IsArray(assets)) return NULL;

    const cJSON* asset = NULL;
    cJSON_ArrayForEach(asset, assets) {
        if (!cJSON_IsObject(asset)) continue;
        const cJSON* role = cJSON_GetObjectItemCaseSensitive(asset, "role");
        const cJSON* url = cJSON_GetObjectItemCaseSensitive(asset, "url");
        if (!cJSON_IsString(role) || !cJSON_IsString(url) || role->valuestring == NULL ||
            url->valuestring == NULL) {
            continue;
        }
        if (strcmp(role->valuestring, "image") == 0 && url->valuestring[0] != '\0') {
            return url->valuestring;
        }
    }
    return NULL;
}

const char* update_feed_string(const cJSON* feed, const char* key) {
    const cJSON* item = cJSON_IsObject(feed) ? cJSON_GetObjectItemCaseSensitive(feed, key) : NULL;
    return cJSON_IsString(item) && item->valuestring != NULL ? item->valuestring : "?";
}
