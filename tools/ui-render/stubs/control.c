/* What the control loop publishes with each sample, with the firmware's own type. Apart from device.c, whose
 * stubs use plain types. */
#include "host.h"
#include "orgasm_control.h"
int host_pause_ms = -1;
WEAK void orgasm_control_get_sample_info(orgasm_control_sample_info_t* info) {
    *info = (orgasm_control_sample_info_t){ .ctl = host_pause_ms < 0 ? "running" : "cooldown", .ctl_left_ms = host_pause_ms < 0 ? 0 : host_pause_ms };
}
