#ifndef __util__update_feed_h
#define __util__update_feed_h

#include "cJSON.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Checks on the online update feed (remote_update_url): {"version", "date", "assets": [{"role":
 * "image", "name", "url"}]}, as tools/make_feed.py writes it. A real feed is about 250 bytes.
 */

// Largest feed or version.txt body read into memory. Anything larger is refused before allocating.
#define UPDATE_FEED_MAX_BYTES 8192

// Deepest nesting of objects and arrays accepted before parsing. A feed has 3 levels; the parser
// recurses once per level on the 8 KB main-task stack and would accept 1000.
#define UPDATE_FEED_MAX_DEPTH 8

/** A response body length that may be read into memory: 1 to UPDATE_FEED_MAX_BYTES. */
bool update_feed_length_ok(long length);

/** Whether `len` bytes of feed text may be handed to the parser (nesting within the limit). */
bool update_feed_text_ok(const char* text, size_t len);

/** Whether an HTTP answer is the file asked for (after redirects) and not an error page. */
bool update_feed_status_ok(int status);

// Longest version text taken from version.txt. A release's has 5 to 20 characters.
#define UPDATE_FEED_VERSION_MAX 100

/**
 * The version in the text of version.txt, in place: without the line break an editor or echo puts
 * at the end, spaces, a byte order mark, and a leading "v". NULL if nothing is left or it is longer
 * than UPDATE_FEED_VERSION_MAX.
 */
const char* update_feed_version(char* text);

/**
 * The URL of the first asset whose role is "image", or NULL if there is none or the feed is not
 * shaped as expected (a member of the wrong type is skipped, never read).
 */
const char* update_feed_image_url(const cJSON* feed);

// Behind the project's address: release candidates and test builds too (Beta Updates).
#define UPDATE_BETA_SUFFIX "/beta"

typedef enum {
    UPDATE_CHANNEL_OFF,    // no address: no online updates
    UPDATE_CHANNEL_STABLE, // the project's address: final releases
    UPDATE_CHANNEL_BETA,   // its "/beta": release candidates and test builds too
    UPDATE_CHANNEL_OWN,    // any other address, set by the user
} update_channel_t;

/** What the update address `url` offers; `project` is the project's own (REMOTE_UPDATE_URL). */
update_channel_t update_feed_channel(const char* url, const char* project);

/** The feed's "version" or "date" string, or "?" if it is missing or not a string. */
const char* update_feed_string(const cJSON* feed, const char* key);

#ifdef __cplusplus
}
#endif

#endif
