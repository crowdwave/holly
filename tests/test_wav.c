/* test_wav.c - WAV header layout and sample count. */
#include <stdio.h>
#include <string.h>
#include "../src/wav.h"

int main(void)
{
    const char *path = "build/test_wav_out.wav";
    wav_t w;
    int16_t pcm[123];
    unsigned char hdr[44];
    FILE *fp;
    unsigned i;
    long len;
    for (i = 0; i < 123; i++) pcm[i] = (int16_t)(i * 100 - 6000);
    if (wav_open(&w, path, 16000) != 0) { puts("test_wav: cannot open"); return 1; }
    wav_write(&w, pcm, 100);
    wav_write(&w, pcm + 100, 23);
    if (wav_close(&w) != 0) { puts("test_wav: close failed"); return 1; }
    fp = fopen(path, "rb");
    if (!fp || fread(hdr, 1, 44, fp) != 44) { puts("test_wav: cannot read back"); return 1; }
    fseek(fp, 0, SEEK_END);
    len = ftell(fp);
    fclose(fp);
    if (memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVEfmt ", 8) || memcmp(hdr + 36, "data", 4)) { puts("test_wav: bad magic"); return 1; }
    if (hdr[20] != 1 || hdr[22] != 1 || hdr[34] != 16) { puts("test_wav: bad format fields"); return 1; }
    if ((hdr[24] | hdr[25] << 8 | hdr[26] << 16) != 16000) { puts("test_wav: bad rate"); return 1; }
    if ((hdr[40] | hdr[41] << 8) != 246 || len != 44 + 246) { puts("test_wav: bad data size"); return 1; }
    if ((hdr[4] | hdr[5] << 8) != 36 + 246) { puts("test_wav: bad riff size"); return 1; }
    /* failed creation must report an error */
    if (wav_open(&w, "build/no/such/dir/x.wav", 16000) == 0) { puts("test_wav: open should fail"); return 1; }
    if (wav_close(&w) == 0) { puts("test_wav: close of unopened should fail"); return 1; }
    puts("test_wav: ok");
    return 0;
}
