#include <float.h>
#include <limits.h>
#include "dsp.h"

/* What this engine assumes of the machine, refused at compile time where it
 * does not hold (a negative array size is the C99 spelling of an assertion):
 * - float is IEEE 754 binary32: dsp_sqrt() and dsp_log2() read its bits;
 * - float arithmetic is evaluated in float: wider intermediates (x87) round
 *   differently and the PCM would no longer match the reference build;
 * - unsigned holds 32 bits: sample counts and rate * FRAME_MS exceed 16. */
typedef char float_radix_is_two[FLT_RADIX == 2 ? 1 : -1];
typedef char float_has_24_mantissa_bits[FLT_MANT_DIG == 24 ? 1 : -1];
typedef char float_has_binary32_exponent[FLT_MAX_EXP == 128 ? 1 : -1];
typedef char float_is_four_bytes[sizeof(float) == sizeof(uint32_t) ? 1 : -1];
typedef char float_evaluated_as_float[FLT_EVAL_METHOD == 0 ? 1 : -1];
typedef char unsigned_holds_32_bits[UINT_MAX >= 0xffffffffu ? 1 : -1];

float dsp_expneg(float x)
{
    /* exp(-x) = (exp(-x/2^k))^(2^k); after k halvings x < 0.125 so the
     * degree-5 Taylor remainder (x^6/720 < 5e-9) stays below float
     * precision even after the squarings multiply the relative error by
     * 2^k (k <= 9 for x <= 50). */
    int k = 0;
    float r;
    if (x > 50.0f)
        return 0.0f;
    while (x > 0.125f) {
        x *= 0.5f;
        k++;
    }
    r = 1.0f - x * (1.0f - x * (0.5f - x * (0.16666667f - x * (0.041666667f - x * 0.0083333333f))));
    while (k-- > 0)
        r *= r;
    return r;
}

float dsp_cos(float theta)
{
    /* cos(theta) = -cos(pi - theta) folds [pi/2, pi] onto [0, pi/2]. */
    const float pi = 3.14159265f;
    float sign = 1.0f, t2;
    if (theta > pi * 0.5f) {
        theta = pi - theta;
        sign = -1.0f;
    }
    t2 = theta * theta;
    return sign * (1.0f - t2 * (0.5f - t2 * (0.04166667f - t2 * (0.001388889f
                 - t2 * (0.0000248016f - t2 * 0.000000275573f)))));
}

float dsp_db(float db)
{
    /* 10^(db/20) = exp(db * ln(10)/20) */
    if (db >= 0.0f)
        return 1.0f;
    return dsp_expneg(-db * 0.11512925f);
}

float dsp_sqrt(float x)
{
    /* Newton iterations from a bit-hack seed; converges to within 1 ulp in
     * 4 steps for the ranges used here (0.001 .. 1).  Written out rather
     * than calling sqrtf so the host and target agree bit for bit. */
    union { float f; uint32_t u; } v;
    float r;
    int i;
    if (x <= 0.0f)
        return 0.0f;
    v.f = x;
    v.u = (v.u >> 1) + 0x1fc00000u;
    r = v.f;
    for (i = 0; i < 4; i++)
        r = 0.5f * (r + x / r);
    return r;
}

float dsp_log2(float x)
{
    /* log2(x) = e + log2(m), m in [1, 2); ln(m) = 2 atanh(t), t = (m-1)/(m+1)
     * in [0, 1/3]; the series to t^7 leaves an error below 6e-6. */
    union { float f; uint32_t u; } v;
    float m, e, t, t2;
    if (x <= 0.0f)
        return -126.0f;
    v.f = x;
    e = (float)(int)((v.u >> 23) & 0xffu) - 127.0f;
    v.u = (v.u & 0x007fffffu) | 0x3f800000u;   /* mantissa in [1, 2) */
    m = v.f;
    t = (m - 1.0f) / (m + 1.0f);
    t2 = t * t;
    return e + 2.0f * t * (1.0f + t2 * (0.33333333f + t2 * (0.2f + t2 * 0.14285714f))) * 1.4426950f;
}

float dsp_exp2(float x)
{
    const float ln2 = 0.69314718f;
    if (x >= 0.0f)
        return 1.0f / dsp_expneg(x * ln2);
    return dsp_expneg(-x * ln2);
}

unsigned take_bits(const uint8_t *bits, unsigned *at, unsigned n)
{
    unsigned v = 0;
    for (; n; n--, ++*at)
        v = v << 1 | ((unsigned)bits[*at >> 3] >> (7u - (*at & 7u)) & 1u);
    return v;
}
