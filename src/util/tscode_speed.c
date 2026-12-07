#include "util/tscode_speed.h"

uint8_t tscode_speed_byte(float value, bool percentage) {
    // NaN fails every comparison: !(value > 0) catches it with 0 and below.
    if (!(value > 0.0f)) return 0;
    if (percentage) {
        if (value >= 1.0f) return 255;
        return (uint8_t)(value * 255.0f + 0.5f);
    }
    if (value >= 255.0f) return 255;
    return (uint8_t)value;
}
