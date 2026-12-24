/* Speaks standard input with the one-file engine; samples to standard output, as `holly --stdin --raw` writes them. */
#include <stdio.h>
#include <stdlib.h>
#define HOLLY_IMPLEMENTATION
#include "holly.h"

#define TEXT_MAX 65536u

unsigned second_file_rate_limit(void);      /* test_single_second.cpp */

static void on_pcm(void *user, const int16_t *pcm, unsigned count)
{
    if (fwrite(pcm, sizeof *pcm, count, (FILE *)user) != count) {
        perror("test_single");
        exit(1);
    }
}

int main(int argc, char **argv)
{
    static holly_t engine;
    static char text[TEXT_MAX];
    size_t length = fread(text, 1, sizeof text, stdin);
    if (argc != 2 || length == sizeof text || holly_init(&engine, (unsigned)strtoul(argv[1], NULL, 10)) != 0
        || second_file_rate_limit() != HOLLY_RATE_MAX) {
        fputs("usage: test_single HZ < TEXT (under 64 KB)\n", stderr);
        return 2;
    }
    holly_speak_text_n(&engine, text, length, on_pcm, stdout);
    return fflush(stdout) ? 1 : 0;
}
