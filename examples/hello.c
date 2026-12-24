/* Speaks one sentence into hello.wav with the one-file engine.
 *   cc -O2 -ffp-contract=off -I../single hello.c -o hello */
#include <stdio.h>
#define HOLLY_IMPLEMENTATION
#include "holly.h"

#define RATE 24000u
#define WAV_HEADER_BYTES 44u

typedef struct {
    FILE *file;
    unsigned long samples;
} output_t;

static void put(FILE *file, unsigned long value, unsigned bytes)     /* little-endian, as WAV wants */
{
    while (bytes--) {
        fputc((int)(value & 0xFFu), file);
        value >>= 8;
    }
}

/* The engine calls this with every 5 ms of speech.  A device would hand the samples to its audio output here. */
static void on_pcm(void *user, const int16_t *pcm, unsigned count)
{
    output_t *out = (output_t *)user;
    unsigned i;
    for (i = 0; i < count; i++)
        put(out->file, (uint16_t)pcm[i], 2);
    out->samples += count;
}

int main(void)
{
    static holly_t voice;       /* all the memory the engine uses: about 8 KB */
    output_t out = { NULL, 0 };
    unsigned long bytes;

    if (holly_init(&voice, RATE) != 0)
        return 1;
    out.file = fopen("hello.wav", "wb");
    if (!out.file)
        return 1;
    fseek(out.file, (long)WAV_HEADER_BYTES, SEEK_SET);
    holly_speak_text(&voice, "Hello. My name is Holly.", on_pcm, &out);

    bytes = out.samples * 2u;
    rewind(out.file);
    fputs("RIFF", out.file); put(out.file, WAV_HEADER_BYTES - 8u + bytes, 4);
    fputs("WAVEfmt ", out.file); put(out.file, 16, 4);
    put(out.file, 1, 2); put(out.file, 1, 2);                       /* PCM, one channel */
    put(out.file, RATE, 4); put(out.file, RATE * 2u, 4);            /* samples and bytes a second */
    put(out.file, 2, 2); put(out.file, 16, 2);                      /* bytes and bits a sample */
    fputs("data", out.file); put(out.file, bytes, 4);
    return fclose(out.file) == 0 ? 0 : 1;
}
