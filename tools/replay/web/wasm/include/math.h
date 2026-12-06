#ifndef __replay_web_math_h
#define __replay_web_math_h
// The math the control code uses that WebAssembly has an instruction for. expf, logf and powf
// are in ../../replay_math.c for every build.

static inline float sqrtf(float x) {
    return __builtin_sqrtf(x);
}
static inline float floorf(float x) {
    return __builtin_floorf(x);
}
static inline float ceilf(float x) {
    return __builtin_ceilf(x);
}
static inline float fabsf(float x) {
    return __builtin_fabsf(x);
}
static inline double sqrt(double x) {
    return __builtin_sqrt(x);
}
static inline double floor(double x) {
    return __builtin_floor(x);
}
static inline double ceil(double x) {
    return __builtin_ceil(x);
}
static inline double fabs(double x) {
    return __builtin_fabs(x);
}

#endif
