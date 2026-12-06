#include "util/oled_level.h"

size_t oled_level_commands(oled_level_t level, uint8_t out[OLED_LEVEL_CMD_BYTES]) {
    bool dim = level == OLED_LEVEL_DIM;
    out[0] = 0x81; // contrast
    out[1] = dim ? OLED_DIM_CONTRAST : OLED_LIT_CONTRAST;
    out[2] = 0xD9; // pre-charge period
    out[3] = dim ? OLED_DIM_PRECHARGE : OLED_LIT_PRECHARGE;
    out[4] = 0xDB; // VCOMH deselect level
    out[5] = dim ? OLED_DIM_VCOMH : OLED_LIT_VCOMH;
    return OLED_LEVEL_CMD_BYTES;
}
