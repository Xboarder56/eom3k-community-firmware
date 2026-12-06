#ifndef __tools_replay_math_h
#define __tools_replay_math_h

/*
 * The math functions the control code calls that a processor has no instruction for: expf, logf,
 * powf, cosf (the Pattern vibration mode's wave) and fmodf. Every build of the replay (the command line tool on any computer, and the
 * WebAssembly build for the web page) uses the copies in replay_math.c instead of the C library's,
 * so that the same recording gives the same rows everywhere. C libraries differ in the last bit
 * of these functions; over the tens of thousands of control steps of a recording that can move
 * a number by one.
 *
 * This header is put in front of every file compiled (the compiler's -include option). The
 * firmware sources are not changed: their calls to expf() and so on are renamed here.
 *
 * sqrtf, floorf and fabsf need no copy: every processor computes them exactly. If the control
 * code starts to call another function of this kind (sinf, log2f, ...), the web page's build
 * stops at the link step with its name: add it here, for both builds.
 */
#include <math.h>

float replay_expf(float x);
float replay_logf(float x);
float replay_powf(float x, float y);
float replay_cosf(float x);
float replay_fmodf(float x, float y);

#undef expf
#undef logf
#undef powf
#undef cosf
#undef fmodf
#define expf replay_expf
#define logf replay_logf
#define powf replay_powf
#define cosf replay_cosf
#define fmodf replay_fmodf

#endif
