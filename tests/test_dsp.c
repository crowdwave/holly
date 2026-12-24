/* test_dsp.c - math helpers, filter stability, determinism, bounds. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "../src/dsp.h"
#include "../src/synth.h"
#include "../src/movement_tables.h"
#include "../src/prosody.h"
#include "../src/phonemes.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); putchar('\n'); } } while (0)

static void test_math(void)
{
    float x;
    for (x = 0.0f; x < 20.0f; x += 0.0137f) {
        float ref = (float)exp(-(double)x), got = dsp_expneg(x);
        CHECK(fabsf(ref - got) <= 4e-6f * ref + 1e-9f, "expneg(%g)=%g ref %g", (double)x, (double)got, (double)ref);
    }
    for (x = 0.0f; x <= 3.14159265f; x += 0.00731f) {
        float ref = (float)cos((double)x), got = dsp_cos(x);
        CHECK(fabsf(ref - got) < 2e-6f, "cos(%g)=%g ref %g", (double)x, (double)got, (double)ref);
    }
    for (x = 0.0005f; x < 1.0f; x *= 1.1f) {
        float ref = (float)sqrt((double)x), got = dsp_sqrt(x);
        CHECK(fabsf(ref - got) < 2e-6f * ref, "sqrt(%g)=%g ref %g", (double)x, (double)got, (double)ref);
    }
    CHECK(fabsf(dsp_db(-20.0f) - 0.1f) < 1e-6f, "db(-20)=%g", (double)dsp_db(-20.0f));
    for (x = 0.05f; x < 400.0f; x *= 1.07f) {
        float ref = (float)log2((double)x), got = dsp_log2(x);
        CHECK(fabsf(ref - got) < 3e-3f, "log2(%g)=%g ref %g", (double)x, (double)got, (double)ref);
    }
    for (x = -8.0f; x < 8.0f; x += 0.113f) {
        float ref = (float)pow(2.0, (double)x), got = dsp_exp2(x);
        CHECK(fabsf(ref - got) < 1e-5f * ref, "exp2(%g)=%g ref %g", (double)x, (double)got, (double)ref);
    }
    /* semitone round trip used by the pitch contour: 50 Hz * 2^(st/48) */
    for (x = 50.0f; x <= 250.0f; x += 1.0f) {
        float st = 48.0f * dsp_log2(x / 50.0f);
        float back = 50.0f * dsp_exp2(st / 48.0f);
        CHECK(fabsf(back - x) < 0.5f, "semitone round trip %g -> %g", (double)x, (double)back);
    }
    CHECK(dsp_db(0.0f) == 1.0f, "db(0)");
}

/* Renders a frame sequence twice from fresh state and checks determinism,
 * bounds and finiteness. */
static void render_check(const frame_t *frames, unsigned n, const char *what, int16_t *out, unsigned fs)
{
    synth_t s;
    unsigned i, k;
    int32_t peak = 0;
    synth_init(&s, fs);
    for (i = 0; i < n; i++) {
        synth_render_frame(&s, &frames[i], out + i * s.spf);
        for (k = 0; k < s.spf; k++) {
            int32_t v = out[i * s.spf + k];
            if (v > peak) peak = v;
            if (-v > peak) peak = -v;
        }
        CHECK(isfinite(s.r1.y1) && isfinite(s.r2.y1) && isfinite(s.r3.y1) && isfinite(s.rfric.y1)
              && isfinite(s.rnz.x1) && fabsf(s.r1.y1) < 1e4f, "%s: filter state diverged at frame %u", what, i);
    }
    CHECK(peak < 32767, "%s: hard clip (peak %d)", what, (int)peak);
}

static void test_stability(void)
{
    static frame_t fr[400];
    static int16_t pcm[400 * 240];
    unsigned i;
    /* worst case: parameters jump every frame between extremes at an
     * extreme pitch, with every source on */
    for (i = 0; i < 400; i++) {
        int hi = i & 1;
        fr[i].f0 = hi ? 400.0f : 50.0f;
        fr[i].av = 1.0f;
        fr[i].ah = 0.5f;
        fr[i].af = 1.0f;
        fr[i].f1 = hi ? 1000.0f : 150.0f;
        fr[i].f2 = hi ? 3000.0f : 600.0f;
        fr[i].f3 = hi ? 3900.0f : 1600.0f;
        fr[i].f4 = hi ? 4500.0f : 2800.0f;
        fr[i].b1 = hi ? 500.0f : 30.0f;
        fr[i].b2 = hi ? 500.0f : 30.0f;
        fr[i].b3 = hi ? 500.0f : 30.0f;
        fr[i].ff = hi ? 7500.0f : 500.0f;
        fr[i].bf = hi ? 4000.0f : 200.0f;
        fr[i].fnz = hi ? 2000.0f : 270.0f;
        fr[i].tilt = hi ? 6000.0f : 300.0f;
    }
    render_check(fr, 400, "extreme 16k", pcm, 16000);
    render_check(fr, 400, "extreme 22k", pcm, 22050);
    render_check(fr, 400, "extreme 48k", pcm, 48000);
}

static void test_determinism(void)
{
    static int16_t a[200 * 80], b[200 * 80];
    static frame_t fr[200];
    synth_t s;
    unsigned i;
    for (i = 0; i < 200; i++) {
        fr[i].f0 = 110.0f + (float)(i % 7);
        fr[i].av = 0.8f; fr[i].ah = 0.05f; fr[i].af = (i % 3) ? 0.0f : 0.5f;
        fr[i].f1 = 500.0f; fr[i].f2 = 1500.0f; fr[i].f3 = 2500.0f; fr[i].f4 = 3300.0f;
        fr[i].b1 = 70.0f; fr[i].b2 = 90.0f; fr[i].b3 = 150.0f;
        fr[i].ff = 4000.0f; fr[i].bf = 1000.0f; fr[i].fnz = 270.0f; fr[i].tilt = 3000.0f;
    }
    synth_init(&s, 16000);
    for (i = 0; i < 200; i++) synth_render_frame(&s, &fr[i], a + i * 80);
    synth_init(&s, 16000);
    for (i = 0; i < 200; i++) synth_render_frame(&s, &fr[i], b + i * 80);
    CHECK(memcmp(a, b, sizeof a) == 0, "two renders differ");
    /* a sustained vowel must actually contain sound */
    {
        double e = 0;
        for (i = 0; i < 200 * 80; i++) e += (double)a[i] * a[i];
        CHECK(sqrt(e / (200 * 80)) > 500.0, "sustained vowel too quiet: rms %g", sqrt(e / (200 * 80)));
    }
}

/* Every phoneme in every position through the planner: no out-of-range
 * table index, bounded frame counts, finite parameters. */
static void test_planner(void)
{
    static plan_t pl;
    static phone_t ph[MAX_PHONES];
    unsigned a, b, k, nf;
    frame_t f;
    pl.speed_pct = 100;
    pl.pitch_pct = 100;
    for (a = 1; a < PH_COUNT; a++) {
        unsigned n = 0;
        for (b = 1; b < PH_COUNT; b++) {
            ph[n].ph = (uint8_t)a; ph[n].stress = 2; ph[n].flags = PF_WSTART; n++;
            ph[n].ph = (uint8_t)b; ph[n].stress = 0; ph[n].flags = PF_WEND; n++;
            if (n + 2 > MAX_PHONES) break;
        }
        nf = plan_phrase(&pl, ph, n, (unsigned)(a % 4));
        CHECK(nf > 0 && nf < 60000, "frames %u", nf);
        CHECK(pl.nseg <= MAX_SEGS, "segments %u", pl.nseg);
        for (k = 0; k < nf; k++) {
            plan_frame(&pl, k, &f);
            CHECK(f.f0 >= 40.0f && f.f0 <= 300.0f, "f0 %g at %u", (double)f.f0, k);
/* The tables keep each formant to its own range (movement_tables.c mv_low, mv_high), not in order:
             * in a sequence no word has, F2 may pass F3.  The resonators are in cascade, so order is nothing to them. */
            CHECK(f.f1 >= mv_low[0] && f.f1 <= mv_high[0] && f.f2 >= mv_low[1] && f.f2 <= mv_high[1]
                  && f.f3 >= mv_low[2] && f.f3 <= mv_high[2] && f.f4 >= mv_low[3] && f.f4 <= mv_high[3],
                  "formants %g %g %g %g", (double)f.f1, (double)f.f2, (double)f.f3, (double)f.f4);
            CHECK(f.b1 > 0.0f && f.b2 > 0.0f && f.b3 > 0.0f, "bandwidth");
            CHECK(f.av >= 0.0f && f.av <= 1.0f && f.af >= 0.0f && f.af <= 1.0f && f.ah <= 1.0f, "amp");
        }
    }
    /* maximum-length phrase */
    for (k = 0; k < MAX_PHONES; k++) { ph[k].ph = PH_AA; ph[k].stress = 2; ph[k].flags = 0; }
    nf = plan_phrase(&pl, ph, MAX_PHONES, TONE_STATEMENT);
    CHECK(pl.nseg <= MAX_SEGS && nf > 0, "max phrase");
    /* empty phrase */
    nf = plan_phrase(&pl, ph, 0, TONE_STATEMENT);
    CHECK(nf > 0, "empty phrase renders the pause only");
    for (k = 0; k < nf; k++) plan_frame(&pl, k, &f);
}

int main(void)
{
    test_math();
    test_stability();
    test_determinism();
    test_planner();
    if (fails) { printf("test_dsp: %d failures\n", fails); return 1; }
    puts("test_dsp: ok");
    return 0;
}
