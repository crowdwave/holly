/* test_text.c - the C front end must pronounce the words of tests/
 * g2p_expected.txt as listed there, plus edge
 * cases: empty, whitespace, punctuation only, long words, junk bytes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/holly.h"
#include "../src/text.h"
#include "../src/phonemes.h"

static unsigned samples;
static void sink(void *u, const int16_t *p, unsigned n) { (void)u; (void)p; samples += n; }

/* FNV-1a over the PCM: two renderings are the same when count and hash agree. */
#define FNV_OFFSET 2166136261u
#define FNV_PRIME  16777619u
static uint32_t pcm_hash;
static void hash_sink(void *u, const int16_t *p, unsigned n)
{
    unsigned i;
    (void)u;
    for (i = 0; i < n; i++)
        pcm_hash = (pcm_hash ^ (uint16_t)p[i]) * FNV_PRIME;
    samples += n;
}

static void fmt(const uint8_t *ph, const uint8_t *st, unsigned n, char *out)
{
    unsigned i;
    out[0] = 0;
    for (i = 0; i < n; i++) {
        if (i) strcat(out, " ");
        strcat(out, ph_name[ph[i]]);
        if (ph_info[ph[i]].cls & PC_VOWEL) {
            char d[2] = { (char)('0' + st[i]), 0 };
            strcat(out, d);
        }
    }
}

int main(void)
{
    static holly_t t;
    FILE *fp = fopen("tests/g2p_expected.txt", "r");
    char line[512], got[512];
    int fails = 0, n = 0;
    uint8_t ph[64], st[64];
    if (!fp) { puts("test_text: tests/g2p_expected.txt missing"); return 1; }
    while (fgets(line, sizeof line, fp)) {
        char *sp = strchr(line, ' ');
        char *nl = strchr(line, '\n');
        unsigned k;
        if (!sp) continue;
        if (nl) *nl = 0;
        *sp = 0;
        k = text_word_to_phones(line, (unsigned)strlen(line), ph, st, 64);
        fmt(ph, st, k, got);
        n++;
        if (strcmp(got, sp + 1)) {
            if (fails < 20) printf("  %s: C '%s' != py '%s'\n", line, got, sp + 1);
            fails++;
        }
    }
    fclose(fp);
    printf("test_text: %d words compared, %d mismatches\n", n, fails);

    {
        /* holly_init refuses a rate the frame buffer cannot hold (above the
         * maximum the renderer wrote past it) or the renderer cannot divide
         * into sub-blocks (below 1 kHz it divided by zero), and both bounds
         * render whole frames. */
        static const struct { unsigned rate; int accepted; } rates[] = {
            { 0, 0 }, { 800, 0 }, { HOLLY_RATE_MIN - 1u, 0 }, { HOLLY_RATE_MIN, 1 }, { 22050, 1 },
            { HOLLY_RATE_MAX, 1 }, { HOLLY_RATE_MAX + 1u, 0 }, { 96000, 0 },
        };
        unsigned i;
        for (i = 0; i < sizeof rates / sizeof rates[0]; i++) {
            int rc = holly_init(&t, rates[i].rate);
            if ((rc == 0) != rates[i].accepted) { printf("holly_init(%u) returned %d\n", rates[i].rate, rc); fails++; }
            if (rc == 0) {
                unsigned frames;
                samples = 0;
                frames = holly_speak_text(&t, "Hello", sink, 0);
                if (!frames || samples != frames * (rates[i].rate * FRAME_MS / 1000u)) {
                    printf("rate %u: %u samples in %u frames\n", rates[i].rate, samples, frames);
                    fails++;
                }
            }
        }
    }
    if (holly_init(&t, 16000) != 0) { puts("holly_init(16000) refused"); fails++; }
    samples = 0; holly_speak_text(&t, "", sink, 0);
    if (samples) { puts("empty input produced audio"); fails++; }
    samples = 0; holly_speak_text(&t, "   \t\n ", sink, 0);
    if (samples) { puts("whitespace input produced audio"); fails++; }
    samples = 0; holly_speak_text(&t, "... ?! , ;", sink, 0);
    if (samples) { puts("punctuation-only input produced audio"); fails++; }
    samples = 0; holly_speak_text(&t, "Hello", sink, 0);
    if (!samples) { puts("'Hello' produced no audio"); fails++; }
    samples = 0; holly_speak_text(&t, "HELLO    world", sink, 0);
    if (!samples) { puts("caps produced no audio"); fails++; }
    samples = 0; holly_speak_text(&t, "pneumonoultramicroscopicsilicovolcanoconiosisxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", sink, 0);
    if (!samples) { puts("long word produced no audio"); fails++; }
    samples = 0; holly_speak_text(&t, "caf\xc3\xa9 na\xc3\xafve \xff\xfe\x01 123456789012345 3.14159 1,000,000", sink, 0);
    if (!samples) { puts("junk bytes/numbers produced no audio"); fails++; }
    {
        /* longer than one phrase buffer without punctuation: must chunk, not truncate */
        static char big[4000];
        unsigned i, before;
        for (i = 0; i + 6 < sizeof big; i += 6) memcpy(big + i, "hello ", 6);
        big[i] = 0;
        samples = 0; holly_speak_text(&t, big, sink, 0);
        before = samples;
        samples = 0; holly_speak_text(&t, "hello", sink, 0);
        if (before < 200 * samples) { printf("long input truncated: %u vs %u\n", before, samples); fails++; }
    }
    {
        /* Text given by length: every prefix of a line that uses each kind of
         * look-ahead in the reader (money, times, ordinals, dates, thousands,
         * decimals, abbreviations, punctuation runs), held in a block of
         * exactly that many bytes with no terminator, must be spoken exactly
         * as the terminated prefix is.  Under `make sanitize` a read past the
         * block ends the run. */
        static const char tricky[] = "Dr. Smith paid \xc2\xa3" "5.50 and $1,000,000 at 9:30 on the 22nd, 5 November 1982; "
                                     "St. Albans No. 5 costs 50p -- that's 3.14% more... BBC?!";
        size_t length;
        for (length = 0; length < sizeof tricky; length++) {
            char *exact = (char *)malloc(length ? length : 1), terminated[sizeof tricky];
            unsigned frames_n, samples_n, frames_z;
            uint32_t hash_n;
            if (!exact) { puts("out of memory"); return 1; }
            memcpy(exact, tricky, length);
            memcpy(terminated, tricky, length);
            terminated[length] = 0;
            if (holly_init(&t, 16000) != 0) { free(exact); return 1; }
            samples = 0; pcm_hash = FNV_OFFSET;
            frames_n = holly_speak_text_n(&t, exact, length, hash_sink, 0);
            samples_n = samples; hash_n = pcm_hash;
            free(exact);
            if (holly_init(&t, 16000) != 0) return 1;
            samples = 0; pcm_hash = FNV_OFFSET;
            frames_z = holly_speak_text(&t, terminated, hash_sink, 0);
            if (frames_n != frames_z || samples_n != samples || hash_n != pcm_hash) {
                printf("first %u bytes by length: %u frames, terminated: %u\n", (unsigned)length, frames_n, frames_z);
                fails++;
                break;
            }
        }
        /* a NUL inside the given length ends the text there */
        if (holly_init(&t, 16000) != 0) return 1;
        samples = 0; holly_speak_text_n(&t, "Hello\0 there, this is not spoken.", 34, sink, 0);
        {
            unsigned with_nul = samples;
            samples = 0; holly_speak_text(&t, "Hello", sink, 0);
            if (with_nul != samples) { printf("NUL inside the length: %u samples, want %u\n", with_nul, samples); fails++; }
        }
    }
    {
        unsigned bad = 0;
        samples = 0; holly_speak_phonemes(&t, "HH AX0 L OW1 XX . QQ", sink, 0, &bad);
        if (bad != 2 || !samples) { printf("phoneme mode: bad=%u samples=%u\n", bad, samples); fails++; }
    }
    if (fails) { printf("test_text: %d failures\n", fails); return 1; }
    puts("test_text: ok");
    return 0;
}
