/*
 * The firmware's orgasm detector, as it is: this file includes src/orgasm_detection.c and adds
 * the two things a replay needs, because a recording does not begin at power-on: the detector's
 * state at the first row, and a way to put it at rest where the recording shows it at rest.
 */
#include "replay.h"

#include "../../src/orgasm_detection.c"

void replay_detection_seed(
    int state, double baseline, unsigned long sustained_start_ms, unsigned long last_near_ms,
    bool last_was_rhythmic, uint16_t pressure, unsigned long now_ms
) {
    det.state = (orgasm_detect_state_t)state;
    det.baseline = (float)baseline;
    det.baseline_initialized = true;
    det.sustained_start_ms = sustained_start_ms;
    det.last_above_threshold_ms = now_ms;
    det.held_start_ms = sustained_start_ms;
    det.last_contraction_ms = now_ms;
    det.last_near_baseline_ms = last_near_ms;
    det.detected_at_ms = now_ms;
    det.last_was_rhythmic = last_was_rhythmic;
    if (state != OD_STATE_IDLE) det.peak_trough = pressure;
}

void replay_detection_rest(double baseline, unsigned long now_ms) {
    _reset_to_idle();
    det.baseline = (float)baseline;
    det.baseline_initialized = true;
    det.last_near_baseline_ms = now_ms;
}

void replay_detection_set_baseline(double baseline) {
    det.baseline = (float)baseline;
}
