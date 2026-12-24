/*
 * holly_state.h - the layout of the engine's state, and nothing else.
 *
 * The engine uses no heap, so a caller declares a holly_t itself and the
 * compiler must know its size: that is the only reason these types are
 * visible.  Their fields are not part of the API and change between
 * versions; use the functions in holly.h.  This header and holly.h are the two
 * files a program that uses the engine needs.
 */
#ifndef HOLLY_STATE_H
#define HOLLY_STATE_H

#include <stdint.h>

/* ---- renderer ---------------------------------------------------------- */

#define FRAME_MS 5

typedef struct {
    float f0;          /* Hz; 0 = unvoiced */
    float av;          /* voicing amplitude, linear */
    float ah;          /* aspiration amplitude, linear */
    float af;          /* frication amplitude, linear */
    float f1, f2, f3, f4; /* oral formants, Hz (F4 per vowel) */
    float b1, b2, b3;  /* bandwidths, Hz */
    float ff, bf;      /* frication resonator centre and bandwidth, Hz */
    float fnz;         /* nasal zero, Hz (270 = cancels the nasal pole) */
    float tilt;        /* glottal spectral tilt lowpass cutoff, Hz */
} frame_t;

typedef struct {
    float a, b, c;     /* Klatt 1980 eq. (1) coefficients */
    float y1, y2;      /* output history */
} reson_t;

typedef struct {
    float a, b, c;     /* Klatt 1980 eq. (2) coefficients */
    float x1, x2;      /* input history */
} antireson_t;

typedef struct {
    unsigned fs;        /* sample rate */
    unsigned spf;       /* samples per frame */
    float    inv_fs;
    float    phase;     /* glottal phase, cycles [0,1) */
    float    flutter_t; /* seconds, for the slow F0 flutter */
    uint32_t rng;
    float    tilt_y;    /* tilt lowpass state */
    float    dc_x, dc_y;/* output DC blocker state */
    float    shelf_y, shelf_c; /* output low shelf: lowpass state and coefficient */
    float    asp_y;     /* aspiration lowpass state */
    reson_t  r1, r2, r3, r4, r5, r6, rnp, rfric;
    antireson_t rnz;
    frame_t  prev;      /* parameters at the end of the previous frame */
    int      have_prev;
#ifndef HOLLY_EMBEDDED
    int      opt_flutter, opt_breath;   /* ablation switches, default on */
    /* voice parameter overrides for offline fitting */
    float    v_oq, v_rq, v_tilt, v_breath_db, v_bw_scale, v_shelf;
#endif
} synth_t;

/* ---- planner ----------------------------------------------------------- */

/* One phoneme as delivered by the front end. */
typedef struct {
    uint8_t ph;      /* PH_* */
    uint8_t stress;  /* vowels: 0 none, 1 secondary, 2 primary (accented) */
    uint8_t flags;   /* PF_* */
} phone_t;

/* Limits: a phrase longer than this is split by the caller at a word
 * boundary (holly.c), never truncated. */
#define MAX_PHONES 160
#define MAX_Q      24                 /* glottal stops the planner may insert per phrase */
#define MAX_SEGS   ((MAX_PHONES + MAX_Q) * 3 + 4)
#define MAX_F0PTS  (MAX_PHONES + MAX_Q + 4) /* one point per vowel, and the ends */

/* What a stretch of a phoneme sounds like, as far as the movement tables need telling. */
#define SG_SILENT  0u
#define SG_VOICED  1u
#define SG_NOISE   2u   /* frication or a burst: only here may the tables' frication sound */
#define SG_BREATH  4u   /* aspiration */
#define SG_BAR     8u   /* the closure of a voiced stop */
#define SG_GLOTTAL 16u  /* a glottal stop */

typedef struct {
    uint16_t start;    /* first frame */
    uint8_t  dur;      /* frames */
    uint8_t  sound;    /* SG_* */
} seg_t;

typedef struct {
    uint16_t frame;
    uint8_t  st;       /* pitch in quarter semitones above 50 Hz */
} f0pt_t;

/* One stretch of a phrase that the movement tables describe: a phoneme, or a pause. */
typedef struct {
    uint8_t  ph;       /* PH_*; a glottal stop counts as silence */
    uint8_t  stress;
    uint8_t  flags;    /* PF_* */
    uint16_t token;    /* its place in the phrase, counting the gap after each word as the tables' training did */
    uint16_t start;    /* first frame */
} row_t;

#define MAX_ROWS ((MAX_PHONES + MAX_Q) * 2 + 3)   /* every phoneme may be followed by a pause; the two ends; a sentinel */
#define MV_CONTROLS 14                            /* synthesiser controls the tables give: movement_tables.h */
#define MV_REACH 3                                /* frames each side that a control is averaged over */

#define MV_KNOTS 5u                               /* points along a phoneme */
#define MV_CIRCUMSTANCES 7u                       /* length, the flag bits, place in the phrase */

/* The movement tables' rows for one phoneme where it stands. */
typedef struct {
    int16_t base[MV_CONTROLS], pitch[MV_CONTROLS], circumstance[MV_CIRCUMSTANCES][MV_CONTROLS], knot[MV_KNOTS][MV_CONTROLS];
} mv_rows_t;

typedef struct plan {
    seg_t   seg[MAX_SEGS];
    row_t   row[MAX_ROWS];
    unsigned nrow, ntoken, cur_row;
    float    ahead[2 * MV_REACH + 1][MV_CONTROLS];  /* controls of frames k - MV_REACH .. k + MV_REACH, a ring */
    unsigned ahead_next;                            /* the next frame to enter the ring */
    unsigned ahead_f0;                              /* the pitch contour's cursor for that frame */
    mv_rows_t rows;
    unsigned rows_of;                               /* the row they are for; MAX_ROWS: none yet */
    f0pt_t  f0pt[MAX_F0PTS];
    unsigned nseg, nf0, nframes;
    /* frame-generation cursor */
    unsigned cur_seg, cur_f0;
    float    perturb;   /* residual obstruent F0 perturbation, fraction */
    /* settings */
    unsigned speed_pct; /* 100 = normal */
    unsigned pitch_pct; /* 100 = normal */
#ifndef HOLLY_EMBEDDED
    uint16_t ctx[MAX_PHONES + MAX_Q];   /* duration factors that applied to each phoneme (bit = DF_*) */
    /* Host analysis hooks: impose the timing and pitch measured
     * on a recording, and report what was planned.  A "row" is one planned
     * phoneme, or the pause at the start or end of a phrase; rows are
     * counted across phrases in row_pos. */
    const uint16_t *force_ms;   /* per row: duration, then extra pause after it (ms) */
    unsigned force_rows, row_pos;
    const float *force_f0;      /* per 5 ms frame of the whole utterance: Hz, 0 = keep the rule value */
    unsigned force_f0_n, frame_pos;
    void (*row_hook)(void *user, unsigned ph, unsigned stress, unsigned flags, unsigned frames, unsigned pause_frames,
                     unsigned ctx);
    void *row_user;
    /* For checking the tables: each frame's own pitch, worked out apart from the table lookup, and its
     * controls as the tables gave them, before the corrections. */
    void (*table_hook)(void *user, const struct plan *pl, unsigned k, float hz, const float *v);
    void *table_user;
#endif
} plan_t;

#endif
