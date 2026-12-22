#ifndef __util__arousal_limit_h
#define __util__arousal_limit_h

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The limit that edging decisions use: the saved Arousal Limit (sensitivity_threshold) plus the
 * session offset a plugin sets with set_arousal_threshold_offset(), and how far down that offset
 * may bring it. Plain arithmetic, so the native tests can run it (test_arousal_limit.c).
 */

// The lowest limit there has ever been, whatever the settings.
#define AROUSAL_LIMIT_MIN 10

// Range of arousal_limit_floor_percent; 0 is off.
#define AROUSAL_LIMIT_FLOOR_PERCENT_MAX 100

// Pressure calibration scale (cal_enabled), in thousandths: today's clench / the reference clench.
#define AROUSAL_SCALE_ONE 1000
#define AROUSAL_SCALE_MIN 500
#define AROUSAL_SCALE_MAX 2000
// The largest scaled value: arousal and the limit in recordings are 16-bit.
#define AROUSAL_SCALED_MAX 65535

/**
 * The lowest value the limit in use can take: `floor_percent` percent of the saved limit, and
 * never less than AROUSAL_LIMIT_MIN. With floor_percent 0 (or less) it is AROUSAL_LIMIT_MIN, as
 * it was before the setting existed. Values above 100 count as 100.
 */
int arousal_limit_floor(int limit, int floor_percent);

/**
 * The limit in use: limit + offset, but not below arousal_limit_floor(). The floor only holds an
 * offset back from lowering the limit; an offset that raises it is not limited here.
 */
int arousal_limit_effective(int limit, int offset, int floor_percent);

/**
 * The limit the orgasm detector's arousal gates (od_arousal_gate_percent) are a percentage of:
 * arousal_limit_effective() with an offset that raises the limit left out. A plugin that raises
 * the limit (to let arousal go higher, as in a release phase) does not raise the gates with it;
 * an offset that lowers the limit lowers them as before, held at the same floor. With an offset
 * of 0 or less it is arousal_limit_effective().
 */
int arousal_limit_gate_base(int limit, int offset, int floor_percent);

/**
 * The calibration scale in thousandths: clench * 1000 / ref_clench, rounded, held to
 * AROUSAL_SCALE_MIN..AROUSAL_SCALE_MAX. AROUSAL_SCALE_ONE (no scaling) when either is 0 or less:
 * nothing calibrated yet, or no reference.
 */
int arousal_scale_permille(int clench, int ref_clench);

/**
 * `value` scaled by `permille` thousandths, rounded. Exactly `value` at AROUSAL_SCALE_ONE.
 * Otherwise at least 1 for a value of 1 or more (a gate or limit never scales to 0), at most
 * AROUSAL_SCALED_MAX, and 0 for a value of 0 or less.
 */
int arousal_scale_apply(int value, int permille);

/**
 * The saved value that makes the scaled value `in_force`: the way back from
 * arousal_scale_apply(), for a plugin that sets the limit in the counts it reads
 * (get_arousal_threshold). Exactly `in_force` at AROUSAL_SCALE_ONE, and for 0 or less (the caller
 * holds it to its own lowest value). `current` is the saved value now: if it already scales to
 * `in_force` it is returned, so that writing back what was read changes nothing at any scale.
 * Otherwise in_force * 1000 / permille, rounded, at most INT_MAX.
 */
int arousal_scale_saved_for(int in_force, int permille, int current);

#ifdef __cplusplus
}
#endif

#endif
