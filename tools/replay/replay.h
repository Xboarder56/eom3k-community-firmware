#ifndef __tools_replay_h
#define __tools_replay_h

// What the wrappers (wrap_*.c) add to the firmware sources they include, for host.c.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// ---- wrap_control.c: src/orgasm_control.c ----

enum { REPLAY_CTL_RUNNING, REPLAY_CTL_COOLDOWN, REPLAY_CTL_RESUMING };

/** The control loop's random(), which it uses for the random part of a cooldown only. */
long replay_random(void);

// ---- wrap_waves.c: src/vibration_modes/waveform_controller.c ----

/** Surge's random(): a fixed sequence of its own, the same in every replay. */
long replay_wave_random(void);

/** Make the next orgasm_control_tick() a control step, whatever the time since the last. */
void replay_force_due(void);
/** The time of the previous control step, so that the first replayed step has a length. */
void replay_set_last_step_us(int64_t us);
void replay_set_arousal(double value);
/** Fill the pressure averaging window with one value. */
void replay_fill_average(uint16_t value);
/** The low point pressure rises are measured from. */
unsigned replay_trough(void);
int replay_ctl_state(void);
/** Put the automatic control into COOLDOWN or RUNNING, as it was when the recording began. */
void replay_seed_cooldown(unsigned long start_ms);
void replay_seed_running(void);
/** Drop a pause that has not run out, in manual mode: automatic mode then starts at once. */
void replay_end_cooldown(void);
void replay_set_motor_speed(double speed);
/** The motor's own speed (manual mode: the recording's), through the module that owns the motor. */
void replay_set_motor(unsigned speed);
unsigned long replay_cooldown_start_ms(void);
void replay_set_cooldown_jitter(unsigned long ms);

// ---- wrap_detection.c: src/orgasm_detection.c ----

/** Give the detector the state the recording's first row shows. */
void replay_detection_seed(
    int state, double baseline, unsigned long sustained_start_ms, unsigned long last_near_ms,
    bool last_was_rhythmic, uint16_t pressure, unsigned long now_ms
);
/** Put the detector at rest with this baseline: its whole state, apart from the baseline. */
void replay_detection_rest(double baseline, unsigned long now_ms);
void replay_detection_set_baseline(double baseline);

// ---- wrap_config.c: src/config.c ----

void replay_config_defaults(void);
/** Set one setting from text. NULL, or why not (unknown key, not a number, out of range). */
const char* replay_config_set(const char* key, const char* value);
/** One line per setting: "setting <key> <type> <default> <storage min> <storage max>". */
void replay_config_list(FILE* out);

#endif
