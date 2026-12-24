/* print_sizes.c - RAM accounting helper: sizes of the engine's state. */
#include <stdio.h>
#include "../include/holly.h"
int main(void)
{
    printf("sizeof(holly_t)   = %zu bytes (whole engine state, static or stack)\n", sizeof(holly_t));
    printf("  synth_t       = %zu\n", sizeof(synth_t));
    printf("  plan_t        = %zu (segments %zu x %zu, f0 points %zu x %zu)\n", sizeof(plan_t),
           (size_t)MAX_SEGS, sizeof(seg_t), (size_t)MAX_F0PTS, sizeof(f0pt_t));
    printf("  phone buffer  = %zu\n", sizeof(phone_t) * MAX_PHONES);
    printf("  pcm frame     = %zu\n", sizeof(((holly_t *)0)->pcm));
    return 0;
}
