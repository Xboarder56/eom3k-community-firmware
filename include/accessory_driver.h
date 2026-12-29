#ifndef __edge_o_matic__accessory_port_h
#define __edge_o_matic__accessory_port_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/accessory_halt.h"
#include <stdbool.h>
#include <stdint.h>

void accessory_driver_init(void);
/**
 * A wired accessory that can watch the cable (the Mercury 1000's community firmware) is told once a
 * second, while the speed is above 0, to stop if it hears nothing for 5 s. Only for the control step,
 * with the speed it is about to report (EVT_SPEED_CHANGE, if it is a new one): a step that hangs has
 * to fall silent.
 */
void accessory_driver_alive(uint8_t speed, uint32_t now_ms);
/**
 * The 0 that is reported next (EVT_SPEED_CHANGE) is a stop, or a 0 set by hand, in manual mode: an
 * accessory that stopped by itself when the cable was out may take speeds again. Not for the 0 of a
 * session's edge, nor for a plugin's: those start the motor again without the user.
 */
void accessory_driver_release(void);
/** Halt every wired accessory, before an update. */
accessory_halt_t accessory_driver_halt(void);
/**
 * Call `each` with the name of every wired accessory that answers on the bus. One that was unplugged
 * is left out; it stays registered, so it works again when it is plugged back in.
 */
void accessory_driver_list(void (*each)(const char* name, void* arg), void* arg);
/**
 * Call `each` with every registered wired accessory: its name, its address on the bus (bytes, ended by
 * a 0) and whether it answers now. Main task.
 */
void accessory_driver_each(
    void (*each)(const char* name, const uint8_t* address, bool answers, void* arg), void* arg
);

#ifdef __cplusplus
}
#endif

#endif
