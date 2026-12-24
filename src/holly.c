/*
 * holly.c - orchestration: phrase buffering, phoneme-string parsing, and
 * the plan -> frame -> PCM loop shared by both input modes.
 */
#include "../include/holly.h"
#include "prosody.h"
#include "synth.h"
#include "phonemes.h"
#include "text.h"

int holly_init(holly_t *t, unsigned sample_rate)
{
    /* the renderer divides a frame into sub-blocks and fills t->pcm with one
     * frame: a rate outside these bounds would divide by zero or overrun */
    if (sample_rate < HOLLY_RATE_MIN || sample_rate > HOLLY_RATE_MAX)
        return -1;
    synth_init(&t->synth, sample_rate);
    t->plan.speed_pct = 100;
    t->plan.pitch_pct = 100;
    t->nphones = 0;
#ifndef HOLLY_EMBEDDED
    t->phrase_hook = 0;
    t->hook_user = 0;
    t->frame_hook = 0;
    t->frame_user = 0;
    t->plan.force_ms = 0;
    t->plan.force_rows = t->plan.row_pos = 0;
    t->plan.force_f0 = 0;
    t->plan.force_f0_n = t->plan.frame_pos = 0;
    t->plan.row_hook = 0;
    t->plan.row_user = 0;
    t->plan.table_hook = 0;
    t->plan.table_user = 0;
#endif
    return 0;
}

void holly_reset(holly_t *t)
{
    synth_reset(&t->synth);
    t->nphones = 0;
}

void holly_set_speed(holly_t *t, unsigned pct)
{
    if (pct < 50) pct = 50;
    if (pct > 200) pct = 200;
    t->plan.speed_pct = pct;
}

void holly_set_pitch(holly_t *t, unsigned pct)
{
    if (pct < 50) pct = 50;
    if (pct > 200) pct = 200;
    t->plan.pitch_pct = pct;
}

/* Renders the buffered phrase and empties the buffer. */
unsigned holly_flush_phrase(holly_t *t, unsigned tone, holly_pcm_cb cb, void *user)
{
    unsigned nf, k;
    frame_t f;
    if (t->nphones == 0)
        return 0;
#ifndef HOLLY_EMBEDDED
    if (t->phrase_hook)
        t->phrase_hook(t->hook_user, t->phones, t->nphones, tone);
#endif
    nf = plan_phrase(&t->plan, t->phones, t->nphones, tone);
    for (k = 0; k < nf; k++) {
        plan_frame(&t->plan, k, &f);
#ifndef HOLLY_EMBEDDED
        if (t->frame_hook)
            t->frame_hook(t->frame_user, &f, t->plan.seg[t->plan.cur_seg].sound);
#endif
        synth_render_frame(&t->synth, &f, t->pcm);
        cb(user, t->pcm, t->synth.spf);
    }
    t->nphones = 0;
    return nf;
}

/* Appends one phoneme; if the phrase buffer is full the phrase is split
 * at the last word boundary (or here if there is none) and rendered. */
unsigned holly_push_phone(holly_t *t, uint8_t ph, uint8_t stress, uint8_t flags, holly_pcm_cb cb, void *user)
{
    unsigned frames = 0;
    if (t->nphones >= MAX_PHONES) {
        unsigned cut = t->nphones, i;
        for (i = t->nphones; i-- > 1;) {
            if (t->phones[i].flags & PF_WSTART) {
                cut = i;
                break;
            }
        }
        if (cut < t->nphones) {
            phone_t tail[MAX_PHONES];
            unsigned ntail = t->nphones - cut;
            for (i = 0; i < ntail; i++)
                tail[i] = t->phones[cut + i];
            t->nphones = cut;
            frames = holly_flush_phrase(t, TONE_CONTINUE, cb, user);
            for (i = 0; i < ntail; i++)
                t->phones[i] = tail[i];
            t->nphones = ntail;
        } else {
            frames = holly_flush_phrase(t, TONE_CONTINUE, cb, user);
        }
    }
    t->phones[t->nphones].ph = ph;
    t->phones[t->nphones].stress = stress;
    t->phones[t->nphones].flags = flags;
    t->nphones++;
    return frames;
}

static int ph_lookup(const char *tok, unsigned len)
{
    unsigned i;
    for (i = 1; i < PH_COUNT; i++) {
        const char *n = ph_name[i];
        if (n[0] == tok[0] && (len == 1 ? n[1] == 0 : (len == 2 && n[1] == tok[1] && n[2] == 0)))
            return (int)i;
    }
    return -1;
}

unsigned holly_speak_phonemes(holly_t *t, const char *s, holly_pcm_cb cb, void *user, unsigned *bad)
{
    unsigned frames = 0, nbad = 0;
    uint8_t flags = PF_WSTART;
    int word_open = 0;
    t->nphones = 0;
    while (*s) {
        const char *tok;
        unsigned len;
        while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')
            s++;
        if (!*s)
            break;
        tok = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '\r')
            s++;
        len = (unsigned)(s - tok);
        if (len == 1 && (tok[0] == '.' || tok[0] == '?' || tok[0] == '!' || tok[0] == ',')) {
            unsigned tone = tok[0] == '?' ? TONE_QUESTION : tok[0] == '!' ? TONE_EXCLAIM
                          : tok[0] == ',' ? TONE_CONTINUE : TONE_STATEMENT;
            if (t->nphones)
                t->phones[t->nphones - 1].flags |= PF_WEND;
            frames += holly_flush_phrase(t, tone, cb, user);
            flags = PF_WSTART;
            word_open = 0;
        } else if (len == 1 && tok[0] == '-') {
            if (t->nphones)
                t->phones[t->nphones - 1].flags |= PF_WEND;
            flags = PF_WSTART;
            word_open = 0;
        } else {
            unsigned stress = 0, plen = len;
            int id;
            if (plen > 1 && tok[plen - 1] >= '0' && tok[plen - 1] <= '2') {
                stress = (unsigned)(tok[plen - 1] - '0');
                plen--;
            }
            /* a letter case fold so "iy1" works too */
            {
                char up[3] = { 0, 0, 0 };
                unsigned i;
                for (i = 0; i < plen && i < 2; i++)
                    up[i] = (char)((tok[i] >= 'a' && tok[i] <= 'z') ? tok[i] - 32 : tok[i]);
                id = plen <= 2 ? ph_lookup(up, plen) : -1;
            }
            if (id < 0) {
                nbad++;
                continue;
            }
            /* written: 1 = primary, 2 = secondary; internally 2 = primary */
            if (stress == 1) stress = 2;
            else if (stress == 2) stress = 1;
            frames += holly_push_phone(t, (uint8_t)id, (uint8_t)stress, flags, cb, user);
            flags = 0;
            word_open = 1;
        }
    }
    if (t->nphones) {
        if (word_open)
            t->phones[t->nphones - 1].flags |= PF_WEND;
        frames += holly_flush_phrase(t, TONE_STATEMENT, cb, user);
    }
    if (bad)
        *bad = nbad;
    return frames;
}

unsigned holly_speak_text_n(holly_t *t, const char *text, size_t length, holly_pcm_cb cb, void *user)
{
    t->nphones = 0;
    return text_speak(t, text, length, cb, user);
}

unsigned holly_speak_text(holly_t *t, const char *text, holly_pcm_cb cb, void *user)
{
    size_t length = 0;
    while (text[length])
        length++;
    return holly_speak_text_n(t, text, length, cb, user);
}
