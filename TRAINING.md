# How Holly was trained

Holly has no neural network. "Training" here means measuring recordings and
dictionaries, and adjusting tables of numbers until the engine's own output
came as close to the recordings as it could. The tables were then packed into
the C source, and nothing more is learned when Holly runs.

There were four separate jobs:

| Job | Learned from | Method | Result |
|---|---|---|---|
| [1. Pronunciation](#1-pronunciation) | Dictionaries | Decision trees | `src/text_rules.c` |
| [2. Timing](#2-timing) | Recordings | Least squares | Durations in `src/phonemes.c`, factors in `src/prosody.c` |
| [3. Pitch](#3-pitch) | Recordings | Regression tree | `src/pitch_tree.h`, and four values in `src/prosody.c` |
| [4. Voice](#4-voice) | Recordings | Gradient descent through a copy of the synthesiser | `src/movement_tables.c` |

Contents: [the data](#the-data) ·
[finding each sound](#finding-each-sound-in-the-recordings) · the four jobs ·
[choices made by ear](#choices-made-by-ear) ·
[what was not learned](#what-was-not-learned-from-the-british-recordings) ·
[packing](#packing-the-tables) · [what did not work](#what-did-not-work) ·
[known weaknesses](#known-weaknesses) · [repeating it](#repeating-it)

## The data

### Recordings

> **Crowdsourced high-quality UK and Ireland English Dialect speech data set**
> [OpenSLR 83](https://www.openslr.org/83/). Copyright 2018, 2019 Google, Inc.
> Licence: [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).

Only the southern English male part was used, `southern_english_male.zip`.

| | |
|---|---|
| Speakers | 29 |
| Recordings | 4,331 short read sentences, about 150 a speaker |
| Used for the voice | 4,201 recordings, 7.2 hours: the worst-aligned 3 % were left out |
| Kept back to test the voice | 82 of those, never trained on |
| Speakers' average pitch | 88 to 147 Hz |
| `southern_english_male.zip` SHA-256 | `788b1c59fb5713b0e1efebc02b7aa1b55182b21955493b299b9941c70a878cad` |
| `line_index_all.csv` SHA-256 | `c4edc0328629278b1ba4288eec8615ba2bdff43137c88823629a56171a404da3` |

### Dictionaries

| Source | Licence | Used for |
|---|---|---|
| [Britfone](https://github.com/JoseLlarena/Britfone) 3.0.1 | MIT | 15,147 British words: the reference pronunciations |
| [CMUdict](https://github.com/cmusphinx/cmudict) | BSD-style | 124,911 American words, converted to British |
| [FrequencyWords](https://github.com/hermitdave/FrequencyWords), `en_full.txt` | CC BY-SA 4.0 | How often each word is used |

A few short lists were written by hand: weak forms of function words ("a",
"the", "of"), 32 words whose pronunciation depends on context, and words the
number reader needs that Britfone lacks.

## Finding each sound in the recordings

The recordings come with their text, but not with the time at which each sound
starts and ends. That was worked out first:

1. The text was turned into phonemes by the engine's own front end, so the
   training sees exactly the phonemes the engine will later speak.
2. Each recording was described every 5 ms by 13 mel cepstra (a compact
   summary of the spectrum) and how they were changing.
3. A **hidden Markov model with Gaussian mixture states** was trained on these
   recordings alone, starting from a rough sharing-out of each recording among its
   sounds. It has three states a phoneme and
   an optional silence between words. Each pass finds the best position for
   every sound, then re-estimates the model from those positions. The voice
   used ten re-estimation passes.
4. Pitch was measured every 10 ms by Praat's autocorrelation method (Boersma
   1993), searching 60 to 300 Hz.

Timing and pitch (jobs 2 and 3) used an earlier aligner of the same design.
For those jobs a tenth of the sentences, chosen by a hash of the text, was
kept back for testing.

## 1. Pronunciation

**American to British.** Decision trees learned how to rewrite an American
pronunciation as a British one, from 13,217 of the words in both dictionaries.
On 1,468 shared words they had not seen, 86.3 % then matched Britfone exactly,
including stress. This gave about 100,000 extra words to train on.

**Letters to sounds.** Each letter has its own decision tree (Black, Lenzo and
Pagel 1998). It asks about the four letters on each side and gives nought, one
or two phonemes. All the trees were pruned together to 6,000 bytes.

**Exceptions.** Words the trees get wrong are stored as corrections: which
letters are wrong, and what they should be. Words were chosen by how much
everyday text each byte puts right. There are 1,179 of them, in a budget of
6,000 bytes before packing.

**Endings** such as *-ed* and *-ing* are handled by rules, kept only if they
fixed more words than they broke.

| Measured result | |
|---|---|
| Words never seen in training, exactly right including stress | 61.9 % |
| Running words, for words in the training dictionary | 98.5 % |

Those figures come from a version trained with a tenth of Britfone kept back.
The released tables were then trained on all of it. Tables three times the
size scored 71.1 % and 99.6 %.

## 2. Timing

Every sound has a basic length, multiplied by a factor for each condition that
applies: stressed or not, at the end of a word or phrase, in a cluster of
consonants and so on (after Klatt 1979 and van Santen 1994).

The lengths and factors were fitted together by **least squares on the
logarithm of the duration**, with one extra term for each speaker's tempo, from
194,739 phonemes in 4,009 recordings. Sounds the aligner could not place
reliably (15 ms or less, or over 400 ms) were left out.

Of fifteen conditions tried, four had less than 2 % effect and were dropped.
The largest effects are a final consonant at the end of a phrase (1.78 times as
long), a vowel in the last syllable (1.30) and an unstressed vowel (0.82).

Pauses at punctuation were set by hand, because these speakers hardly paused.

## 3. Pitch

A **regression tree** with 32 leaves (94 bytes) gives each vowel its pitch,
compared with the voice's average. It was grown on 78,997 vowels, each measured
relative to its own speaker's average. It knows:

- the vowel's stress, and whether the word is a function word or has just been
  said;
- how many vowels and important words come before and after it, in the word and
  in the phrase;
- whether the phrase is a question, or continues after a comma.

Straight lines join the vowels. The pitch at the end of a statement, question
and comma came from a search against 401 recordings. The overall level, 119 Hz,
is that of the middle speaker.

On vowels it had not seen, the tree's error was 3.07 semitones, with a
correlation of 0.44. That is modest, and it is why Holly sounds even: averaging
many readers flattens the tune. Holly's pitch varies about half as much
as the speakers' did (0.098 against 0.195 on a natural-log scale).

## 4. Voice

This is the main job. It decides what every sound sounds like, and how one
sound moves into the next.

### What is stored

Every 5 ms the synthesiser needs 14 settings:

| Settings | Meaning |
|---|---|
| `f1` `f2` `f3` `f4` | The first four resonances of the throat and mouth (formants) |
| `b1` `b2` `b3` | How wide the first three are |
| `ff` `bf` | Centre and width of the hiss in sounds such as *s* |
| `fnz` | The nasal setting, for *m*, *n* and *ng* |
| `tilt` | How bright or dull the voice is |
| `av` `ah` `af` | Loudness of voice, breath and hiss |

Each of the 45 phonemes (44 sounds and silence) has a path for all 14, drawn
through **five points**:

```
point 1       = base + onset[the sound before]
points 2 to 4 = base + inner[stress]
point 5       = base + offset[the sound after]

all five     += the sound's length, its place in the word and phrase, and emphasis
all five     += the pitch at that moment
```

The settings are read from straight lines between the points. They are kept
inside sensible limits by a smooth curve (a sigmoid for the first 11, a
softplus for the three loudnesses) and averaged over 35 ms, or 15 ms for
loudness, so that nothing jumps. That makes 68,040 numbers.

### How the numbers were found

The synthesiser was rewritten in PyTorch so that it could be *differentiated*:
for any error in the sound, the computer can work out which way to nudge every
number. PyTorch did the arithmetic, but the only thing being adjusted was the
tables. Each step:

1. picks 16 random stretches of recording, 1.28 seconds each;
2. looks up the settings for their phonemes, using the **recording's own timing
   and pitch**, so that only the sound itself is being judged;
3. makes the speech with the copied synthesiser;
4. measures how different it is from the recording;
5. nudges all the numbers to reduce the difference.

| Setting | Value |
|---|---|
| Steps | 6,000 |
| Optimiser | Adam, betas 0.9 and 0.99 |
| Learning rate | Rises to 0.02 over 1,000 steps, then falls along a cosine to 0.00002 |
| Gradient clipping | 5.0 |
| Sample rate | 24,000 Hz; settings read every 5 ms |
| Loudness | Each recording scaled to an RMS of 0.08 over its voiced parts |
| Random seed | 1 |
| Time | About 13 minutes on an NVIDIA GTX 1660, or 4 on an RTX 4060 |

### Measuring the difference

The two sounds are compared as spectra at five resolutions (windows of 2,048,
1,024, 512, 256 and 128 samples, each moved on by a quarter). At each one, the
measure adds the relative error in the magnitudes (spectral convergence) to the
average difference of their logarithms.

One change mattered most. The usual measure counts differences **far too quiet
to hear**. In these vowels the treble above 4 kHz is typically 34 dB below the
rest, yet it made up two thirds of the logarithmic part. The fit chased it by filling
vowels with hiss. The measure used here ignores anything more than **40 dB below
the loudest part of each frame** of the recording.

### Three more rules during fitting

- **One voice from 29 speakers.** During training each speaker had a private
  offset for every setting, averaging to nothing over all of them, and a pitch
  scale of their own. These absorbed the differences between people, so the
  shared tables did not blur. They were then thrown away.
- **Hiss only where it belongs.** Friction noise was allowed only in stops,
  fricatives, affricates and silence. Breath in vowels and similar sounds was
  discouraged (weight 2).
- **Steadiness.** Brightness, resonance widths and the nasal setting were
  discouraged from moving within a sound (weight 20).

### Result

On the 82 recordings kept back, the final distance was **1.3063**. Repeating
the whole fit on a different graphics card gave 1.3056. The number is only
useful for comparing one fit with another on this same measure. The C engine
reads the finished tables exactly as the fit did: the largest difference found
was 0.00002 of a setting's range.

## Choices made by ear

A smaller measured difference did not always sound better, so the final voice
was chosen by one person listening to the same paragraphs from each version.
These were set by listening, not learned:

- the first three resonances are made **half as wide** as fitted, but no
  narrower than 50, 60 and 90 Hz, because averaging many people had blurred
  them;
- hiss is cut to 30 % in voiced sounds, removed from sounds that should have
  none, and pauses are fully silent.

No formal listening test with a panel has been held.

## What was not learned from the British recordings

- **Three voice settings** in `src/synth.c` came from an earlier American
  version of the engine: how sharply the vocal cords close (`VOICE_RQ`), a
  little constant breath (`VOICE_BREATH_DB`) and an overall widening of the
  resonances (`VOICE_BW_SCALE`). They came from a search using speaker 422 of
  [LibriSpeech](https://www.openslr.org/12/) (Panayotov and others 2015,
  CC BY 4.0), and the last two were then set by hand below the values it
  preferred. A later search against the British recordings gave no meaningful
  improvement, so they stayed.
- **Fixed parts of the synthesiser**, such as the fifth and sixth resonances,
  were set by hand from published work.
- **Lengths of bursts and breath in stops** follow Lisker and Abramson (1964).
- **Connected speech** ("ten boys" becoming "tem boys") follows *Gimson's
  Pronunciation of English*.

## Packing the tables

The fitted tables were rounded once: onset and offset values to one byte each,
the rest to steps of 1/256. Everything after that is lossless:

- the voice tables use Golomb-Rice coding, which adapts to the size of the
  values as it goes. The engine unpacks one phoneme at a time. About 29 % of
  the possible pairs of neighbouring sounds never occurred in the recordings;
  an empty row like that takes one bit;
- the pronunciation trees and exceptions use Huffman and Rice codes.

This took the engine from 111.0 KB to 58.6 KB without changing one sample of
speech.

## What did not work

| Tried | Outcome |
|---|---|
| Treating every gap between words as silence | Worse: a sound should know its neighbour in the next word |
| Pooling all speakers with no private offsets | Worse: 1.910 against 1.866 on the earlier measure |
| Forbidding hiss in vowels under the earlier measure | Went wrong: the fourth resonance ran to its limit |
| Grouping neighbouring sounds by kind | No gain |
| Separate, precisely timed bursts for stops | Rejected by ear: a "tchk" on many words |
| Wider pitch, lifted accents and stronger rhythm | Rejected by ear |
| Storing averaged spectra instead of resonances | Measured better, sounded more robotic |
| An extra decision tree for timing | Slightly more accurate, not worth its size |

## Known weaknesses

- The tune is flatter than a person's, for the reason given in
  [Pitch](#3-pitch).
- Pairs of sounds that never occurred in the recordings use the phoneme's
  basic position, which may be wrong for them.
- The recordings are short, separately read sentences, so nothing was learned
  about pausing or about reading long passages.
- 29 voices were averaged. That avoids copying any person, but costs some
  sharpness.

## Repeating it

This page gives the data, methods and settings. **The scripts that did the work
are not in this repository**, so repeating it today means writing them again.
If you would find them useful, please open an issue.

A repeat will not be identical to the last digit, because graphics cards differ,
but should land very close, as the second fit above did.

## References

- Black, Lenzo and Pagel (1998), "Issues in building general letter to sound
  rules", ESCA Workshop on Speech Synthesis
- Boersma (1993), IFA Proceedings 17: pitch measurement
- Breiman and others (1984), *Classification and Regression Trees*
- Cruttenden, *Gimson's Pronunciation of English*
- Demirsahin, Kjartansson, Gutkin and Rivera (2020), "Open-source Multi-speaker
  Corpora of the English Accents in the British Isles", LREC
- Klatt (1979), duration rules; Klatt (1980), JASA 67(3); Klatt and Klatt
  (1990), JASA 87(2)
- Lisker and Abramson (1964), voice-onset times
- Panayotov, Chen, Povey and Khudanpur (2015), "Librispeech", ICASSP
- Rabiner (1989), Proc. IEEE 77(2): hidden Markov models
- van Santen (1994), Computer Speech and Language 8
