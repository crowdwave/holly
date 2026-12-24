/* Arbitrary and damaged input: random bytes, altered sentences and altered phoneme strings, at every setting.
 * The engine must stop, stay inside its memory (`make sanitize` watches) and hand over whole frames only.
 * The sequence is fixed by SEED, so a failure repeats.  usage: test_fuzz FILE    (sentences, one a line) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/holly.h"

#define SEED 0x484F4C59u        /* "HOLY": any value but zero would do */
#define ROUNDS 900u
#define LONGEST 96u             /* bytes: several words, and past every token's limit */
#define MOST_SENTENCES 128u
#define MOST_CHANGES 8u         /* bytes altered in one sentence */
#define FRAMES_A_SECOND 200u    /* one frame is 5 ms */

static const char *const phoneme_text = "HH AX0 L OW1 - W ER1 L D , DH IH1 S - IH1 Z - AX0 - T EH1 S T ?";

typedef struct { unsigned expected, frames, wrong; } heard_t;

static uint32_t state = SEED;

static uint32_t next(void)      /* xorshift32 (Marsaglia 2003, "Xorshift RNGs") */
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static unsigned below(unsigned limit) { return (unsigned)(next() % limit); }

static void on_pcm(void *user, const int16_t *pcm, unsigned count)
{
    heard_t *heard = (heard_t *)user;
    (void)pcm;
    heard->frames++;
    if (count != heard->expected)
        heard->wrong++;
}

int main(int argc, char **argv)
{
    static const unsigned rates[] = { HOLLY_RATE_MIN, 16000u, 24000u, HOLLY_RATE_MAX };
    static holly_t engine;
    static char sentences[MOST_SENTENCES][LONGEST];
    unsigned known = 0, round, i;
    FILE *file = argc > 1 ? fopen(argv[1], "r") : NULL;
    if (!file) { fprintf(stderr, "test_fuzz: want a file of sentences\n"); return 2; }
    while (known < MOST_SENTENCES && fgets(sentences[known], (int)LONGEST, file))
        known++;
    fclose(file);
    if (!known) { fprintf(stderr, "test_fuzz: no sentences\n"); return 2; }

    for (round = 0; round < ROUNDS; round++) {
        unsigned rate = rates[below(sizeof rates / sizeof rates[0])], kind = below(3), length, frames;
        heard_t heard = { rate / FRAMES_A_SECOND, 0, 0 };
        const char *from = kind == 1 ? sentences[below(known)] : phoneme_text;
        char *text;
        length = kind == 0 ? below(LONGEST) : (unsigned)strlen(from);
        text = (char *)malloc(length + 1u);     /* its own block, so that reading past the end is caught */
        if (!text) return 2;
        if (kind == 0) {
            for (i = 0; i < length; i++)
                text[i] = (char)below(256);
        } else {
            memcpy(text, from, length);
            for (i = below(MOST_CHANGES); i && length; i--)
                text[below(length)] = (char)below(256);
        }
        text[length] = 0;
        if (holly_init(&engine, rate) != 0) { fprintf(stderr, "test_fuzz: rate %u refused\n", rate); return 1; }
        holly_set_speed(&engine, below(400));   /* half of these are out of range */
        holly_set_pitch(&engine, below(400));
        if (kind == 2) {
            unsigned bad = 0;
            frames = holly_speak_phonemes(&engine, text, on_pcm, &heard, &bad);
        } else {
            char *unended = (char *)malloc(length ? length : 1u);
            if (!unended) return 2;
            memcpy(unended, text, length);
            frames = holly_speak_text_n(&engine, unended, length, on_pcm, &heard);
            free(unended);
        }
        free(text);
        if (heard.wrong || heard.frames != frames) {
            fprintf(stderr, "test_fuzz: round %u: %u frames reported, %u heard, %u of the wrong size\n",
                    round, frames, heard.frames, heard.wrong);
            return 1;
        }
    }
    printf("test_fuzz: ok (%u inputs)\n", ROUNDS);
    return 0;
}
