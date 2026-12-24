/*
 * main.c - host command-line interface.
 *
 *   holly --text "Hello." --wav out.wav
 *   holly --phonemes "HH AX0 L OW1 ." --wav out.wav
 *   options: --rate HZ (default 24000), --speed PCT, --pitch PCT,
 *            --raw (write headerless s16le to the --wav path), --stdin
 *   analysis: --rows FILE and --frames FILE report what was
 *            planned; --force FILE and --f0 FILE impose measured timing
 *            and pitch; --formants FILE imposes measured formants;
 *            --tables FILE overrides table entries.
 */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/holly.h"
#include "prosody.h"
#include "synth.h"
#include "wav.h"
#include "text.h"
#include "phonemes.h"

#define HOLLY_VERSION "1.0.1"
#define DEFAULT_RATE 24000u     /* the rate the voice was fitted at */
#ifdef _WIN32
#define NULL_DEVICE "NUL"
#else
#define NULL_DEVICE "/dev/null"
#endif

/* --rows FILE: one line per planned phoneme or phrase-edge pause:
 * name, stress (for a phrase's closing pause: its tone), flags, duration ms,
 * pause after it ms, duration factor bits. */
static void dump_row(void *user, unsigned ph, unsigned stress, unsigned flags, unsigned frames, unsigned pause_frames,
                     unsigned ctx)
{
    fprintf((FILE *)user, "%s %u %u %u %u %u\n", ph_name[ph], stress, flags, frames * FRAME_MS, pause_frames * FRAME_MS, ctx);
}

/* --controls FILE: per phrase a line "P rows tokens frames" and its rows
 * "R phoneme stress flags start"; then per frame "V frame hz ...": the frame's own pitch and its controls as the
 * tables gave them. */
static void dump_controls(void *user, const plan_t *pl, unsigned k, float hz, const float *v)
{
    FILE *fp = (FILE *)user;
    unsigned i;
    if (k == 0) {
        fprintf(fp, "P %u %u %u\n", pl->nrow, pl->ntoken, pl->nframes);
        for (i = 0; i < pl->nrow; i++)
            fprintf(fp, "R %u %u %u %u\n", pl->row[i].ph, pl->row[i].stress, pl->row[i].flags, pl->row[i].start);
    }
    fprintf(fp, "V %u %.6f", k, (double)hz);
    for (i = 0; i < MV_CONTROLS; i++)
        fprintf(fp, " %.6f", (double)v[i]);
    fputc('\n', fp);
}

/* --frames FILE: one line per 5 ms control frame. */
static FILE *frames_fp;
static const float *copy_tracks;    /* --formants: F1 F2 F3 per frame, 0 = keep the engine's */
static unsigned copy_frames, copy_pos;

/* --formants FILE (copy synthesis): the measured formants of a recording
 * replace the planned ones frame by frame, so that what remains wrong is
 * what the synthesiser cannot do rather than what the tables say. */
static void on_frame(void *user, frame_t *f, unsigned sound)
{
    (void)user;
    if (copy_tracks && copy_pos < copy_frames) {
        const float *c = copy_tracks + 3u * copy_pos;
        if (c[0] > 0.0f) f->f1 = c[0];
        if (c[1] > 0.0f) f->f2 = c[1];
        if (c[2] > 0.0f) f->f3 = c[2];
    }
    copy_pos++;
    if (frames_fp)
        fprintf(frames_fp, "%u %.1f %.4f %.4f %.4f %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f\n", sound,
                (double)f->f0, (double)f->av, (double)f->ah, (double)f->af, (double)f->f1, (double)f->f2, (double)f->f3,
                (double)f->f4, (double)f->b1, (double)f->b2, (double)f->b3, (double)f->ff, (double)f->bf, (double)f->fnz,
                (double)f->tilt);
}

/* Upper bounds on the analysis input files: ten minutes of speech. */
#define MAX_FORCE_ROWS   16384u
#define MAX_FORCE_FRAMES 120000u

/* --force FILE: "duration_ms pause_ms" per row, in --rows order. */
static uint16_t *read_force(const char *path, unsigned *rows)
{
    FILE *fp = fopen(path, "r");
    uint16_t *v = (uint16_t *)malloc(2u * MAX_FORCE_ROWS * sizeof *v);
    unsigned n = 0, d, pz;
    if (!fp || !v) { perror(path); exit(1); }
    while (n < MAX_FORCE_ROWS && fscanf(fp, "%u %u", &d, &pz) == 2) {
        v[2 * n] = (uint16_t)(d > 60000u ? 60000u : d);
        v[2 * n + 1] = (uint16_t)(pz > 60000u ? 60000u : pz);
        n++;
    }
    fclose(fp);
    *rows = n;
    return v;
}

/* --f0 FILE: Hz per control frame of the whole utterance, 0 = rule value. */
static float *read_f0(const char *path, unsigned *count)
{
    FILE *fp = fopen(path, "r");
    float *v = (float *)malloc(MAX_FORCE_FRAMES * sizeof *v);
    unsigned n = 0;
    float x;
    if (!fp || !v) { perror(path); exit(1); }
    while (n < MAX_FORCE_FRAMES && fscanf(fp, "%f", &x) == 1)
        v[n++] = (x > 40.0f && x < 500.0f) ? x : 0.0f;
    fclose(fp);
    *count = n;
    return v;
}

static const float *read_formants(const char *path, unsigned *count)
{
    FILE *fp = fopen(path, "r");
    float *v = (float *)malloc(3u * MAX_FORCE_FRAMES * sizeof *v);
    unsigned n = 0;
    float a, b, c;
    if (!fp || !v) { perror(path); exit(1); }
    while (n < MAX_FORCE_FRAMES && fscanf(fp, "%f %f %f", &a, &b, &c) == 3) {
        /* the renderer's resonators are stable for any frequency below half the sample rate; these bounds keep a
         * mistaken measurement from being rendered as a formant */
        v[3 * n] = (a > 150.0f && a < 1200.0f) ? a : 0.0f;
        v[3 * n + 1] = (b > 400.0f && b < 3000.0f) ? b : 0.0f;
        v[3 * n + 2] = (c > 1200.0f && c < 4000.0f) ? c : 0.0f;
        n++;
    }
    fclose(fp);
    *count = n;
    return v;
}

/* --tables FILE: "ph INDEX DUR MINDUR" a phoneme's durations, "df INDEX PERCENT" a
 * duration factor, "pp INDEX VALUE" a pitch parameter. */
static void read_tables(const char *path)
{
    FILE *fp = fopen(path, "r");
    char kind[4];
    unsigned idx;
    if (!fp) { perror(path); exit(1); }
    while (fscanf(fp, "%3s %u", kind, &idx) == 2) {
        if (!strcmp(kind, "ph") && idx < PH_COUNT) {
            unsigned d, m;
            if (fscanf(fp, "%u %u", &d, &m) != 2) { fprintf(stderr, "%s: short ph line\n", path); exit(1); }
            ph_info[idx].dur = (uint8_t)d;
            ph_info[idx].mindur = (uint8_t)m;
        } else if ((!strcmp(kind, "df") && idx < DF_COUNT) || (!strcmp(kind, "pp") && idx < PP_COUNT)) {
            unsigned x;
            if (fscanf(fp, "%u", &x) != 1 || x > 255u) { fprintf(stderr, "%s: bad %s line\n", path, kind); exit(1); }
            (kind[0] == 'd' ? dur_factor : prosody_param)[idx] = (uint8_t)x;
        } else {
            fprintf(stderr, "%s: bad line %s %u\n", path, kind, idx);
            exit(1);
        }
    }
    fclose(fp);
}

/* --print-tables: every fittable table entry in the --tables format. */
static void print_tables(void)
{
    unsigned i;
    for (i = 0; i < PH_COUNT; i++)
        printf("ph %u %u %u %s\n", i, ph_info[i].dur, ph_info[i].mindur, ph_name[i]);
    for (i = 0; i < DF_COUNT; i++)
        printf("df %u %u\n", i, dur_factor[i]);
    for (i = 0; i < PP_COUNT; i++)
        printf("pp %u %u\n", i, prosody_param[i]);
}

/* --dump: print each phrase's phonemes (planner input) to stdout */
static void dump_phrase(void *user, const phone_t *ph, unsigned n, unsigned tone)
{
    unsigned i;
    (void)user;
    for (i = 0; i < n; i++) {
        if (i && (ph[i].flags & PF_WSTART))
            fputs("- ", stdout);
        fputs(ph_name[ph[i].ph], stdout);
        if (ph_info[ph[i].ph].cls & PC_VOWEL)
            putchar(ph[i].stress == 2 ? '1' : ph[i].stress == 1 ? '2' : '0');
        if (ph[i].flags & PF_EMPH)
            putchar('!');
        putchar(' ');
    }
    puts(tone == TONE_QUESTION ? "?" : tone == TONE_EXCLAIM ? "!" : tone == TONE_CONTINUE ? "," : ".");
}

static void on_pcm(void *user, const int16_t *pcm, unsigned count)
{
    wav_write((wav_t *)user, pcm, count);
}

/* A whole decimal number and nothing else; 0 when the text is anything
 * other than that (atoi would read "16k" as 16 and "x" as 0). */
static int parse_unsigned(const char *text, unsigned *value)
{
    char *end;
    unsigned long v;
    errno = 0;
    v = strtoul(text, &end, 10);
    if (end == text || *end || errno || v > UINT_MAX || text[0] == '-')
        return 0;
    *value = (unsigned)v;
    return 1;
}

/* An output file of the analysis options, or the program ends: nothing has
 * been synthesised yet when these are opened. */
static FILE *open_output(const char *path)
{
    FILE *fp = fopen(path, "w");
    if (!fp) { perror(path); exit(1); }
    return fp;
}

/* --voice oq=0.62,rq=0.04,tilt=1.0,breath=-28,bw=1.0
 * Each key with the range the renderer's arithmetic stays finite and
 * meaningful in: it divides by oq and rq, and oq + rq must leave part of the
 * cycle closed. */
static int set_voice(synth_t *synth, const char *v)
{
    const struct { const char *key; float *value; float low, high; } keys[] = {
        { "oq", &synth->v_oq, 0.2f, 0.8f },           /* open quotient, fraction of the cycle */
        { "rq", &synth->v_rq, 0.01f, 0.2f },          /* return phase, fraction of the cycle */
        { "tilt", &synth->v_tilt, 0.1f, 10.0f },      /* multiplier on the tilt cutoff */
        { "breath", &synth->v_breath_db, -80.0f, 0.0f }, /* dB re voicing */
        { "bw", &synth->v_bw_scale, 0.25f, 4.0f },    /* multiplier on B1..B3 */
        { "shelf", &synth->v_shelf, 0.0f, 1.0f },     /* fraction of the low band removed */
    };
    while (*v) {
        char key[16];
        char *end;
        unsigned k = 0, i;
        float val;
        while (*v && *v != '=' && k + 1 < sizeof key) key[k++] = *v++;
        key[k] = 0;
        if (*v != '=') { fprintf(stderr, "--voice: %s has no value\n", key); return 0; }
        v++;
        val = strtof(v, &end);
        for (i = 0; i < sizeof keys / sizeof keys[0] && strcmp(key, keys[i].key); i++)
            ;
        if (i == sizeof keys / sizeof keys[0]) { fprintf(stderr, "unknown --voice key %s\n", key); return 0; }
        /* written so that a NaN fails the test */
        if (end == v || (*end && *end != ',') || !(val >= keys[i].low && val <= keys[i].high)) {
            fprintf(stderr, "--voice %s: want a number from %g to %g\n", key, (double)keys[i].low, (double)keys[i].high);
            return 0;
        }
        *keys[i].value = val;
        v = *end ? end + 1 : end;
    }
    return 1;
}

static void usage(FILE *to)
{
    fputs("usage: holly (--text TEXT | --phonemes PHONES | --stdin) --wav FILE\n"
          "       [--rate HZ (default 24000)] [--speed PCT] [--pitch PCT] [--raw] [--dump]\n"
          "       ablations: [--no-flutter] [--no-breath]\n"
          "       [--voice oq=,rq=,tilt=,breath=,bw=,shelf=]\n"
          "       holly --help | --version\n", to);
}

int main(int argc, char **argv)
{
    static holly_t engine;
    const char *text = 0, *phones = 0, *out = 0;
    unsigned rate = DEFAULT_RATE, speed = 100, pitch = 100, raw = 0, use_stdin = 0, dump = 0;
    const char *voice = 0;
    int flutter = 1, breath = 1;
    const char *rows = 0, *frames = 0, *force = 0, *f0file = 0, *tables = 0, *formants = 0, *controls = 0;
    FILE *rows_fp = 0;
    char *stdin_buf = 0;
    wav_t wav;
    int i;

    for (i = 1; i < argc; i++) {
        unsigned *number = 0;
        const char *number_text = 0;
        if (!strcmp(argv[i], "--help")) { usage(stdout); return 0; }
        if (!strcmp(argv[i], "--version")) { puts("holly " HOLLY_VERSION); return 0; }
        if (!strcmp(argv[i], "--text") && i + 1 < argc) text = argv[++i];
        else if (!strcmp(argv[i], "--phonemes") && i + 1 < argc) phones = argv[++i];
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--rate") && i + 1 < argc) number = &rate, number_text = argv[++i];
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) number = &speed, number_text = argv[++i];
        else if (!strcmp(argv[i], "--pitch") && i + 1 < argc) number = &pitch, number_text = argv[++i];
        else if (!strcmp(argv[i], "--raw")) raw = 1;
        else if (!strcmp(argv[i], "--stdin")) use_stdin = 1;
        else if (!strcmp(argv[i], "--dump")) dump = 1;
        else if (!strcmp(argv[i], "--rows") && i + 1 < argc) rows = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = argv[++i];
        else if (!strcmp(argv[i], "--controls") && i + 1 < argc) controls = argv[++i];
        else if (!strcmp(argv[i], "--force") && i + 1 < argc) force = argv[++i];
        else if (!strcmp(argv[i], "--f0") && i + 1 < argc) f0file = argv[++i];
        else if (!strcmp(argv[i], "--tables") && i + 1 < argc) tables = argv[++i];
        else if (!strcmp(argv[i], "--formants") && i + 1 < argc) formants = argv[++i];
        else if (!strcmp(argv[i], "--print-tables")) { print_tables(); return 0; }
        else if (!strcmp(argv[i], "--no-flutter")) flutter = 0;
        else if (!strcmp(argv[i], "--no-breath")) breath = 0;
        else if (!strcmp(argv[i], "--voice") && i + 1 < argc) voice = argv[++i];
        else { usage(stderr); return 2; }
        if (number && !parse_unsigned(number_text, number)) { usage(stderr); return 2; }
    }
    if ((!out && !dump) || (!text && !phones && !use_stdin) || holly_init(&engine, rate) != 0) {
        usage(stderr);
        return 2;
    }
    engine.synth.opt_flutter = flutter;
    engine.synth.opt_breath = breath;
    if (voice && !set_voice(&engine.synth, voice))
        return 2;
    holly_set_speed(&engine, speed);
    holly_set_pitch(&engine, pitch);
    if (dump)
        engine.phrase_hook = dump_phrase;
    if (tables)
        read_tables(tables);
    if (rows) {
        rows_fp = open_output(rows);
        engine.plan.row_hook = dump_row;
        engine.plan.row_user = rows_fp;
    }
    if (frames)
        frames_fp = open_output(frames);
    if (controls) {
        engine.plan.table_hook = dump_controls;
        engine.plan.table_user = open_output(controls);
    }
    if (formants)
        copy_tracks = read_formants(formants, &copy_frames);
    if (frames || formants)
        engine.frame_hook = on_frame;
    if (force)
        engine.plan.force_ms = read_force(force, &engine.plan.force_rows);
    if (f0file)
        engine.plan.force_f0 = read_f0(f0file, &engine.plan.force_f0_n);
    if (use_stdin) {
        size_t cap = 65536, len = 0, n;
        stdin_buf = (char *)malloc(cap);
        if (!stdin_buf)
            return 1;
        while ((n = fread(stdin_buf + len, 1, cap - len - 1, stdin)) > 0) {
            len += n;
            if (len + 1 >= cap) {
                char *nb;
                cap *= 2;
                nb = (char *)realloc(stdin_buf, cap);
                if (!nb) { free(stdin_buf); return 1; }
                stdin_buf = nb;
            }
        }
        stdin_buf[len] = 0;
        text = stdin_buf;
    }
    if (!out)
        out = NULL_DEVICE;
    if (wav_open(&wav, out, rate) != 0) {
        perror(out);
        free(stdin_buf);
        return 1;
    }
    if (raw) {
        /* rewind over the header: raw mode writes samples only */
        fclose(wav.fp);
        wav.fp = fopen(out, "wb");
        if (!wav.fp) { perror(out); free(stdin_buf); return 1; }
    }
    if (phones) {
        unsigned bad = 0;
        holly_speak_phonemes(&engine, phones, on_pcm, &wav, &bad);
        if (bad)
            fprintf(stderr, "warning: %u unknown phoneme token(s) ignored\n", bad);
    } else {
        holly_speak_text(&engine, text, on_pcm, &wav);
    }
    if (rows_fp)
        fclose(rows_fp);
    if (frames_fp)
        fclose(frames_fp);
    if (controls)
        fclose((FILE *)engine.plan.table_user);
    if (raw) {
        int rc = fclose(wav.fp);
        free(stdin_buf);
        return rc ? 1 : 0;
    }
    if (wav_close(&wav) != 0) {
        perror(out);
        free(stdin_buf);
        return 1;
    }
    free(stdin_buf);
    return 0;
}
