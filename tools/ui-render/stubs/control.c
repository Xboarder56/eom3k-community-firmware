/* What the control loop publishes with each sample, and the stop, with the firmware's own types. Apart from device.c, whose
 * stubs use plain types. */
#include "host.h"
#include "orgasm_control.h"
#include "system/stop_report.h"
#include "ui/control_lock.h"
int host_pause_ms = -1;
WEAK void orgasm_control_get_sample_info(orgasm_control_sample_info_t* info) {
    *info = (orgasm_control_sample_info_t){ .ctl = host_pause_ms < 0 ? "running" : "cooldown", .ctl_left_ms = host_pause_ms < 0 ? 0 : host_pause_ms };
}

/* The stop and its hold, by the firmware's own rules (util/stop_latch.c): the motor stays at 0 while it
 * holds, and a plugin that asks for it is refused. */
static stop_latch_t latch = STOP_LATCH_INIT;
int host_stop_cause = -1;
bool host_stop_holds(void) { return latch.latched; }
void host_stop_reset(void) { latch.latched = false; host_stop_cause = -1; }
bool host_plugin_takes(void) {
    if (stop_latch_plugin(&latch) != STOP_PLUGIN_ALLOWED) return false;
    host_mode = 2; host_motor = 200;
    return true;
}
WEAK void orgasm_control_stop_for(orgasm_stop_cause_t cause) {
    stop_latch_engage(&latch); host_stop_cause = cause;
    host_motor = 0; host_mode = 0;
}
WEAK uint32_t orgasm_control_stop_count(void) { return latch.seq; }
WEAK bool orgasm_control_stop_latched(void) { return latch.latched; }
WEAK void orgasm_control_user_input(stop_input_t input, int value) { stop_latch_input(&latch, input, value, control_lock_is_locked()); }
WEAK void stop_report_before_wait(void) { orgasm_control_stop_before_wait(); }
