/*
 * The waveform vibration modes (Tide, Staircase, Heartbeat, Surge), as they are, with the replay's
 * own random draw for Surge's times instead of the chip's: the same on every computer and in
 * a browser.
 */
#include "replay.h"
#include <stdlib.h>

#include "esp_random.h"
#define esp_random replay_wave_random
#include "../../src/vibration_modes/waveform_controller.c"
#undef esp_random
