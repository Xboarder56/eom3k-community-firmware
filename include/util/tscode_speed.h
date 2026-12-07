#ifndef __util_tscode_speed_h
#define __util_tscode_speed_h

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A TS-code speed as a motor speed 0..255. A percentage (0..1) is held to 0..1 and rounded; a
 * plain value is held to 0..255 and its fraction dropped, as before. NaN gives 0. A float out of
 * a uint8_t's range converted as it is would be undefined behaviour: any speed.
 */
uint8_t tscode_speed_byte(float value, bool percentage);

#ifdef __cplusplus
}
#endif

#endif
