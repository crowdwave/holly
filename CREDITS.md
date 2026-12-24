# Credits and data licences

Holly's code is released under the MIT licence (`LICENSE`). Its numbers were
measured from the open data below. No recording, transcript or dictionary
file is included in this repository.

## Voice, timing and pitch: OpenSLR 83

The voice tables (`src/movement_tables.c`), the pitch data
(`src/pitch_tree.h`) and the timing and pitch figures in `src/phonemes.c` and
`src/prosody.c` were fitted to the southern English male recordings of:

> Crowdsourced high-quality UK and Ireland English Dialect speech data set.
> Copyright 2018, 2019 Google, Inc.
> OpenSLR resource 83, <https://www.openslr.org/83/>

Licence: Creative Commons Attribution-ShareAlike 4.0 International
(CC BY-SA 4.0), <https://creativecommons.org/licenses/by-sa/4.0/>.

> Isin Demirsahin, Oddur Kjartansson, Alexander Gutkin and Clara Rivera.
> "Open-source Multi-speaker Corpora of the English Accents in the British
> Isles". Proceedings of the 12th Language Resources and Evaluation
> Conference (LREC), May 2020.

Changes made: 4,331 recordings by 29 volunteers were aligned to the
phonemes of their transcripts and reduced to tables of synthesiser control
values, durations and pitch targets, taken over all the speakers together.
The tables describe no single speaker.

To the extent this data is a work adapted from the recordings, it is offered
under the same licence, CC BY-SA 4.0. This applies equally to the copy of
the data in `single/holly.h` and in the compiled programs. The
dataset's authors have not endorsed Holly.

## Three voice settings: LibriSpeech

`VOICE_RQ`, `VOICE_BREATH_DB` and `VOICE_BW_SCALE` in `src/synth.c` were chosen
with the help of recordings of one speaker (422, `dev-clean`) from LibriSpeech:
Vassil Panayotov, Guoguo Chen, Daniel Povey and Sanjeev Khudanpur,
"Librispeech: an ASR corpus based on public domain audio books", ICASSP 2015,
<https://www.openslr.org/12/>, CC BY 4.0
(<https://creativecommons.org/licenses/by/4.0/>). Changes made: the recordings
were only measured, and reduced to these three numbers.

## Pronunciation

`src/text_rules.c` was trained on, and `tests/g2p_expected.txt` lists words
from:

| Source | Used for | Licence |
|---|---|---|
| [Britfone](https://github.com/JoseLlarena/Britfone) 3.0.1, copyright (c) 2017 Jose Llarena | British pronunciations | MIT: `licenses/Britfone.txt` |
| [CMUdict](https://github.com/cmusphinx/cmudict), the Carnegie Mellon University Pronouncing Dictionary, copyright (C) 1993-2015 Carnegie Mellon University | More words, converted from American to British pronunciation | BSD-style: `licenses/CMUdict.txt` |
| [FrequencyWords](https://github.com/hermitdave/FrequencyWords) by Hermit Dave, from OpenSubtitles 2018 | How common each word is: decided which words get their own entry | CC BY-SA 4.0 |

To the extent the pronunciation data is a work adapted from FrequencyWords,
it is offered under CC BY-SA 4.0.

## Published methods

| Source | Used for |
|---|---|
| Klatt (1980), JASA 67(3) | Resonators and the order they are connected in |
| Klatt & Klatt (1990), JASA 87(2) | Shape of the glottal pulse; pitch flutter |
| Klatt (1979); van Santen (1994) | Duration as a product of factors |
| Lisker & Abramson (1964) | Voice-onset times of stops |
| Cruttenden, *Gimson's Pronunciation of English* | Connected speech: linking r, assimilation, elision |
| Black, Lenzo & Pagel (1998) | Letter-to-sound by one decision tree per letter |
| Golomb (1966); Rice (1979); Schwartz & Kallick (1964) | Packing the tables |
| Fowler, Noll & Vo | The hash that finds exceptional words |
| Marsaglia (2003) | The noise generator |
