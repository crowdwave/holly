/* text.h - normaliser and grapheme-to-phoneme front end (text.c). */
#ifndef TEXT_H
#define TEXT_H
#include "../include/holly.h"
#include "prosody.h"

/* Speaks the first `length` bytes of text, or up to a NUL if one comes first. */
unsigned text_speak(holly_t *t, const char *text, size_t length, holly_pcm_cb cb, void *user);

/* internal hooks shared with holly.c */
unsigned holly_flush_phrase(holly_t *t, unsigned tone, holly_pcm_cb cb, void *user);
unsigned holly_push_phone(holly_t *t, uint8_t ph, uint8_t stress, uint8_t flags, holly_pcm_cb cb, void *user);

/* Converts one lowercase word (letters and apostrophes only) to phonemes.
 * Writes up to max entries of (ph, stress) pairs; returns the count. */
unsigned text_word_to_phones(const char *word, unsigned len, uint8_t *ph, uint8_t *stress, unsigned max);

#endif
