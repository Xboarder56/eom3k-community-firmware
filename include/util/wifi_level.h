#ifndef __util__wifi_level_h
#define __util__wifi_level_h

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Which of the four Wi-Fi symbols the status bar shows (WIFI_ICON_* in assets/icons.h, whose
 * numbers these are; main.c checks that). No dependencies, for the native tests.
 */
#define WIFI_LEVEL_DISCONNECTED 0 // a cross
#define WIFI_LEVEL_POOR 1         // a dot
#define WIFI_LEVEL_WEAK 2         // one arc
#define WIFI_LEVEL_STRONG 3       // two arcs

// The limits of firmware 0.6.4, in dBm: at least this much for the arcs.
#define WIFI_LEVEL_WEAK_DBM (-80)
#define WIFI_LEVEL_STRONG_DBM (-60)
// Below a limit by this much before the symbol goes down, so a signal at a limit does not make it
// flicker (each change redraws the screen).
#define WIFI_LEVEL_MARGIN_DB 3

/**
 * @param rssi  wifi_manager_get_rssi(): dBm, or -1 when the link has just gone
 * @param shown the level shown now
 */
int wifi_level(bool connected, int rssi, int shown);

#ifdef __cplusplus
}
#endif

#endif
