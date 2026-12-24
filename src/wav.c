/*
 * wav.c - 16-bit mono PCM WAV writer (RIFF WAVE, format tag 1).
 * Field layout per the Microsoft/IBM "Multimedia Programming Interface and
 * Data Specifications 1.0" RIFF WAVE chunk description.
 */
#include "wav.h"

static void put32(FILE *fp, uint32_t v)
{
    unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8),
                           (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
    fwrite(b, 1, 4, fp);
}

static void put16(FILE *fp, uint16_t v)
{
    unsigned char b[2] = { (unsigned char)v, (unsigned char)(v >> 8) };
    fwrite(b, 1, 2, fp);
}

static void header(wav_t *w)
{
    uint32_t data_bytes = w->samples * 2u;
    fseek(w->fp, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, w->fp);
    put32(w->fp, 36u + data_bytes);
    fwrite("WAVE", 1, 4, w->fp);
    fwrite("fmt ", 1, 4, w->fp);
    put32(w->fp, 16);               /* PCM fmt chunk size */
    put16(w->fp, 1);                /* WAVE_FORMAT_PCM */
    put16(w->fp, 1);                /* channels */
    put32(w->fp, w->sample_rate);
    put32(w->fp, w->sample_rate * 2u); /* byte rate */
    put16(w->fp, 2);                /* block align */
    put16(w->fp, 16);               /* bits per sample */
    fwrite("data", 1, 4, w->fp);
    put32(w->fp, data_bytes);
}

int wav_open(wav_t *w, const char *path, unsigned sample_rate)
{
    w->fp = fopen(path, "wb");
    w->sample_rate = sample_rate;
    w->samples = 0;
    if (!w->fp)
        return -1;
    header(w);
    return 0;
}

void wav_write(wav_t *w, const int16_t *pcm, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; i++)
        put16(w->fp, (uint16_t)pcm[i]);
    w->samples += count;
}

int wav_close(wav_t *w)
{
    int rc;
    if (!w->fp)
        return -1;
    header(w);
    rc = fclose(w->fp);
    w->fp = 0;
    return rc;
}
