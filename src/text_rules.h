/* Generated data: do not edit.
 *
 * The compiled letter-to-sound data as one stream of bits, high bit of each
 * byte first.  `symbol` below is a canonical Huffman code: g2p_code_lengths
 * and g2p_position_lengths say how many codes there are of 1 bit, 2 bits
 * and so on, and symbols are numbered in the order of their codes.
 *
 * Exceptions, from bit 0, in the order of their hashes (the top
 * G2P_HASH_BITS of the word's).  g2p_exc_index gives the bit where each
 * sixteenth of the range begins; an entry is
 *   the distance from the hash before it (or from where the sixteenth
 *   begins): ones, a zero, then G2P_RICE_BITS bits (Rice 1979);
 *   1 bit: a function word, whose weak form follows as a second list;
 *   the list: a letter position (symbol; g2p_position has the values), the
 *   chunk that letter emits instead of the tree's (symbol), and 1 bit: more
 *   follow.
 *
 * Trees, from bit G2P_TREES: one per letter (a..z, apostrophe), entered at
 * g2p_tree_index.  A node is a 0 bit and a chunk (symbol), or a 1 bit, a
 * question of 8 bits, the tree for yes, the tree for no.  A question's top
 * three bits say which context letter (offsets -4 -3 -2 -1 +1 +2 +3 +4), the
 * rest the value it is compared with (below).
 *
 * Chunks.  g2p_codes holds two bytes for each: up to two phonemes, each
 * `PH_* | stress << 6` (stress digit: 1 primary, 2 secondary), 0 = none.
 */
#ifndef TEXT_RULES_H
#define TEXT_RULES_H
#include <stdint.h>

#define G2P_LETTERS      27u    /* a..z and the apostrophe */
#define G2P_Q_VALUE(q)   ((q) & 31u)
#define G2P_Q_OFFSET(q)  ((q) >> 5)

/* question values: 0 = word boundary, 1..26 = a..z, 27 = apostrophe */
#define G2P_V_APOS   27u
#define G2P_V_VOWEL  28u   /* a e i o u y */
#define G2P_V_CONS   29u   /* any other letter */
#define G2P_V_FRONT  30u   /* e i y */
#define G2P_V_BACK   31u   /* a o u */

#define G2P_HASH_SEED    5u
#define G2P_HASH_BITS    24u
#define G2P_INDEX_BITS   4u
#define G2P_RICE_BITS    13u
#define G2P_TREES        33691u
#define G2P_CODE_NONE    0u    /* the chunk with no phoneme */

#define G2P_PH(b)      ((b) & 63u)
#define G2P_STRESS(b)  ((b) >> 6)

extern const uint8_t  g2p_code_lengths[], g2p_position_lengths[], g2p_position[];
extern const uint16_t g2p_exc_index[(1u << G2P_INDEX_BITS) + 1u];
extern const uint16_t g2p_tree_index[G2P_LETTERS];
extern const uint8_t  g2p_codes[];
extern const uint8_t  g2p_bits[];

#endif
