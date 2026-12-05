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

#ifdef __cplusplus
}
#endif

#endif
