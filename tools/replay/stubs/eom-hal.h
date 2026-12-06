#ifndef __replay_stub_eom_hal_h
#define __replay_stub_eom_hal_h

// Replay stand-in for the hardware layer: the four calls the control code makes, and nothing of
// the hardware layer itself. host.c answers them from the recording.
#include <stdint.h>

uint16_t eom_hal_get_pressure_reading(void);
void eom_hal_set_motor_speed(uint8_t speed);
uint8_t eom_hal_get_motor_speed(void);
void eom_hal_set_encoder_rgb(uint8_t r, uint8_t g, uint8_t b);

#endif
