/*
 * expf, logf and powf for the replay: see replay_math.h for why it has its own.
 *
 * Each works in double precision with a plain series, which is far more exact than a float can
 * hold, so the float result is the correctly rounded one except for about one argument in a
 * million. Only +, -, *, / and floor are used: those give the same bits on every processor.
 * (The files are compiled with -ffp-contract=off, so no multiply-and-add is fused.)
 */
#include "replay_math.h"
#include <stdint.h>

#undef expf
#undef logf
#undef powf

#define LN2_HI 6.93147180369123816490e-01 // ln 2, its upper bits
#define LN2_LO 1.90821492927058770002e-10 // ... and what is left
#define INV_LN2 1.44269504088896338700e+00

// e^x for x where the result is a normal double.
static double exp_d(double x) {
    double k = __builtin_floor(x * INV_LN2 + 0.5);
    double r = (x - k * LN2_HI) - k * LN2_LO; // |r| <= ln 2 / 2
    // e^r = 1 + r + r^2/2! + ... + r^13/13!; the next term is under 5e-18.
    double sum = 1.0;
    for (int n = 13; n >= 1; n--) sum = 1.0 + sum * r / (double)n;
    union {
        uint64_t bits;
        double value;
    } scale = { .bits = (uint64_t)((int64_t)k + 1023) << 52 }; // 2^k
    return sum * scale.value;
}

// ln x for a finite x > 0 that is a normal double (every float above 0 is).
static double log_d(double x) {
    union {
        double value;
        uint64_t bits;
    } u = { .value = x };
    int e = (int)((u.bits >> 52) & 0x7ff) - 1023;
    u.bits = (u.bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL; // the mantissa, in [1, 2)
    double m = u.value;
    if (m > 1.4142135623730951) {
        m *= 0.5;
        e++;
    }
    // ln m = 2 (f + f^3/3 + f^5/5 + ...), f = (m - 1) / (m + 1), |f| < 0.172.
    double f = (m - 1.0) / (m + 1.0);
    double f2 = f * f;
    double sum = 0.0;
    for (int n = 12; n >= 0; n--) sum = sum * f2 + 1.0 / (double)(2 * n + 1);
    return (double)e * LN2_HI + (2.0 * f * sum + (double)e * LN2_LO);
}

// e^t as a float, for any t: beyond these bounds a float is infinite or zero.
static float exp_to_float(double t) {
    if (t > 88.8) return __builtin_inff();
    if (t < -104.0) return 0.0f;
    return (float)exp_d(t);
}

float replay_expf(float x) {
    if (x != x) return x;
    return exp_to_float((double)x);
}

float replay_logf(float x) {
    if (x != x) return x;
    if (x < 0.0f) return __builtin_nanf("");
    if (x == 0.0f) return -__builtin_inff();
    if (x == __builtin_inff()) return x;
    return (float)log_d((double)x);
}

float replay_powf(float x, float y) {
    if (y == 0.0f || x == 1.0f) return 1.0f;
    if (x != x || y != y) return __builtin_nanf("");
    float sign = 1.0f;
    if (x < 0.0f) {
        // A negative base has a real power only for a whole exponent.
        if (y != __builtin_floorf(y)) return __builtin_nanf("");
        float half = y * 0.5f;
        if (half != __builtin_floorf(half)) sign = -1.0f;
        x = -x;
    }
    float inf = __builtin_inff();
    if (x == 0.0f) return y > 0.0f ? 0.0f : inf;
    if (y == inf || y == -inf) {
        if (x == 1.0f) return 1.0f;
        return (x > 1.0f) == (y > 0.0f) ? inf : 0.0f;
    }
    if (x == inf) return y > 0.0f ? sign * inf : 0.0f;
    return sign * exp_to_float((double)y * log_d((double)x));
}
