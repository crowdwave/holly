/*
 * phonemes.h - phoneme inventory and timing data.
 *
 * Inventory: Standard Southern British English as transcribed by Britfone:
 * 12 monophthongs (with the LOT vowel OH and a non-rhotic NURSE vowel ER),
 * 5 closing diphthongs, 3 centring diphthongs (IA near, EA square, UA cure),
 * 24 consonants, a pause (SIL) and a glottal stop the planner inserts.
 * The names are ARPAbet where ARPAbet has one.
 *
 * What each phoneme sounds like is in the movement tables (movement_tables.h);
 * here is what the planner needs to time it.
 */
#ifndef PHONEMES_H
#define PHONEMES_H

#include <stdint.h>

/* Phoneme identifiers.  Order matters: ph_name[] and ph_info[] index by it. */
enum {
    PH_SIL = 0,
    /* monophthongs */
    PH_IY, PH_IH, PH_EH, PH_AE, PH_AA, PH_OH, PH_AO, PH_UH, PH_UW, PH_AH, PH_ER, PH_AX,
    /* closing diphthongs, then centring diphthongs */
    PH_EY, PH_AY, PH_OY, PH_AW, PH_OW, PH_IA, PH_EA, PH_UA,
    /* stops (voiceless then voiced, place order labial/alveolar/velar) */
    PH_P, PH_T, PH_K, PH_B, PH_D, PH_G,
    /* affricates */
    PH_CH, PH_JH,
    /* fricatives (voiceless then voiced) */
    PH_F, PH_TH, PH_S, PH_SH, PH_HH, PH_V, PH_DH, PH_Z, PH_ZH,
    /* nasals */
    PH_M, PH_N, PH_NG,
    /* liquids and glides */
    PH_L, PH_R, PH_W, PH_Y,
    /* glottal stop (allophone inserted by the planner) */
    PH_Q,
    PH_COUNT
};

/* Class flags (ph_info[].cls). */
#define PC_VOWEL   0x01u
#define PH_VOICED  0x02u   /* phonologically voiced */
#define PC_STOP    0x04u   /* P T K B D G */
#define PC_FRIC    0x08u   /* fricatives and affricates (have a noise segment) */
#define PC_NASAL   0x10u
#define PC_SONOR   0x20u   /* L R W Y (vowel-like, no noise) */
#define PC_DIPH    0x40u   /* two-target vowel */
#define PC_AFFR    0x80u   /* CH JH: closure + frication */

/* Place of articulation, used for stop bursts and loci. */
enum { PL_LAB = 0, PL_ALV = 1, PL_VEL = 2, PL_NONE = 3 };

typedef struct {
    uint8_t cls;      /* PC_* flags */
    uint8_t place;    /* PL_* (stops, nasals) */
    uint8_t dur;      /* inherent duration, ms (Klatt 1979 table I, rounded) */
    uint8_t mindur;   /* minimum duration after shortening rules, ms */
} ph_info_t;

/* The tables are constant in the engine; the host build leaves them
 * writable so the fitting tools can try values without recompiling. */
#ifdef HOLLY_EMBEDDED
#define TABLE_CONST const
#else
#define TABLE_CONST
#endif
extern TABLE_CONST ph_info_t ph_info[PH_COUNT];
extern const char ph_name[PH_COUNT][3];

#endif
