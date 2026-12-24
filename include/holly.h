/*
 * holly.h - public API of Holly, a small British English text-to-speech engine.
 *
 * Usage:
 *   holly_t t;                       (static or stack; no heap is used)
 *   if (holly_init(&t, 24000) != 0) ...   (sample rate out of range)
 *   holly_speak_text(&t, "Hello.", my_pcm_callback, user);
 *
 * PCM is delivered to the callback in blocks of one control frame
 * (5 ms: 120 samples at 24 kHz), 16-bit signed mono.  Phrases are planned
 * one at a time, so working memory is bounded by the per-phrase buffers in
 * plan_t regardless of input length.  Input longer than one phrase buffer
 * (MAX_PHONES phonemes) is split at a word boundary, never truncated.
 */
#ifndef HOLLY_H
#define HOLLY_H

#include <stddef.h>
#include <stdint.h>
#include "holly_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sample rates holly_init() accepts.  The upper bound is what the PCM frame
 * buffer below holds; the lower is the lowest rate the voice was ever
 * rendered and listened to at (its upper formants sit above 4 kHz). */
#define HOLLY_RATE_MIN 8000u
#define HOLLY_RATE_MAX 48000u
#define HOLLY_PCM_FRAME_MAX (HOLLY_RATE_MAX * FRAME_MS / 1000u)   /* samples in one control frame */

typedef void (*holly_pcm_cb)(void *user, const int16_t *pcm, unsigned count);

typedef struct {
    synth_t synth;
    plan_t  plan;
    phone_t phones[MAX_PHONES];
    unsigned nphones;
    int16_t pcm[HOLLY_PCM_FRAME_MAX];
#ifndef HOLLY_EMBEDDED
    /* host diagnostics: called with each phrase before it is rendered */
    void (*phrase_hook)(void *user, const phone_t *ph, unsigned n, unsigned tone);
    void *hook_user;
    /* called with every control frame before it is rendered; may change it */
    void (*frame_hook)(void *user, frame_t *f, unsigned target);
    void *frame_user;
#endif
} holly_t;

/* Returns 0, or -1 and leaves *t untouched when sample_rate is outside
 * HOLLY_RATE_MIN..HOLLY_RATE_MAX; an engine that was refused must not be used. */
int  holly_init(holly_t *t, unsigned sample_rate);
void holly_reset(holly_t *t);
void holly_set_speed(holly_t *t, unsigned pct);   /* 50..200, 100 = normal */
void holly_set_pitch(holly_t *t, unsigned pct);   /* 50..200, 100 = normal */

/* Ordinary English text (ASCII), NUL-terminated.  Returns the number of
 * frames produced. */
unsigned holly_speak_text(holly_t *t, const char *text, holly_pcm_cb cb, void *user);
/* The same for text that is not terminated: speaks `length` bytes, or up to
 * a NUL if one comes first, and reads nothing beyond them. */
unsigned holly_speak_text_n(holly_t *t, const char *text, size_t length, holly_pcm_cb cb, void *user);

/* Phoneme input for renderer-only tests.  Tokens are separated by
 * whitespace: phoneme names from src/phonemes.h (IY, AE, OH, IA, T, ...)
 * with an optional stress digit on vowels (0, 1, 2: 1 = primary), "-" for a word
 * boundary, "," for a phrase break with continuation tone, "." "?" "!"
 * for a phrase end with statement / question / exclamation tone.
 * Unknown tokens are ignored and counted in *bad if bad is not NULL. */
unsigned holly_speak_phonemes(holly_t *t, const char *phonemes, holly_pcm_cb cb, void *user, unsigned *bad);

#ifdef __cplusplus
}
#endif

#endif
