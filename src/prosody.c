/*
 * prosody.c - phrase planner.
 *
 * 1. Segmental durations: inherent duration times a fitted factor for each
 *    condition that holds (stress, position in word and phrase, the
 *    consonant after a vowel, clusters), in the manner of Klatt (1979).
 * 2. Stops are divided into closure / burst / aspiration (or voiced
 *    release) segments with voice-onset times from Lisker & Abramson
 *    (1964): long-lag ~50-70 ms for initial /p t k/, short-lag ~10 ms for
 *    /b d g/ and for /p t k/ after /s/.
 * 3. Pitch: a target for every vowel from a regression tree grown on
 *    recordings (pitch_tree.h), joined by straight lines in semitones,
 *    ending on the value the phrase's tone calls for.
 * 4. plan_frame() gives the synthesiser's controls for each 5 ms frame,
 *    read from the movement tables (movement_tables.h).
 */
#include "prosody.h"
#include "phonemes.h"
#include "dsp.h"
#include "pitch_tree.h"

#include "movement_tables.h"

/* Corrections to the fitted controls, chosen by listening. */
#ifndef MV_SHARPEN
#define MV_SHARPEN 0.5f             /* bandwidth scale */
#endif
#define MV_B1_FLOOR 62.5f           /* Hz: about the narrowest a spoken vowel shows */
#define MV_B2_FLOOR 75.0f
#define MV_B3_FLOOR 112.5f
#define MV_VOICED_FROM 0.10f        /* av at which a frame begins to count as voiced ... */
#define MV_VOICED_BY 0.20f          /* ... and by which it wholly does */
#define MV_VOICED_FRICATION 0.3f    /* share of the frication kept there */
/* The contour's rises and falls about its centre (quarter semitones above F0_MIN; 59.7 is 118.4 Hz, the mean
 * the engine speaks at) are multiplied by this. */
#define MV_PITCH_CENTRE 59.7f
#ifndef MV_PITCH_RANGE
#define MV_PITCH_RANGE 1.0f
#endif

/* ---- voice prosody constants ---------------------------------------- */
/* Pitch: the level is the middle speaker's of the 29 recorded (their mean
 * pitch over voiced frames); the three phrase-final values are from a
 * coordinate search against 401 training recordings .
 * Everything between comes from the tree in pitch_tree.h. */
TABLE_CONST uint8_t prosody_param[PP_COUNT] = {
    [PP_F0_LEVEL] = 119,
    [PP_F0_FINAL_LO] = 94,
    [PP_F0_QUEST_HI] = 165,
    [PP_F0_CONT_END] = 108,
};
#define PP(name) ((unsigned)prosody_param[PP_##name])

/* Duration factors, per cent: least-squares fit of log duration on
 * 194,739 aligned phonemes from 4,009 recorded sentences of 29 southern
 * English male speakers (the inherent durations
 * in phonemes.c come from the same fit).  Four more conditions were tried
 * and fitted within 2 % of no effect, so they are not here: polysyllabic
 * word, voiceless coda after the vowel, function-word vowel, consonant
 * before a stressed vowel. */
TABLE_CONST uint8_t dur_factor[DF_COUNT] = {
    [DF_V_UNSTRESSED] = 82,
    [DF_V_SECONDARY] = 91,
    [DF_V_NONFINAL] = 86,
    [DF_V_FINAL] = 130,
    [DF_V_WORD_END] = 101,
    [DF_C_CLUSTER] = 84,
    [DF_C_CODA] = 115,
    [DF_C_FINAL_ONSET] = 111,
    [DF_C_FINAL_CODA] = 178,
    [DF_C_WORD_START] = 123,
    [DF_C_FUNC] = 81,
};

#define EMPHASIS_QUARTERS 16  /* an emphasised (ALL-CAPS) word's stressed vowel stands 4 semitones higher */
#define F0_MIN        50u   /* semitone scale origin */
#define F0_MAX       250u
#define Q_CREAK      -0.2f  /* F0 drop at a vowel onset after a glottal stop */

#define MIN_CLOSURE_FRAMES 3u  /* 15 ms: shorter than this a stop closure is not heard as one */
#define DUR_SCALE 64u         /* durations are multiplied out in 1/64 ms so the factors do not round away */

#define PAUSE_END_MS   450u
#define PAUSE_CONT_MS  220u
#define PAUSE_MINOR_MS  60u   /* a break the text does not mark */
#define PAUSE_LEAD_MS   30u



static unsigned ms_to_frames(unsigned ms)
{
    return (ms + FRAME_MS / 2) / FRAME_MS;
}

#ifndef HOLLY_EMBEDDED
/* Forced duration of the current row in frames, or `rule` when nothing is
 * forced; *pause gets the forced pause after it. */
static unsigned row_frames(const plan_t *pl, unsigned rule, unsigned *pause)
{
    *pause = 0;
    if (!pl->force_ms || pl->row_pos >= pl->force_rows)
        return rule;
    *pause = ms_to_frames(pl->force_ms[2 * pl->row_pos + 1]);
    return ms_to_frames(pl->force_ms[2 * pl->row_pos]);
}

/* Makes the segments from `first` on last exactly `want` frames by
 * stretching or squeezing the first of them (a stop's closure). */
static void fit_frames(plan_t *pl, unsigned first, unsigned want)
{
    unsigned k, total = 0, start = pl->seg[first].start;
    for (k = first; k < pl->nseg; k++)
        total += pl->seg[k].dur;
    for (k = first; k < pl->nseg && total != want; k++) {
        unsigned d = pl->seg[k].dur;
        unsigned nd = (total > want) ? (d > total - want ? d - (total - want) : 1u) : d + (want - total);
        if (nd > 255u)
            nd = 255u;
        total = total - d + nd;
        pl->seg[k].dur = (uint8_t)nd;
        if (total <= want)
            break;
    }
    for (k = first; k < pl->nseg; k++) {
        pl->seg[k].start = (uint16_t)start;
        start += pl->seg[k].dur;
    }
    pl->nframes = start;
}

static void row_done(plan_t *pl, unsigned ph, unsigned stress, unsigned flags, unsigned frames, unsigned pause, unsigned ctx)
{
    if (pl->row_hook)
        pl->row_hook(pl->row_user, ph, stress, flags, frames, pause, ctx);
    pl->row_pos++;
}
#endif

static int is_vowel(uint8_t p)
{
    return (ph_info[p].cls & PC_VOWEL) != 0;
}

static int is_vowel_like(uint8_t p)
{
    return (ph_info[p].cls & (PC_VOWEL | PC_SONOR)) != 0;
}

static int is_consonant(uint8_t p)
{
    return p != PH_SIL && !is_vowel(p);
}

/* ---- segment construction ------------------------------------------- */

/* Records that a phoneme or pause starts at the frame the plan has reached. */
static void note_row(plan_t *pl, unsigned ph, unsigned stress, unsigned flags)
{
    row_t *r;
    if (pl->nrow + 1 >= MAX_ROWS)
        return;
    /* The tables were fitted with one token between words: a gap, or the pause that stands in its place. */
    if (ph == PH_SIL && pl->nrow > 0 && (pl->row[pl->nrow - 1].flags & PF_WEND))
        pl->ntoken--;
    r = &pl->row[pl->nrow++];
    r->ph = (uint8_t)(ph == PH_Q ? PH_SIL : ph);
    r->stress = (uint8_t)stress;
    r->flags = (uint8_t)flags;
    r->token = (uint16_t)pl->ntoken;
    r->start = (uint16_t)pl->nframes;
    pl->ntoken += 1u + ((flags & PF_WEND) ? 1u : 0u);
}

static void add_seg(plan_t *pl, unsigned sound, unsigned frames)
{
    seg_t *s;
    if (frames == 0)
        frames = 1;
    if (frames > 255)
        frames = 255;
    if (pl->nseg >= MAX_SEGS)
        return;   /* cannot happen: MAX_SEGS >= 3 per phone */
    s = &pl->seg[pl->nseg++];
    s->sound = (uint8_t)sound;
    s->start = (uint16_t)pl->nframes;
    s->dur = (uint8_t)frames;
    pl->nframes += frames;
}

/* Contour points are stored and interpolated in quarter semitones so a
 * fall sounds as deliberate at the bottom of the range as at the top. */
static void add_f0(plan_t *pl, unsigned frame, unsigned f0)
{
    f0pt_t *p;
    float st;
    if (pl->nf0 >= MAX_F0PTS)
        return;
    if (pl->nf0 > 0 && frame <= pl->f0pt[pl->nf0 - 1].frame)
        frame = pl->f0pt[pl->nf0 - 1].frame + 1u;
    f0 = f0 * pl->pitch_pct / 100u;
    if (f0 < F0_MIN) f0 = F0_MIN;
    if (f0 > F0_MAX) f0 = F0_MAX;
    st = 48.0f * dsp_log2((float)f0 * (1.0f / (float)F0_MIN));
    p = &pl->f0pt[pl->nf0++];
    p->frame = (uint16_t)frame;
    p->st = (uint8_t)(st + 0.5f);
}

/* A contour point given in quarter semitones from the voice's level. */
static void add_f0_rel(plan_t *pl, unsigned frame, int quarters)
{
    f0pt_t *p;
    float st = 48.0f * dsp_log2((float)(PP(F0_LEVEL) * pl->pitch_pct) * (1.0f / (100.0f * (float)F0_MIN))) + (float)quarters;
    float top = 48.0f * dsp_log2((float)F0_MAX * (1.0f / (float)F0_MIN));
    if (pl->nf0 >= MAX_F0PTS)
        return;
    if (pl->nf0 > 0 && frame <= pl->f0pt[pl->nf0 - 1].frame)
        frame = pl->f0pt[pl->nf0 - 1].frame + 1u;
    if (st < 0.0f) st = 0.0f;
    if (st > top) st = top;
    p = &pl->f0pt[pl->nf0++];
    p->frame = (uint16_t)frame;
    p->st = (uint8_t)(st + 0.5f);
}

/* The leaf a feature vector reaches in a tree laid out as pitch_tree.h
 * describes. */
static unsigned tree_leaf(const uint8_t *p, const uint8_t *feature)
{
    while (*p & PT_NODE) {
        unsigned f = (*p >> 3) & 15u, threshold = *p & 7u;
        p += 2;
        if (feature[f] > threshold)
            p += p[-1];
    }
    return *p;
}

/* The learned pitch target of a vowel (pitch_tree.h), quarter semitones. */
static int pitch_target(const uint8_t *feature)
{
    return (int)tree_leaf(pitch_tree, feature) - PT_ZERO;
}


static uint8_t capped(unsigned v)
{
    return (uint8_t)(v < PT_CAP ? v : PT_CAP);
}

unsigned plan_phrase(plan_t *pl, const phone_t *ph_in, unsigned n_in, unsigned tone)
{
    phone_t  ph[MAX_PHONES + MAX_Q];   /* input plus inserted glottal stops */
    unsigned n = 0;
    uint8_t  id[MAX_PHONES + MAX_Q];
    uint16_t dur[MAX_PHONES + MAX_Q];
    uint16_t vseg[MAX_PHONES + MAX_Q];                    /* segment index of each vowel */
    uint8_t  syl[MAX_PHONES + MAX_Q]; /* bit0: coda consonant; bit1: in the word's last syllable;
                                    bit3: in the phrase-final syllable */
    unsigned i, last_vowel = 0;
    unsigned tend;

    pl->nseg = 0;
    pl->nf0 = 0;
    pl->nframes = 0;
    pl->nrow = pl->ntoken = pl->cur_row = 0;
    pl->ahead_next = pl->ahead_f0 = 0;
    pl->rows_of = MAX_ROWS;
    pl->cur_seg = 0;
    pl->cur_f0 = 0;
    pl->perturb = 0.0f;
    if (n_in > MAX_PHONES)
        n_in = MAX_PHONES;
    /* ---- connected speech (Cruttenden, Gimson's Pronunciation of English,
     * ch. 12): the input is copied word by word and, at word boundaries
     * inside the phrase,
     *   /t d/ + "you/your"      -> /ch jh/        ("did you", "don't you")
     *   /st ft/ + consonant     -> /t/ dropped    ("last night", "soft toy")
     *   /nd ld/ + consonant     -> /d/ dropped    ("and then", "old man")
     *   /n/ + labial or velar   -> /m/ or /ng/    ("ten boys", "in case")
     *   vowel or /n l/ + /t/ + consonant -> glottal stop ("that boy")
     * and a stressed vowel that starts the phrase gets a glottal onset. */
    {
        unsigned q = 0;
        int carry_wstart = 0, drop_next = 0;
        for (i = 0; i < n_in; i++) {
            phone_t cur = ph_in[i];
            if (drop_next) {
                drop_next = 0;
                carry_wstart = 1;
                continue;
            }
            if (carry_wstart) {
                cur.flags |= PF_WSTART;
                carry_wstart = 0;
            }
            if (i == 0 && is_vowel(cur.ph) && cur.stress == 2 && q < MAX_Q) {
                ph[n].ph = PH_Q;
                ph[n].stress = 0;
                ph[n].flags = PF_WSTART;
                n++;
                q++;
                cur.flags = (uint8_t)(cur.flags & ~PF_WSTART);
            }
            if ((cur.flags & PF_WEND) && !(cur.flags & PF_WSTART) && i + 1 < n_in && n > 0) {
                unsigned nextp = ph_in[i + 1].ph, prevp = ph[n - 1].ph;
                int next_cons = is_consonant((uint8_t)nextp) && nextp != PH_HH;
                if ((cur.ph == PH_T || cur.ph == PH_D) && nextp == PH_Y && (ph_in[i + 1].flags & PF_FUNC)) {
                    cur.ph = (cur.ph == PH_T) ? PH_CH : PH_JH;
                    drop_next = 1;
                } else if (next_cons && ((cur.ph == PH_T && (prevp == PH_S || prevp == PH_F))
                                         || (cur.ph == PH_D && (prevp == PH_N || prevp == PH_L)))) {
                    ph[n - 1].flags |= PF_WEND;
                    continue;
                } else if (cur.ph == PH_N && ph_info[nextp].place == PL_LAB && (ph_info[nextp].cls & (PC_STOP | PC_NASAL))) {
                    cur.ph = PH_M;
                } else if (cur.ph == PH_N && ph_info[nextp].place == PL_VEL && (ph_info[nextp].cls & PC_STOP)) {
                    cur.ph = PH_NG;
                } else if (cur.ph == PH_T && next_cons && q < MAX_Q
                           && (is_vowel((uint8_t)prevp) || prevp == PH_N || prevp == PH_L)) {
                    cur.ph = PH_Q;
                    q++;
                }
            }
            ph[n++] = cur;
        }
    }

    /* ---- allophones inside a word: /t/ before word-final schwa + /n/ is a
     * glottal stop ("button") */
    for (i = 0; i < n; i++) {
        id[i] = ph[i].ph;
        if (id[i] == PH_T && i + 2 < n && ph[i + 1].ph == PH_AX && ph[i + 2].ph == PH_N
            && (ph[i + 2].flags & PF_WEND) && !(ph[i + 1].flags & PF_WSTART))
            id[i] = PH_Q;
    }

    /* ---- stress bookkeeping */
    for (i = 0; i < n; i++) {
        if (is_vowel(id[i])) {
            last_vowel = i;
        }
    }

    /* ---- syllables: a single consonant between vowels of one word is the
     * onset of the next syllable (maximal onset); in a cluster the first
     * consonant is the coda of the previous one; word-final consonants are
     * coda.  Bits: coda, word-final syllable. */
    {
        unsigned ws = 0;
        while (ws < n) {
            unsigned we = ws, nv = 0, k, last_v = ws;
            while (we < n && (we == ws || !(ph[we].flags & PF_WSTART)))
                we++;
            for (k = ws; k < we; k++)
                if (is_vowel(id[k])) { nv++; last_v = k; }
            for (k = ws; k < we; k++) {
                unsigned b = 0;
                if (is_consonant(id[k])) {
                    unsigned nextv = k + 1, prevv = k;
                    while (nextv < we && !is_vowel(id[nextv])) nextv++;
                    while (prevv > ws && !is_vowel(id[prevv])) prevv--;
                    if (nextv >= we)                 /* word-final cluster */
                        b |= 1;
                    else if (is_vowel(id[prevv]) && k + 1 < we && is_consonant(id[k + 1]) && k == prevv + 1)
                        b |= 1;                      /* first of a medial cluster */
                }
                if (k >= last_v || (k < last_v && nv <= 1))
                    b |= 2;
                syl[k] = (uint8_t)b;
            }
            ws = we;
        }
        /* the phrase-final syllable: last vowel and everything after it,
         * plus that syllable's onset consonants */
        for (i = 0; i < n; i++) {
            unsigned in_final = (i >= last_vowel);
            if (!in_final && i + 1 <= last_vowel) {
                unsigned k = i;
                in_final = 1;
                for (; k < last_vowel; k++)
                    if (!is_consonant(id[k]) || (syl[k] & 1)) { in_final = 0; break; }
            }
            if (in_final)
                syl[i] |= 8;
        }
    }

    /* ---- durations (ms): the inherent duration times the factor of every
     * condition that holds.  Klatt (1979) set such factors by hand; here
     * they are fitted (van Santen 1994 on why products, not sums). */
    for (i = 0; i < n; i++) {
        const ph_info_t *inf = &ph_info[id[i]];
        unsigned bits = 0, d, k, floor_ms = inf->mindur * 100u / pl->speed_pct;
        if (is_vowel(id[i])) {
            if (ph[i].stress == 0) bits |= 1u << DF_V_UNSTRESSED;
            else if (ph[i].stress == 1) bits |= 1u << DF_V_SECONDARY;
            if (!(syl[i] & 2)) bits |= 1u << DF_V_NONFINAL;
            if (syl[i] & 8) bits |= 1u << DF_V_FINAL;
            if (ph[i].flags & PF_WEND) bits |= 1u << DF_V_WORD_END;
        } else if (is_consonant(id[i])) {
            if ((i > 0 && is_consonant(id[i - 1]) && !(ph[i].flags & PF_WSTART))
                || (i + 1 < n && is_consonant(id[i + 1]) && !(ph[i + 1].flags & PF_WSTART)))
                bits |= 1u << DF_C_CLUSTER;
            if (syl[i] & 1) bits |= 1u << DF_C_CODA;
            if (syl[i] & 8) bits |= 1u << (i >= last_vowel ? DF_C_FINAL_CODA : DF_C_FINAL_ONSET);
            if (ph[i].flags & PF_WSTART) bits |= 1u << DF_C_WORD_START;
            if (ph[i].flags & PF_FUNC) bits |= 1u << DF_C_FUNC;
        }
        d = (unsigned)inf->dur * DUR_SCALE;
        for (k = 0; k < DF_COUNT; k++)
            if (bits & (1u << k))
                d = d * dur_factor[k] / 100u;
        d = d * 100u / pl->speed_pct / DUR_SCALE;
        if (d < floor_ms)
            d = floor_ms;
        if (i > 0 && id[i - 1] == PH_Q && id[i] == PH_AX)
            d = d / 2;                    /* syllabic-n style: very short schwa */
        dur[i] = (uint16_t)d;
#ifndef HOLLY_EMBEDDED
        pl->ctx[i] = (uint16_t)bits;
#endif
    }

    note_row(pl, PH_SIL, 0, 0);
#ifndef HOLLY_EMBEDDED
    {
        unsigned pause, fr0 = row_frames(pl, ms_to_frames(PAUSE_LEAD_MS), &pause);
        add_seg(pl, SG_SILENT, fr0);
        row_done(pl, PH_SIL, 0, 0, pl->seg[0].dur, 0, 0);
    }
#else
    add_seg(pl, SG_SILENT, ms_to_frames(PAUSE_LEAD_MS));
#endif
    /* ---- segments */
    for (i = 0; i < n; i++) {
        const ph_info_t *inf = &ph_info[id[i]];
        unsigned fr = ms_to_frames(dur[i]);
        unsigned next = (i + 1 < n) ? id[i + 1] : PH_SIL;
        unsigned prev = (i > 0) ? id[i - 1] : PH_SIL;
        int next_sonorant = is_vowel_like((uint8_t)next);
        int at_start = (i == 0);
#ifndef HOLLY_EMBEDDED
        unsigned pause_after = 0, forced = (pl->force_ms && pl->row_pos < pl->force_rows);
        fr = row_frames(pl, fr, &pause_after);
#endif

        note_row(pl, id[i], ph[i].stress, ph[i].flags);
        vseg[i] = (uint16_t)pl->nseg;
        if (is_vowel(id[i])) {
            if (inf->cls & PC_DIPH) {
                unsigned fa = fr * 2 / 5;
                add_seg(pl, SG_VOICED, fa);
                add_seg(pl, SG_VOICED, fr - fa);
            } else {
                add_seg(pl, SG_VOICED, fr);
            }
        } else if (id[i] == PH_SIL) {
            add_seg(pl, SG_SILENT, fr);
        } else if (id[i] == PH_Q) {
            add_seg(pl, SG_VOICED | SG_GLOTTAL, fr);
        } else if (inf->cls & PC_STOP) {
            unsigned place = inf->place;
            int voiced = (inf->cls & PH_VOICED) != 0;
            int next_is_stop = (ph_info[next].cls & (PC_STOP | PC_AFFR)) != 0;
            int released = !voiced && !next_is_stop;   /* unreleased before another stop ("picked", "act") */
            unsigned vot = 0, release, closure;

            /* the release first: the phoneme's duration covers closure and
             * release together, so the closure is what remains */
            if (voiced) {
                release = next_sonorant ? 2 : 1;
            } else if (!released) {
                release = 0;
            } else if (next_sonorant) {
                int after_s = (prev == PH_S) && !(ph[i].flags & PF_WSTART);
                int stressed = (ph[i + 1].stress >= 1) || (ph[i].flags & PF_WSTART);
                if (after_s)
                    vot = 5;
                else if (stressed)
                    vot = 45u + 10u * place;         /* p 45, t 55, k 65 ms */
                else
                    vot = 20;
                vot = vot * 100 / pl->speed_pct;
                release = 2 + (vot > 10 ? ms_to_frames(vot - 10) : 0);
            } else {
                release = 1 + (next == PH_SIL ? 2 : 0);
            }
            if (at_start)
                closure = ms_to_frames(voiced ? 30 : 20);   /* silence before it hides the rest */
            else
                closure = fr > release + MIN_CLOSURE_FRAMES ? fr - release : MIN_CLOSURE_FRAMES;

            add_seg(pl, voiced ? SG_VOICED | SG_BAR : SG_SILENT, closure);
            if (voiced) {
                add_seg(pl, SG_VOICED | SG_NOISE, release);
            } else if (!released) {
                ;
            } else if (next_sonorant) {
                add_seg(pl, SG_NOISE, 2);
                if (vot > 10) {
                    add_seg(pl, SG_BREATH, ms_to_frames(vot - 10));
                }
            } else {
                /* word-final or pre-consonantal: weak release */
                add_seg(pl, SG_NOISE, 1);
                if (next == PH_SIL) {
                    add_seg(pl, SG_BREATH, 2);
                }
            }
        } else if (inf->cls & PC_AFFR) {
            int voiced = (inf->cls & PH_VOICED) != 0;
            unsigned closure = ms_to_frames(at_start ? 20 : (voiced ? 40 : 50));
            if (closure >= fr)
                closure = fr / 2;
            add_seg(pl, voiced ? SG_VOICED | SG_BAR : SG_SILENT, closure);
            add_seg(pl, voiced ? SG_VOICED | SG_NOISE : SG_NOISE, fr - closure);
        } else {
            /* fricatives, nasals, liquids, glides */
            add_seg(pl, id[i] == PH_HH ? SG_BREATH
                    : ((inf->cls & PH_VOICED) ? SG_VOICED : 0u) | ((inf->cls & PC_FRIC) ? SG_NOISE : 0u), fr);
        }
#ifndef HOLLY_EMBEDDED
        if (forced)
            fit_frames(pl, vseg[i], fr ? fr : 1u);
        row_done(pl, id[i], ph[i].stress, ph[i].flags, pl->nframes - pl->seg[vseg[i]].start, pause_after, pl->ctx[i]);
        if (pause_after) {
            note_row(pl, PH_SIL, 0, 0);
            add_seg(pl, SG_SILENT, pause_after);
        }
#endif
    }
    tend = pl->nframes;
    note_row(pl, PH_SIL, 0, 0);
#ifndef HOLLY_EMBEDDED
    {
        unsigned pause, rule = ms_to_frames(tone == TONE_MINOR ? PAUSE_MINOR_MS : tone == TONE_CONTINUE ? PAUSE_CONT_MS : PAUSE_END_MS);
        unsigned fr1 = row_frames(pl, rule, &pause);
        add_seg(pl, SG_SILENT, fr1);
        row_done(pl, PH_SIL, tone, 0, pl->seg[pl->nseg - 1].dur, 0, 0);   /* the closing row carries the phrase's tone */
    }
#else
    add_seg(pl, SG_SILENT, ms_to_frames(tone == TONE_MINOR ? PAUSE_MINOR_MS : tone == TONE_CONTINUE ? PAUSE_CONT_MS : PAUSE_END_MS));
#endif

    /* ---- pitch: one target per vowel, at its middle, from the tree; the
     * end of the phrase goes to the value its tone calls for.  The features
     * are those the tree was grown on. */
    {
        unsigned total_vowels = 0, total_content = 0, vowels_seen = 0, content_seen = 0, ws = 0, last_frame = 0;
        int last_target = 0;
        for (i = 0; i < n; i++) {
            if (is_vowel(id[i]))
                total_vowels++;
            if (i == 0 || (ph[i].flags & PF_WSTART)) {
                unsigned k = i;
                int content = 0;
                do {
                    if (ph[k].stress == 2)
                        content = 1;
                    k++;
                } while (k < n && !(ph[k].flags & PF_WSTART));
                if (content && !(ph[i].flags & PF_FUNC))
                    total_content++;
            }
        }
        while (ws < n) {
            unsigned we = ws + 1, word_vowels = 0, in_word = 0, k;
            int content = 0;
            while (we < n && !(ph[we].flags & PF_WSTART))
                we++;
            for (k = ws; k < we; k++) {
                if (is_vowel(id[k]))
                    word_vowels++;
                if (ph[k].stress == 2)
                    content = 1;
            }
            content = content && !(ph[ws].flags & PF_FUNC);
            for (k = ws; k < we; k++) {
                uint8_t feature[PT_FEATURES];
                const seg_t *vs;
                unsigned mid, vdur;
                int target;
                if (!is_vowel(id[k]))
                    continue;
                feature[PT_STRESS] = ph[k].stress;
                feature[PT_FUNCTION] = (ph[k].flags & PF_FUNC) != 0;
                feature[PT_GIVEN] = (ph[k].flags & PF_GIVEN) != 0;
                feature[PT_VOWELS_BEFORE] = capped(vowels_seen);
                feature[PT_VOWELS_AFTER] = capped(total_vowels - 1u - vowels_seen);
                feature[PT_WORD_VOWELS] = capped(word_vowels);
                feature[PT_VOWELS_LEFT_IN_WORD] = capped(word_vowels - 1u - in_word);
                feature[PT_CONTENT_BEFORE] = capped(content_seen);
                feature[PT_CONTENT_AFTER] = capped(total_content - content_seen - (content ? 1u : 0u));
                feature[PT_QUESTION] = (tone == TONE_QUESTION);
                feature[PT_CONTINUES] = (tone == TONE_CONTINUE || tone == TONE_MINOR);
                target = pitch_target(feature);
                if ((ph[k].flags & PF_EMPH) && ph[k].stress == 2)
                    target += EMPHASIS_QUARTERS;
                else if (tone == TONE_EXCLAIM && target > 0)
                    target += target / 2;
                vs = &pl->seg[vseg[k]];
                vdur = vs->dur;
                if (ph_info[id[k]].cls & PC_DIPH)
                    vdur += pl->seg[vseg[k] + 1].dur;
                mid = vs->start + vdur / 2u;
                if (pl->nf0 == 0)
                    add_f0_rel(pl, 0, target);          /* level lead-in to the first vowel */
                add_f0_rel(pl, mid, target);
                last_target = target;
                last_frame = mid;
                vowels_seen++;
                in_word++;
            }
            if (content)
                content_seen++;
            ws = we;
        }
        if (pl->nf0 == 0)
            add_f0_rel(pl, 0, 0);
        if (tone == TONE_MINOR)
            add_f0_rel(pl, tend > last_frame ? tend : last_frame + 1u, last_target);
        else
            add_f0(pl, tend > last_frame ? tend : last_frame + 1u,
                   tone == TONE_QUESTION ? PP(F0_QUEST_HI) : tone == TONE_CONTINUE ? PP(F0_CONT_END) : PP(F0_FINAL_LO));
    }
    pl->row[pl->nrow].start = (uint16_t)pl->nframes;     /* sentinel: where the last row ends */
    return pl->nframes;
}

/* The pitch contour at frame k, Hz: straight lines in semitones between its points. */
static float contour_hz(const plan_t *pl, unsigned *cursor, unsigned k)
{
    unsigned c = *cursor;
    float st;
    while (c + 1 < pl->nf0 && pl->f0pt[c + 1].frame <= k)
        c++;
    *cursor = c;
    if (c + 1 < pl->nf0) {
        const f0pt_t *a = &pl->f0pt[c], *b = &pl->f0pt[c + 1];
        st = (float)a->st + ((float)b->st - (float)a->st) * (float)(k - a->frame) / (float)(b->frame - a->frame);
    } else {
        st = (float)pl->f0pt[pl->nf0 - 1].st;
    }
    st = MV_PITCH_CENTRE + (st - MV_PITCH_CENTRE) * MV_PITCH_RANGE;
    return (float)F0_MIN * dsp_exp2(st * (1.0f / 48.0f));
}

/* ---- movement tables ---------------------------------------------------
 * The controls of every frame come from tables fitted through the
 * synthesiser to recordings.
 * A phoneme has MV_KNOTS points along it: the first depends on the phoneme
 * before, the last on the one after, the rest on its stress.  All of them
 * shift with its length, its word flags, its place in the phrase and the
 * pitch.  The arithmetic is the fit's own. */
#define LOG2_E 1.44269504f
#define LN_2   0.69314718f
#define MV_START_OFFSET 6.0f        /* these four are the fit's own constants */
#define MV_TYPICAL_LENGTH 0.55f
#define MV_LENGTH_SCALE 4.0f
#define MV_FRAMES_PER_FITTED 2.0f   /* the tables were fitted on 10 ms frames */
#define MV_SOFTPLUS_LINEAR 20.0f    /* beyond this log(1 + e^x) is x to float precision */

static float mv_sigmoid(float x)
{
    return 1.0f / (1.0f + dsp_exp2(-x * LOG2_E));
}

static float mv_softplus(float x)
{
    return x > MV_SOFTPLUS_LINEAR ? x : dsp_log2(1.0f + dsp_exp2(x * LOG2_E)) * LN_2;
}

/* One value, and its control's running mean brought up to date. */
static int mv_value(unsigned *at, unsigned *mean)
{
    unsigned guide = (3u * *mean) >> (MV_SETTLE + 2u), places = 0, u = 0;
    for (; guide; guide >>= 1)
        places++;
    while (take_bits(mv_bits, at, 1))
        u++;
    u = u << places | take_bits(mv_bits, at, places);
    *mean += u - (*mean >> MV_SETTLE);
    return (u & 1u) ? -(int)((u + 1u) >> 1) : (int)(u >> 1);
}

/* A phoneme's rows for the stress and neighbours it has here.  The code of a value depends on those before it, so
 * the stream is read through from the phoneme's start; it is read once for each phoneme spoken. */
static void mv_read(mv_rows_t *m, unsigned ph, unsigned stress, unsigned before, unsigned after)
{
    static const uint8_t rows[MV_TABLES] = { 1, 1, MV_CIRCUMSTANCES, MV_STRESS_LEVELS * (MV_KNOTS - 2u), PH_TABLED, PH_TABLED };
    unsigned at = 8u * mv_start[ph], t, r, c;
    for (t = 0; t < MV_TABLES; t++) {
        unsigned mean[MV_CONTROLS];
        for (c = 0; c < MV_CONTROLS; c++)
            mean[c] = 1u << mv_first_mean[t][c];
        for (r = 0; r < rows[t]; r++) {
            int16_t unwanted[MV_CONTROLS], *to = unwanted;
            unsigned some = take_bits(mv_bits, &at, 1);
            if (t == MV_BASE)
                to = m->base;
            else if (t == MV_PITCH)
                to = m->pitch;
            else if (t == MV_CIRCUMSTANCE)
                to = m->circumstance[r];
            else if (t == MV_INNER && r / (MV_KNOTS - 2u) == stress)
                to = m->knot[1u + r % (MV_KNOTS - 2u)];
            else if (t == MV_ONSET && r == before)
                to = m->knot[0];
            else if (t == MV_OFFSET && r == after)
                to = m->knot[MV_KNOTS - 1u];
            for (c = 0; c < MV_CONTROLS; c++)
                to[c] = (int16_t)((some ? mv_value(&at, &mean[c]) : 0) + (t == MV_BASE ? mv_base_middle[c] : 0));
        }
    }
}

/* The tables' controls for frame k (clamped to the phrase), before averaging. */
static void mv_frame(plan_t *pl, unsigned *cursor, unsigned k, float pitch, float *out)
{
    unsigned r = *cursor, c, i, low, ph, before, after, stress, frames;
    const row_t *row;
    const mv_rows_t *m = &pl->rows;
    float along, mix, seen[MV_CIRCUMSTANCES];

    if (k >= pl->nframes)
        k = pl->nframes - 1u;
    while (r > 0 && pl->row[r].start > k)
        r--;
    while (r + 1 < pl->nrow && pl->row[r + 1].start <= k)
        r++;
    *cursor = r;
    row = &pl->row[r];
    ph = row->ph;
    stress = row->stress < MV_STRESS_LEVELS ? row->stress : MV_STRESS_LEVELS - 1u;
    frames = (unsigned)pl->row[r + 1].start - row->start;
    if (frames == 0)
        frames = 1;
    /* The gap between two words of a phrase takes no time here, and a gap of no time was no silence to the
     * fit: the neighbour is the next word's phoneme. */
    before = r == 0 ? PH_SIL : pl->row[r - 1].ph;
    after = r + 1 >= pl->nrow ? PH_SIL : pl->row[r + 1].ph;

    if (pl->rows_of != r) {
        mv_read(&pl->rows, ph, stress, before, after);
        pl->rows_of = r;
    }

    along = ((float)(k - row->start) + 0.5f) / (float)frames * (float)(MV_KNOTS - 1u);
    low = (unsigned)along;
    if (low > MV_KNOTS - 2u)
        low = MV_KNOTS - 2u;
    mix = along - (float)low;

    seen[0] = dsp_log2(1.0f + (float)frames / MV_FRAMES_PER_FITTED) * LN_2 / MV_LENGTH_SCALE - MV_TYPICAL_LENGTH;
    for (i = 0; i < MV_FLAG_BITS; i++)
        seen[1u + i] = (float)((row->flags >> i) & 1u);
    seen[1u + MV_FLAG_BITS] = (float)row->token / (float)(pl->ntoken ? pl->ntoken : 1u);

    for (c = 0; c < MV_CONTROLS; c++) {
        float knot[2], raw;
        for (i = 0; i < 2; i++) {
            unsigned j = low + i;
            knot[i] = (float)m->knot[j][c] * (j == 0 ? mv_onset_step : j == MV_KNOTS - 1u ? mv_offset_step : MV_STEP);
        }
        raw = (float)m->base[c] * MV_STEP + knot[0] + (knot[1] - knot[0]) * mix + pitch * (float)m->pitch[c] * MV_STEP;
        for (i = 0; i < MV_CIRCUMSTANCES; i++)
            raw += seen[i] * (float)m->circumstance[i][c] * MV_STEP;
        out[c] = c < MV_FILTERS ? (float)mv_low[c] + (float)(mv_high[c] - mv_low[c]) * mv_sigmoid(raw + MV_START_OFFSET) : mv_softplus(raw);
    }
}

/* Frame k's controls: the tables' values averaged over a raised cosine, as
 * they were when fitted (7 frames for the filters, 3 for the amplitudes). */
static void mv_controls(plan_t *pl, unsigned k, float *out)
{
    static const float wide[2 * MV_REACH + 1] = { 0.03661165f, 0.125f, 0.21338835f, 0.25f, 0.21338835f, 0.125f, 0.03661165f };
    static const float narrow[2 * MV_REACH + 1] = { 0.0f, 0.0f, 0.25f, 0.5f, 0.25f, 0.0f, 0.0f };
    unsigned c, j;
    while (pl->ahead_next <= k + MV_REACH) {
        /* The frame's own pitch, not the one being spoken MV_REACH frames earlier.  It is the contour's:
         * the few percent a consonant nudges the pitch by is below what the tables' pitch terms resolve. */
        unsigned at = pl->ahead_next < pl->nframes ? pl->ahead_next : pl->nframes - 1u;
        float hz = contour_hz(pl, &pl->ahead_f0, at);
#ifndef HOLLY_EMBEDDED
        {
            unsigned forced = pl->frame_pos + (at - k);
            if (pl->force_f0 && forced < pl->force_f0_n && pl->force_f0[forced] > 0.0f)
                hz = pl->force_f0[forced];
        }
#endif
        mv_frame(pl, &pl->cur_row, pl->ahead_next, (dsp_log2(hz) * LN_2 - MV_PITCH_MEAN) / MV_PITCH_SPREAD,
                 pl->ahead[pl->ahead_next % (2 * MV_REACH + 1)]);
        pl->ahead_next++;
    }
    for (c = 0; c < MV_CONTROLS; c++) {
        const float *w = c < MV_FILTERS ? wide : narrow;
        float sum = 0.0f;
        for (j = 0; j < 2 * MV_REACH + 1; j++) {
            unsigned at = k + j >= MV_REACH ? k + j - MV_REACH : 0u;    /* before the phrase: its first frame again */
            sum += w[j] * pl->ahead[at % (2 * MV_REACH + 1)][c];
        }
        out[c] = sum;
    }
}

void plan_frame(plan_t *pl, unsigned k, frame_t *f)
{
    unsigned sound;
    float f0;
#ifndef HOLLY_EMBEDDED
    float table_hz;     /* the pitch this frame's table lookup should have had: for the parity check */
#endif

    while (pl->cur_seg + 1 < pl->nseg && pl->seg[pl->cur_seg].start + pl->seg[pl->cur_seg].dur <= k) {
        sound = pl->seg[pl->cur_seg++].sound;
        /* a voiceless obstruent raises the F0 of the following voiced onset;
         * a glottal stop release is creaky: F0 starts low */
        if (sound & SG_GLOTTAL)
            pl->perturb = Q_CREAK;
        else if (!(sound & SG_VOICED) && (sound & (SG_NOISE | SG_BREATH)))
            pl->perturb = 0.05f;
    }
    sound = pl->seg[pl->cur_seg].sound;

    f0 = contour_hz(pl, &pl->cur_f0, k);
#ifndef HOLLY_EMBEDDED
    table_hz = pl->force_f0 && pl->frame_pos < pl->force_f0_n && pl->force_f0[pl->frame_pos] > 0.0f ? pl->force_f0[pl->frame_pos] : f0;
#endif
    /* micro-prosody: voiced obstruents lower F0, voiceless ones raise the
     * onset of the next voiced segment (decaying over ~40 ms) */
    if ((sound & SG_VOICED) && (sound & (SG_NOISE | SG_BAR)))
        f0 *= 0.96f;
    if (sound & SG_VOICED) {
        f0 *= 1.0f + pl->perturb;
        pl->perturb *= 0.85f;
    }
#ifndef HOLLY_EMBEDDED
    if (pl->force_f0) {
        if (pl->frame_pos < pl->force_f0_n && pl->force_f0[pl->frame_pos] > 0.0f)
            f0 = pl->force_f0[pl->frame_pos];
        pl->frame_pos++;
    }
#endif
    f->f0 = f0;

    {
        float v[MV_CONTROLS];
        mv_controls(pl, k, v);
#ifndef HOLLY_EMBEDDED
        if (pl->table_hook)
            pl->table_hook(pl->table_user, pl, k, table_hz, v);
#endif
        f->f1 = v[0];
        f->f2 = v[1];
        f->f3 = v[2];
        f->f4 = v[3];
        /* fitting to the average of many pronunciations widens the resonances and leaks noise into vowels: undo both */
        f->b1 = v[4] * MV_SHARPEN > MV_B1_FLOOR ? v[4] * MV_SHARPEN : MV_B1_FLOOR;
        f->b2 = v[5] * MV_SHARPEN > MV_B2_FLOOR ? v[5] * MV_SHARPEN : MV_B2_FLOOR;
        f->b3 = v[6] * MV_SHARPEN > MV_B3_FLOOR ? v[6] * MV_SHARPEN : MV_B3_FLOOR;
        f->ff = v[7];
        f->bf = v[8];
        f->fnz = v[9];
        f->tilt = v[10];
        f->av = v[11] < 1.0f ? v[11] : 1.0f;    /* softplus has no top, and full scale is the synthesiser's */
        f->ah = v[12] < 1.0f ? v[12] : 1.0f;
        {
            /* frication gives way to voicing over a range of av, not at one value: a hard switch made a 10 dB
             * step whenever av crossed it, and av hovers there in voiced fricatives */
            float voiced = (v[11] - MV_VOICED_FROM) / (MV_VOICED_BY - MV_VOICED_FROM);
            voiced = voiced < 0.0f ? 0.0f : voiced > 1.0f ? 1.0f : voiced;
            f->af = v[13] * (1.0f + (MV_VOICED_FRICATION - 1.0f) * voiced);
        }
        /* The fit fills a reader's treble with frication noise wherever it may, heard as hiss through the vowels
         * and in the pauses: only a sound that has frication keeps it, and a pause is silent. */
        if (!(sound & SG_NOISE))
            f->af = 0.0f;
        if (sound == SG_SILENT)
            f->av = f->ah = f->af = 0.0f;
    }
}
