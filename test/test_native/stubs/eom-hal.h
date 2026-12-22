#ifndef __native_stub_eom_hal_h
#define __native_stub_eom_hal_h

// Native-test stand-in for the HAL (the real header needs the display library): see README.md in
// this directory. test_motor_output.c has the function.
#include <stdint.h>
void eom_hal_set_motor_speed(uint8_t speed);

#endif
