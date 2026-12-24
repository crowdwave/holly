/* wav.h - minimal RIFF/WAVE writer for the host build. */
#ifndef WAV_H
#define WAV_H
#include <stdio.h>
#include <stdint.h>

typedef struct {
    FILE *fp;
    unsigned sample_rate;
    uint32_t samples;
} wav_t;

int  wav_open(wav_t *w, const char *path, unsigned sample_rate);
void wav_write(wav_t *w, const int16_t *pcm, unsigned count);
int  wav_close(wav_t *w);   /* patches the header; returns 0 on success */

#endif
