/*
 * prosody.h - phrase planner: phonemes -> timed acoustic segments -> frames.
 */
#ifndef PROSODY_H
#define PROSODY_H

#include <stdint.h>
#include "../include/holly_state.h"
#include "synth.h"
#include "phonemes.h"

#define PF_WSTART 0x01u  /* first phoneme of a word */
#define PF_WEND   0x02u  /* last phoneme of a word */
#define PF_FUNC   0x04u  /* belongs to a function word (never accented) */
#define PF_EMPH   0x08u  /* emphasised (ALL-CAPS word): bigger accent */
#define PF_GIVEN  0x10u  /* content word said again soon: no accent */

/* How the phrase ends; chooses the pause length and the nuclear tone. */
/*
 * The numbers of the prosody model, fitted to recordings
 * (the values and what they were fitted on are in
 * prosody.c).  DF_*: a phoneme's duration is its inherent duration times
 * the factor (per cent) of every condition that holds.  PP_*: the pitch
 * contour.
 */
enum {
    /* vowels */
    DF_V_UNSTRESSED, DF_V_SECONDARY,
    DF_V_NONFINAL,      /* not the word's last syllable */
    DF_V_FINAL,         /* last syllable of the phrase */
    DF_V_WORD_END,      /* last sound of the word */
    /* consonants */
    DF_C_CLUSTER,       /* next to another consonant in the word */
    DF_C_CODA,
    DF_C_FINAL_ONSET,   /* in the phrase's last syllable, before its vowel */
    DF_C_FINAL_CODA,    /* ... after its vowel */
    DF_C_WORD_START,
    DF_C_FUNC,
    DF_COUNT
};
enum {
    PP_F0_LEVEL,        /* the voice's level, Hz: pitch targets are relative to it */
    PP_F0_FINAL_LO,     /* statement-final low, Hz */
    PP_F0_QUEST_HI,     /* yes/no question final high, Hz */
    PP_F0_CONT_END,     /* continuation-final (comma), Hz */
    PP_COUNT
};
extern TABLE_CONST uint8_t dur_factor[DF_COUNT];
extern TABLE_CONST uint8_t prosody_param[PP_COUNT];

enum { TONE_STATEMENT = 0, TONE_QUESTION, TONE_CONTINUE, TONE_EXCLAIM,
       TONE_MINOR /* a break the text does not mark: short pause, pitch carries on */ };

/* Builds the plan for one phrase.  Returns the number of frames. */
unsigned plan_phrase(plan_t *pl, const phone_t *ph, unsigned n, unsigned tone);
/* Fills the control frame for frame index k (0 <= k < nframes).  Must be
 * called with k increasing from 0 after plan_phrase(). */
void plan_frame(plan_t *pl, unsigned k, frame_t *f);

#endif
