/*
 * synth.h - frame-rate control parameters and the renderer state.
 *
 * The planner (prosody.c) produces one frame_t every FRAME_MS milliseconds;
 * synth_render_frame() turns it into PCM, interpolating every parameter
 * linearly across the frame so there are no steps at frame boundaries.
 */
#ifndef SYNTH_H
#define SYNTH_H

#include <stdint.h>
#include "../include/holly_state.h"

void synth_init(synth_t *s, unsigned fs);
void synth_reset(synth_t *s);
/* Renders s->spf samples. */
void synth_render_frame(synth_t *s, const frame_t *f, int16_t *out);

#endif
