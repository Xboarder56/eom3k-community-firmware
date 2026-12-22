#ifndef __edge_o_matic__accessory_port_h
#define __edge_o_matic__accessory_port_h

#ifdef __cplusplus
extern "C" {
#endif

#include "util/accessory_halt.h"
#include <stdbool.h>
#include <stdint.h>

void accessory_driver_init(void);
/** Halt every wired accessory, before an update. */
accessory_halt_t accessory_driver_halt(void);
/**
 * Call `each` with the name of every wired accessory that answers on the bus. One that was unplugged
 * is left out; it stays registered, so it works again when it is plugged back in.
 */
void accessory_driver_list(void (*each)(const char* name, void* arg), void* arg);

#ifdef __cplusplus
}
#endif

#endif
