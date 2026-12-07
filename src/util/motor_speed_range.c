#include "util/motor_speed_range.h"

bool motor_speed_range_fix(uint8_t* min_speed, uint8_t max_speed) {
    if (*min_speed <= max_speed) return false;
    *min_speed = max_speed;
    return true;
}
