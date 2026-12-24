/*
 * dsp.h - small deterministic float math used by the planner and renderer.
 *
 * No libm: on the Cortex-M4F deployment every byte of expf/cosf would count
 * against the ROM budget, and keeping the implementations here makes the
 * host and target produce bit-identical PCM (both are compiled with
 * -ffp-contract=off so no fused multiply-adds creep in on one side only).
 */
#ifndef DSP_H
#define DSP_H

#include <stdint.h>

/* exp(-x) for x >= 0.  Range-halving plus a degree-5 Taylor polynomial;
 * relative error below 4e-6 for x in [0, 50]. */
float dsp_expneg(float x);
/* cos(theta) for theta in [0, pi]. Taylor series to theta^10 after folding
 * to [0, pi/2]; absolute error below 1e-6. */
float dsp_cos(float theta);
/* 10^(db/20): dB to linear amplitude, db <= 0 only (returns 1 for db >= 0). */
float dsp_db(float db);
float dsp_sqrt(float x);
/* log2(x) for x > 0: exponent from the float bits, mantissa by the atanh
 * series; absolute error below 1e-5. */
float dsp_log2(float x);
/* 2^x for any x (via exp(-|x| ln 2) and a reciprocal). */
float dsp_exp2(float x);

/* xorshift32 (Marsaglia 2003): period 2^32-1, state must be non-zero. */
static inline uint32_t dsp_rng(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

/* The next n bits from bit *at on, high bit of each byte first: how the coded tables are read. */
unsigned take_bits(const uint8_t *bits, unsigned *at, unsigned n);

#endif
