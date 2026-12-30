#ifndef __util__ble_name_match_h
#define __util__ble_name_match_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

/**
 * Whether a Bluetooth device's name is one a driver plugin asks for: `names` is the plugin's ble_name, one
 * exact name or several with '|' between them ("Nova|Nova 2|Wand"), `prefix` its ble_name_prefix, the start
 * of a name. One of the two is enough; NULL for one that the plugin does not have.
 *
 * Upper and lower case differ, and spaces count, also beside a '|'. An empty part matches nothing, and nor
 * does an empty prefix, which would take every device nearby. The prefix is a single one: a '|' in it is a character like any other. Plain data and no allocation, for the
 * native tests (test_ble_name_match.c); the one place that decides which toys are listed and claimed
 * (drivers/plugin_driver.c).
 */
bool ble_name_match(const char* name, const char* names, const char* prefix);

#ifdef __cplusplus
}
#endif

#endif
