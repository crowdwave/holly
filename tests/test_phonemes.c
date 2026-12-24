/* test_phonemes.c - table consistency: every phoneme has a name and a sane duration. */
#include <stdio.h>
#include "../src/phonemes.h"

int main(void)
{
    int fails = 0;
    unsigned i;
    for (i = 0; i < PH_COUNT; i++) {
        const ph_info_t *p = &ph_info[i];
        if (i != PH_SIL && (p->dur < p->mindur || p->dur == 0)) { printf("ph %u: bad duration\n", i); fails++; }
        if (ph_name[i][0] == 0) { printf("ph %u: no name\n", i); fails++; }
    }
    if (fails) { printf("test_phonemes: %d failures\n", fails); return 1; }
    puts("test_phonemes: ok");
    return 0;
}
