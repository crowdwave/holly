/* Generated data: do not edit. */
#ifndef MOVEMENT_TABLES_H
#define MOVEMENT_TABLES_H

#include <stdint.h>

#define PH_TABLED 45u           /* phonemes the tables know: PH_SIL .. the last before PH_Q */
#define MV_STRESS_LEVELS 3u
#define MV_FLAG_BITS 5u
#define MV_FILTERS 11u             /* controls 0 .. MV_FILTERS - 1 are frequencies and bandwidths, the rest amplitudes */
#define MV_TABLE_CONTROLS 14u
#define MV_SETTLE 2u              /* a running mean takes up 1 / 2^MV_SETTLE of each new value */
#define MV_STEP (1.0f / 256.0f)
#define MV_PITCH_MEAN 4.7740f
#define MV_PITCH_SPREAD 0.0980f

/* The tables, as one stream of bits, high bit of each byte first.  Phoneme p's begins at byte mv_start[p] and holds,
 * a row of MV_TABLE_CONTROLS values at a time,
 *   base            1 row                               less mv_base_middle
 *   pitch           1 row
 *   circumstance    MV_CIRCUMSTANCES rows
 *   inner           MV_STRESS_LEVELS * (MV_KNOTS - 2)   by stress, then knot
 *   onset           PH_TABLED rows                      by the phoneme before; times mv_onset_step
 *   offset          PH_TABLED rows                      by the phoneme after; times mv_offset_step
 * the first four times MV_STEP.  A row is a 0 bit if it is all zeros, else a 1 bit and its values, each zigzagged
 * (0 -1 1 -2 ..) and Golomb-Rice coded (Rice 1979) with as many low bits as the running mean of its control's
 * values so far calls for.  The means begin each of the six tables at 2^mv_first_mean. */
enum { MV_BASE, MV_PITCH, MV_CIRCUMSTANCE, MV_INNER, MV_ONSET, MV_OFFSET, MV_TABLES };
extern const int16_t mv_low[MV_FILTERS], mv_high[MV_FILTERS];
extern const float mv_onset_step, mv_offset_step;
extern const int16_t mv_base_middle[MV_TABLE_CONTROLS];
extern const uint8_t mv_first_mean[MV_TABLES][MV_TABLE_CONTROLS];
extern const uint16_t mv_start[PH_TABLED];
extern const uint8_t mv_bits[34266];

#endif
