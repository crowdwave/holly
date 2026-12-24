/*
 * synth.c - source-filter renderer.
 *
 * Topology (after Klatt 1980 fig. 3, cascade branch only, plus one
 * parallel frication resonator):
 *
 *   glottal pulse --> tilt LPF --+--> RNP -> RNZ -> R6 -> R5 -> R4 -> R3 -> R2 -> R1 --+
 *   aspiration noise ------------+                                               +--> DC block -> clip
 *   frication noise --> [HPF] --> RF ---------------------------------------------+
 *
 * Voice source: the KLGLOTT88 polynomial flow (Klatt & Klatt 1990 eq. 1),
 * u(x) = x^2 (1 - x) on the open phase, differentiated analytically so the
 * excitation is the flow derivative with its closing discontinuity, which
 * carries the radiation characteristic.  A short linear return phase after
 * closure (an approximation of the LF model's "ta") softens the closure
 * and reduces aliasing.  The pulse is evaluated from a fractional phase
 * accumulator, so a pitch period never starts on an integer sample
 * boundary.
 */
#include "synth.h"
#include "dsp.h"

/* ---- voice identity constants (one speaker) ------------------------- */
#define VOICE_B4       250.0f   /* F4 comes from the frame (per vowel) */
#define VOICE_F5      4000.0f   /* fifth formant tuned up from Klatt's 3750 for this voice */
#define VOICE_B5       250.0f
#define VOICE_F6      4900.0f   /* sixth formant: keeps the 4-8 kHz region alive; a
                                   5-resonator cascade would fall 60 dB/oct above F5 */
#define VOICE_B6       600.0f
#define VOICE_FNP      270.0f   /* nasal pole; the zero sits here when not nasal */
#define VOICE_BNP      100.0f
#define VOICE_BNZ      100.0f
#define VOICE_OQ         0.62f  /* open quotient of the glottal cycle */
/* VOICE_RQ, VOICE_BREATH_DB and VOICE_BW_SCALE were set by a search against
 * one American speaker, before the engine was British.  A search against the British recordings
 * moved them only by amounts within its own noise and
 * was not adopted, so these stand. */
#define VOICE_RQ         0.10f  /* return phase after closure, fraction of cycle */
#define VOICE_FLUTTER    0.012f /* peak F0 flutter, fraction (Klatt 1990 FL ~ 15) */
#define VOICE_BREATH_DB -20.0f  /* aspiration added during voicing, re AV */
#define VOICE_BW_SCALE   1.25f  /* bandwidth scale on B1-B3 */
#define VOICE_GAIN       0.40f  /* pulse->cascade scaling so a stressed vowel peaks near -4 dBFS before the output shelf */
#define NOISE_GAIN       0.70f  /* frication/aspiration scaling relative to voicing */
#define DC_BLOCK_COEF    0.995f /* ~13 Hz corner at 16 kHz */
/* Output low shelf.  Against the long-term spectrum of the recordings the
 * voice was fitted to, the unequalised engine is 5 to 7 dB strong below
 * 350 Hz.  Taking this fraction of the signal below the
 * corner away lowers the mismatch over the bands up to 4 kHz from 3.0 to
 * 2.4 dB RMS; a 3 dB dip around 1 kHz remains, which a shelf cannot fill. */
#define SHELF_HZ         600.0f
#define VOICE_SHELF_CUT  0.45f  /* 1 - 0.45 = -5.2 dB below the corner */
#define ASP_LPF_HZ      3000.0f /* aspiration noise rolls off above this (Klatt 1980: -6 dB/oct above ~3 kHz) */
#define FRIC_MOD_FLOOR     0.3f /* voiced frication keeps 30 % of its level in the closed phase */

#ifdef HOLLY_EMBEDDED
#define P_OQ(s)     VOICE_OQ
#define P_RQ(s)     VOICE_RQ
#define P_TILT(s)   1.0f
#define P_BREATH(s) VOICE_BREATH_DB
#define P_BW(s)     VOICE_BW_SCALE
#define P_SHELF(s)  VOICE_SHELF_CUT
#else
#define P_OQ(s)     ((s)->v_oq)
#define P_RQ(s)     ((s)->v_rq)
#define P_TILT(s)   ((s)->v_tilt)
#define P_BREATH(s) ((s)->v_breath_db)
#define P_BW(s)     ((s)->v_bw_scale)
#define P_SHELF(s)  ((s)->v_shelf)
#endif

/* Klatt 1980 eq. (1): y[n] = A x[n] + B y[n-1] + C y[n-2],
 * C = -exp(-2 pi BW T), B = 2 exp(-pi BW T) cos(2 pi F T), A = 1 - B - C.
 * Pole radius exp(-pi BW T) < 1 for any BW > 0, so it is always stable;
 * BW is clamped away from 0 below.  Unity gain at DC. */
static void reson_set(reson_t *r, float f, float bw, float inv_fs)
{
    const float pi = 3.14159265f;
    float e = dsp_expneg(pi * bw * inv_fs);
    r->c = -(e * e);
    r->b = 2.0f * e * dsp_cos(2.0f * pi * f * inv_fs);
    r->a = 1.0f - r->b - r->c;
}

/* Same section but normalised to unity gain at the centre frequency, for
 * the frication resonator whose bandwidth varies from 700 to 3500 Hz:
 * |H(e^jw0)| = A / ((1 - r) sqrt(1 - 2 r cos 2w0 + r^2)). */
static void reson_set_peak(reson_t *r, float f, float bw, float inv_fs)
{
    const float pi = 3.14159265f;
    float w0 = 2.0f * pi * f * inv_fs;
    float e = dsp_expneg(pi * bw * inv_fs);
    float c2 = dsp_cos(w0 < pi * 0.5f ? 2.0f * w0 : 2.0f * pi - 2.0f * w0);
    r->c = -(e * e);
    r->b = 2.0f * e * dsp_cos(w0);
    r->a = (1.0f - e) * dsp_sqrt(1.0f - 2.0f * e * c2 + e * e);
}

static inline float reson_run(reson_t *r, float x)
{
    float y = r->a * x + r->b * r->y1 + r->c * r->y2;
    r->y2 = r->y1;
    r->y1 = y;
    return y;
}

/* Klatt 1980 eq. (2): antiresonator with A' = 1/A, B' = -B/A, C' = -C/A. */
static void antireson_set(antireson_t *r, float f, float bw, float inv_fs)
{
    reson_t t;
    reson_set(&t, f, bw, inv_fs);
    r->a = 1.0f / t.a;
    r->b = -t.b * r->a;
    r->c = -t.c * r->a;
}

static inline float antireson_run(antireson_t *r, float x)
{
    float y = r->a * x + r->b * r->x1 + r->c * r->x2;
    r->x2 = r->x1;
    r->x1 = x;
    return y;
}

void synth_init(synth_t *s, unsigned fs)
{
    s->fs = fs;
    s->spf = fs * FRAME_MS / 1000u;
    s->inv_fs = 1.0f / (float)fs;
#ifndef HOLLY_EMBEDDED
    s->opt_flutter = 1;     /* as the command line and the embedded build have it */
    s->opt_breath = 1;
    s->v_oq = VOICE_OQ;
    s->v_rq = VOICE_RQ;
    s->v_tilt = 1.0f;
    s->v_breath_db = VOICE_BREATH_DB;
    s->v_bw_scale = VOICE_BW_SCALE;
    s->v_shelf = VOICE_SHELF_CUT;
#endif
    synth_reset(s);
}

void synth_reset(synth_t *s)
{
    unsigned fs = s->fs, spf = s->spf;
    float inv_fs = s->inv_fs;
#ifndef HOLLY_EMBEDDED
    int o_fl = s->opt_flutter, o_br = s->opt_breath;
    float v_oq = s->v_oq, v_rq = s->v_rq, v_tilt = s->v_tilt, v_bdb = s->v_breath_db, v_bw = s->v_bw_scale, v_shelf = s->v_shelf;
#endif
    /* zero everything, then restore the configuration */
    unsigned char *p = (unsigned char *)s;
    unsigned i;
    for (i = 0; i < sizeof *s; i++)
        p[i] = 0;
    s->fs = fs;
    s->spf = spf;
    s->inv_fs = inv_fs;
#ifndef HOLLY_EMBEDDED
    s->opt_flutter = o_fl;
    s->opt_breath = o_br;
    s->v_oq = v_oq; s->v_rq = v_rq; s->v_tilt = v_tilt; s->v_breath_db = v_bdb; s->v_bw_scale = v_bw; s->v_shelf = v_shelf;
#endif
    s->shelf_c = 1.0f - dsp_expneg(2.0f * 3.14159265f * SHELF_HZ * inv_fs);
    s->rng = 0x2545F491u;  /* fixed seed: output is deterministic */
    reson_set(&s->r4, 3300.0f, VOICE_B4, inv_fs);
    reson_set(&s->r5, VOICE_F5, VOICE_B5, inv_fs);
    reson_set(&s->r6, VOICE_F6, VOICE_B6, inv_fs);
    reson_set(&s->rnp, VOICE_FNP, VOICE_BNP, inv_fs);
}

static inline float noise(uint32_t *rng)
{
    /* uniform in [-1, 1) */
    return (float)(int32_t)dsp_rng(rng) * (1.0f / 2147483648.0f);
}

static inline float lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

void synth_render_frame(synth_t *s, const frame_t *f, int16_t *out)
{
    const frame_t *p = &s->prev;
    const float pi = 3.14159265f;
    unsigned n, spf = s->spf;
    /* coefficient updates every ~1 ms; the sub-block count is fixed so the
     * output does not depend on where the frame boundary falls */
    unsigned sub = spf / 5u;
    float inv_spf = 1.0f / (float)spf;
    float breath = dsp_db(P_BREATH(s));
    /* The two one-pole coefficients cost an exponential each.  The
     * aspiration one is the same for every sample; the tilt one changes only
     * while the tilt cutoff is moving, so it is recomputed only then. */
    float asp_c = 1.0f - dsp_expneg(2.0f * pi * ASP_LPF_HZ * s->inv_fs);
    float tilt_hz = -1.0f, tilt_c = 0.0f;

    if (!s->have_prev) {
        s->prev = *f;
        s->have_prev = 1;
    }

    for (n = 0; n < spf; n++) {
        float t = (float)(n + 1) * inv_spf;
        float f0, av, ah, af, g, x, src, v, nz, y, mod, flut;

        if (n % sub == 0) {
            /* interpolate the filter parameters to the end of this sub-block */
            float tt = (float)(n + sub) * inv_spf;
            if (tt > 1.0f)
                tt = 1.0f;
            /* B1 is not widened while the glottis is open: the movement tables were fitted without it */
            reson_set(&s->r1, lerp(p->f1, f->f1, tt), lerp(p->b1, f->b1, tt) * P_BW(s), s->inv_fs);
            reson_set(&s->r2, lerp(p->f2, f->f2, tt), lerp(p->b2, f->b2, tt) * P_BW(s), s->inv_fs);
            reson_set(&s->r3, lerp(p->f3, f->f3, tt), lerp(p->b3, f->b3, tt) * P_BW(s), s->inv_fs);
            reson_set(&s->r4, lerp(p->f4, f->f4, tt), VOICE_B4, s->inv_fs);
            antireson_set(&s->rnz, lerp(p->fnz, f->fnz, tt), VOICE_BNZ, s->inv_fs);
            if (f->af > 0.0f || p->af > 0.0f)
                reson_set_peak(&s->rfric, lerp(p->ff, f->ff, tt), lerp(p->bf, f->bf, tt), s->inv_fs);
        }

        f0 = lerp(p->f0, f->f0, t);
        av = lerp(p->av, f->av, t);
        ah = lerp(p->ah, f->ah, t);
        af = lerp(p->af, f->af, t);

        /* slow quasi-random F0 flutter (Klatt & Klatt 1990 eq. 2): three
         * incommensurate sinusoids; cos is evaluated from a folded phase */
        {
            float ft = s->flutter_t;
            float a1 = ft * 12.7f, a2 = ft * 7.1f, a3 = ft * 4.7f;
            a1 -= (float)(int)a1; a2 -= (float)(int)a2; a3 -= (float)(int)a3;
            flut = dsp_cos(a1 * pi) + dsp_cos(a2 * pi) + dsp_cos(a3 * pi);
            s->flutter_t = ft + s->inv_fs;
            if (s->flutter_t > 1000.0f)
                s->flutter_t -= 1000.0f;
        }
#ifndef HOLLY_EMBEDDED
        if (!s->opt_flutter)
            flut = 0.0f;
#endif
        f0 *= 1.0f + VOICE_FLUTTER * (flut * (1.0f / 3.0f));

        /* glottal phase; fractional part kept across the period boundary */
        s->phase += f0 * s->inv_fs;
        if (s->phase >= 1.0f)
            s->phase -= 1.0f;
        x = s->phase * (1.0f / P_OQ(s));
        if (x < 1.0f) {
            g = x * (2.0f - 3.0f * x);           /* d/dx [x^2 (1-x)] */
            /* glottal flow x^2 (1-x) normalised to its peak 4/27: voiced
             * frication and breath follow the flow, not a 0/1 gate */
            mod = FRIC_MOD_FLOOR + (1.0f - FRIC_MOD_FLOOR) * (x * x * (1.0f - x)) * 6.75f;
        } else if (s->phase < P_OQ(s) + P_RQ(s)) {
            g = -(1.0f - (s->phase - P_OQ(s)) * (1.0f / P_RQ(s)));
            mod = FRIC_MOD_FLOOR;
        } else {
            g = 0.0f;
            mod = FRIC_MOD_FLOOR;
        }
        /* spectral tilt: one-pole lowpass on the voicing source only */
        {
            float tilt = lerp(p->tilt, f->tilt, t) * P_TILT(s);
            if (tilt != tilt_hz) {
                tilt_hz = tilt;
                tilt_c = 1.0f - dsp_expneg(2.0f * pi * tilt * s->inv_fs);
            }
            s->tilt_y += tilt_c * (g - s->tilt_y);
        }

        nz = noise(&s->rng);
        /* aspiration and breath noise: lowpassed (natural aspiration falls
         * off above about 3 kHz), breath rides on the glottal flow */
        s->asp_y += asp_c * (nz - s->asp_y);
        src = av * (VOICE_GAIN * s->tilt_y + breath * NOISE_GAIN * 1.6f * mod * s->asp_y)
            + ah * NOISE_GAIN * 1.6f * s->asp_y;
#ifndef HOLLY_EMBEDDED
        if (!s->opt_breath)
            src = av * VOICE_GAIN * s->tilt_y + ah * NOISE_GAIN * 1.6f * s->asp_y;
#endif
        {
            v = reson_run(&s->rnp, src);
            v = antireson_run(&s->rnz, v);
            v = reson_run(&s->r6, v);
            v = reson_run(&s->r5, v);
            v = reson_run(&s->r4, v);
            v = reson_run(&s->r3, v);
            v = reson_run(&s->r2, v);
            v = reson_run(&s->r1, v);
        }

        if (af > 0.0f) {
            float fn = noise(&s->rng);
            fn = reson_run(&s->rfric, fn);
            v += af * NOISE_GAIN * fn;
        }

        s->shelf_y += s->shelf_c * (v - s->shelf_y);
        v -= P_SHELF(s) * s->shelf_y;

        /* DC blocker (the return phase leaves a little DC in the pulse) */
        y = v - s->dc_x + DC_BLOCK_COEF * s->dc_y;
        s->dc_x = v;
        s->dc_y = y;

        /* soft knee above 0.75 so transients cannot wrap */
        if (y > 0.75f)
            y = 0.75f + 0.25f * (1.0f - 1.0f / (1.0f + 4.0f * (y - 0.75f)));
        else if (y < -0.75f)
            y = -0.75f - 0.25f * (1.0f - 1.0f / (1.0f - 4.0f * (y + 0.75f)));
        out[n] = (int16_t)(y * 32767.0f);
    }
    s->prev = *f;
}
