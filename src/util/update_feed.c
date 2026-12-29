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

bool update_feed_status_ok(int status) {
    return status == 200;
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

const char* update_feed_version(char* text) {
    if (text == NULL) return NULL;
    if (strncmp(text, "\xEF\xBB\xBF", 3) == 0) text += 3;
    while (is_space(*text)) text++;
    size_t len = strlen(text);
    while (len > 0 && is_space(text[len - 1])) len--;
    text[len] = '\0';
    if (*text == 'v') {
        text++;
        len--;
    }
    return len > 0 && len <= UPDATE_FEED_VERSION_MAX ? text : NULL;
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

update_channel_t update_feed_channel(const char* url, const char* project) {
    if (url == NULL || url[0] == '\0') return UPDATE_CHANNEL_OFF;
    size_t len = strlen(project);
    if (strncmp(url, project, len) != 0) return UPDATE_CHANNEL_OWN;
    const char* rest = url + len;
    if (strcmp(rest, "") == 0 || strcmp(rest, "/") == 0) return UPDATE_CHANNEL_STABLE;
    if (strcmp(rest, UPDATE_BETA_SUFFIX) == 0 || strcmp(rest, UPDATE_BETA_SUFFIX "/") == 0) return UPDATE_CHANNEL_BETA;
    return UPDATE_CHANNEL_OWN;
}

const char* update_feed_string(const cJSON* feed, const char* key) {
    const cJSON* item = cJSON_IsObject(feed) ? cJSON_GetObjectItemCaseSensitive(feed, key) : NULL;
    return cJSON_IsString(item) && item->valuestring != NULL ? item->valuestring : "?";
}
