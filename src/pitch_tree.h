/* Generated data: do not edit.
 * A regression tree giving each vowel's pitch, in quarter semitones from
 * the voice's level, from what the planner knows about the vowel.
 * 32 leaves, grown on 78997 vowels of recorded sentences.
 * Held-out vowels: RMS error 3.07 semitones, correlation 0.438.
 * A leaf is one byte, the target plus PT_ZERO.  A split is
 * PT_NODE | feature << 3 | threshold, then the length of its low branch,
 * the low branch (feature <= threshold) and the high branch. */
enum { PT_STRESS, PT_FUNCTION, PT_GIVEN, PT_VOWELS_BEFORE, PT_VOWELS_AFTER, PT_WORD_VOWELS, PT_VOWELS_LEFT_IN_WORD, PT_CONTENT_BEFORE, PT_CONTENT_AFTER, PT_QUESTION, PT_CONTINUES, PT_FEATURES };
#define PT_NODE 0x80u
#define PT_ZERO 64
#define PT_CAP 7u   /* counts are capped here */
static const uint8_t pitch_tree[94] = {
    155, 52, 166, 10, 161, 1, 55, 129, 1, 62, 163, 1, 63, 68, 136, 31,
    184, 22, 196, 7, 194, 1, 67, 129, 1, 72, 77, 129, 10, 154, 7, 152,
    1, 73, 128, 1, 79, 69, 73, 80, 176, 4, 154, 1, 72, 66, 73, 185,
    4, 208, 1, 68, 71, 64, 161, 10, 208, 4, 160, 1, 52, 55, 160, 1,
    59, 64, 129, 13, 164, 4, 208, 1, 58, 61, 185, 4, 176, 1, 64, 68,
    62, 193, 4, 208, 1, 61, 66, 176, 1, 64, 185, 1, 71, 67,
};
