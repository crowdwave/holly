/*
 * phonemes.c - phoneme inventory data.  See phonemes.h for the sources of
 * the numbers.  Keep this file data-only so the size report can attribute
 * every byte of it to "phoneme tables".
 */
#include "phonemes.h"

const char ph_name[PH_COUNT][3] = {
    "_",
    "IY", "IH", "EH", "AE", "AA", "OH", "AO", "UH", "UW", "AH", "ER", "AX",
    "EY", "AY", "OY", "AW", "OW", "IA", "EA", "UA",
    "P", "T", "K", "B", "D", "G",
    "CH", "JH",
    "F", "TH", "S", "SH", "HH", "V", "DH", "Z", "ZH",
    "M", "N", "NG",
    "L", "R", "W", "Y",
    "Q"
};

#define V  (PC_VOWEL | PH_VOICED)
#define DV (PC_VOWEL | PH_VOICED | PC_DIPH)

/* cls, place, dur, mindur */
TABLE_CONST ph_info_t ph_info[PH_COUNT] = {
    [PH_SIL] = { 0, PL_NONE, 0, 0 },
    [PH_IY] = { V, PL_NONE, 103, 35 },
    [PH_IH] = { V, PL_NONE,  67, 25 },
    [PH_EH] = { V, PL_NONE,  73, 30 },
    [PH_AE] = { V, PL_NONE, 97, 40 },
    [PH_AA] = { V, PL_NONE, 138, 65 },
    [PH_OH] = { V, PL_NONE,  91, 35 },
    [PH_AO] = { V, PL_NONE, 141, 50 },
    [PH_UH] = { V, PL_NONE,  75, 20 },
    [PH_UW] = { V, PL_NONE, 90, 25 },
    [PH_AH] = { V, PL_NONE,  77, 30 },
    [PH_ER] = { V, PL_NONE, 119, 55 },
    [PH_AX] = { V, PL_NONE,  67, 20 },
    [PH_EY] = { DV, PL_NONE, 101, 40 },
    [PH_AY] = { DV, PL_NONE, 133, 60 },
    [PH_OY] = { DV, PL_NONE, 129, 55 },
    [PH_AW] = { DV, PL_NONE, 149, 70 },
    [PH_OW] = { DV, PL_NONE, 111, 35 },
    [PH_IA] = { DV, PL_NONE, 116, 30 },
    [PH_EA] = { DV, PL_NONE, 129, 45 },
    [PH_UA] = { DV, PL_NONE, 78, 20 },
    /* stops: dur is closure, burst and aspiration together; the planner divides it */
    [PH_P] = { PC_STOP, PL_LAB, 81, 35 },
    [PH_T] = { PC_STOP, PL_ALV, 73, 25 },
    [PH_K] = { PC_STOP, PL_VEL, 70, 30 },
    [PH_B] = { PC_STOP | PH_VOICED, PL_LAB, 65, 30 },
    [PH_D] = { PC_STOP | PH_VOICED, PL_ALV, 53, 25 },
    [PH_G] = { PC_STOP | PH_VOICED, PL_VEL, 63, 30 },
    /* affricates: dur is closure + frication */
    [PH_CH] = { PC_FRIC | PC_AFFR, PL_ALV, 106, 60 },
    [PH_JH] = { PC_FRIC | PC_AFFR | PH_VOICED, PL_ALV, 95, 50 },
    [PH_F]  = { PC_FRIC, PL_LAB, 96, 45 },
    [PH_TH] = { PC_FRIC, PL_ALV, 82, 40 },
    [PH_S]  = { PC_FRIC, PL_ALV, 98, 50 },
    [PH_SH] = { PC_FRIC, PL_ALV, 108, 70 },
    [PH_HH] = { PC_FRIC, PL_NONE, 71, 25 },
    [PH_V]  = { PC_FRIC | PH_VOICED, PL_LAB, 60, 25 },
    [PH_DH] = { PC_FRIC | PH_VOICED, PL_ALV, 55, 20 },
    [PH_Z]  = { PC_FRIC | PH_VOICED, PL_ALV, 81, 40 },
    [PH_ZH] = { PC_FRIC | PH_VOICED, PL_ALV, 110, 70 },
    [PH_M]  = { PC_NASAL | PH_VOICED, PL_LAB, 68, 30 },
    [PH_N]  = { PC_NASAL | PH_VOICED, PL_ALV, 56, 25 },
    [PH_NG] = { PC_NASAL | PH_VOICED, PL_VEL, 73, 35 },
    [PH_L]  = { PC_SONOR | PH_VOICED, PL_ALV, 61, 25 },
    [PH_R]  = { PC_SONOR | PH_VOICED, PL_NONE, 76, 25 },
    [PH_W]  = { PC_SONOR | PH_VOICED, PL_LAB, 78, 30 },
    [PH_Y]  = { PC_SONOR | PH_VOICED, PL_NONE, 94, 35 },
    [PH_Q]  = { PC_STOP, PL_NONE, 54, 20 },
};
