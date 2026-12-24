# Holly

**A British English voice in under 60 KB.** Holly turns ordinary text into
speech. She is written in plain C99 and needs no operating system, libraries,
memory allocation, internet connection or neural network. She runs on a
desktop computer or inside a microcontroller.

| | |
|---|---|
| **Voice** | Southern English, male |
| **Size** | 58.6 KB of ROM and 8.0 KB of RAM on an ARM Cortex-M4F |
| **Speed** | About 300 times faster than real time on one core of a 2020 desktop PC (Intel i9-10900KF) |
| **Output** | 16-bit mono, 8,000 to 48,000 samples a second |
| **Language** | C99, usable from C++; also as [one header file](single/holly.h) |
| **Licence** | MIT for the code; the voice data has [its own terms](#training-data-and-licences) |

Holly is a *formant* synthesiser: she calculates speech from a model of the
throat and mouth instead of playing back recordings. She is clear, but she
sounds like a computer. If you need a voice that could pass for a person,
use a neural system thousands of times larger.

## Hear it

These were made by the program in this repository, unedited. Select a link
to download the file.

| Sample | What it says |
|---|---|
| [Introduction](https://github.com/crowdwave/holly/raw/main/samples/introduction.wav) | "Hello. My name is Holly. I am a small computer voice, and I fit in less than sixty kilobytes." |
| [Weather](https://github.com/crowdwave/holly/raw/main/samples/weather.wav) | A short forecast |
| [Numbers](https://github.com/crowdwave/holly/raw/main/samples/numbers.wav) | Dates, times and money |
| [Questions](https://github.com/crowdwave/holly/raw/main/samples/questions.wav) | Questions and answers |

The text of each is beside it in [`samples/`](samples).

## Get started

Download the program for your computer from the
[releases page](https://github.com/crowdwave/holly/releases/latest):

| Computer | File ending | Program size | Download size |
|---|---|---:|---:|
| Mac, Apple silicon or Intel (macOS 11 or later) | `macos-universal.tar.gz` | 252.0 KB | 154.2 KB |
| Windows, most PCs | `windows-x86_64.zip` | 166.9 KB | 116.9 KB |
| Windows on ARM | `windows-arm64.zip` | 96.8 KB | 84.4 KB |
| Linux, most PCs | `linux-x86_64.tar.gz` | 138.3 KB | 104.9 KB |
| Linux, 64-bit ARM (Raspberry Pi with a 64-bit system) | `linux-arm64.tar.gz` | 140.3 KB | 109.1 KB |
| Linux, 32-bit ARMv7 (Raspberry Pi 2 or later with a 32-bit system) | `linux-armv7.tar.gz` | 129.2 KB | 100.8 KB |
| Linux, 64-bit RISC-V | `linux-riscv64.tar.gz` | 139.9 KB | 112.2 KB |

Sizes are for version 1.0.0, with 1 KB as 1,000 bytes. Each program holds the
whole voice. It is larger than the 58.6 KB engine because it also has the
command-line options, WAV writing and, on Linux and Windows, C library code
built in. The Mac file holds two programs, one for each kind of Mac.

The Mac and Linux programs have been checked to produce identical speech. The
Windows ones have been built but not yet tested on Windows.

The program is one file and needs nothing else: the voice is inside it. The
other files in the download are instructions and licences.

Unpack it, open a terminal in its folder and run:

```sh
./holly --text "Good morning." --wav hello.wav
```

On Windows, type `holly.exe` in place of `./holly`. Then play `hello.wav`.

The programs are not signed, so macOS may refuse to open a downloaded copy.
If you trust it, run `xattr -d com.apple.quarantine holly` in its folder.
Windows may show a similar warning. You can also
[build it yourself](BUILD.md), which takes a few seconds:

```sh
git clone https://github.com/crowdwave/holly
cd holly
make
build/holly --text "Good morning." --wav hello.wav
```

## Using the program

```sh
holly --text "The train leaves at 10:30." --wav train.wav     # speak some text
holly --stdin --wav book.wav < book.txt                       # read a whole file
holly --text "Slower and deeper." --speed 80 --pitch 85 --wav slow.wav
holly --text "Good morning." --dump                           # show the phonemes
holly --phonemes "HH AX0 L OW1 ." --wav hello.wav              # speak phonemes
```

| Option | Meaning |
|---|---|
| `--text TEXT` | The text to speak |
| `--stdin` | Read the text from standard input |
| `--phonemes PHONES` | Speak phonemes, named as in [`src/phonemes.h`](src/phonemes.h) |
| `--wav FILE` | The file to write |
| `--rate HZ` | Samples a second, 8000 to 48000. Default 24000, the rate the voice was made for |
| `--speed PCT` | Speaking speed, 50 to 200. Default 100 |
| `--pitch PCT` | Pitch, 50 to 200. Default 100 |
| `--raw` | Write bare 16-bit little-endian samples with no WAV header |
| `--dump` | Print the phonemes |
| `--help`, `--version` | Show a summary, or the version |

Holly writes files; she does not play them. To speak aloud, follow the
command with `afplay hello.wav` on a Mac or `aplay hello.wav` on most Linux
systems.

### What she can read

- Words, using British pronunciations. Common words with unusual spellings
  are listed; the rest are worked out from their letters.
- Numbers, ordinals, years, decimals, percentages, money (`£5.50`), times
  (`9:30`) and dates (`5 November`).
- Common abbreviations such as Dr, Mrs, St and etc, and initials such as BBC.
- Punctuation, for pauses and tone. A word in CAPITALS is emphasised.
- Words that depend on context, such as "I will *record* a *record*".

Text should be plain English. Apart from `£`, which must be in UTF-8, Holly
treats characters outside ASCII as spaces. Type apostrophes and quotation
marks as `'` and `"`, not the curly kind.

### What to expect

- About one word in 67 of ordinary text is mispronounced. Names and rare
  words are wrong more often.
- She does not understand what she reads, so the delivery is even, whatever
  the subject.
- There is one voice, in one language.

## Using Holly in your own program

The easiest way is the single file, [`single/holly.h`](single/holly.h). Copy
it into your project. In **exactly one** C file, write:

```c
#define HOLLY_IMPLEMENTATION
#include "holly.h"
```

Any other file, C or C++, just includes it. Holly passes you the speech in
5-millisecond pieces, and you decide where they go:

```c
static holly_t voice;       /* all the memory she uses: about 8 KB */

static void on_pcm(void *user, const int16_t *samples, unsigned count)
{
    /* send the samples to a speaker, a file or a network */
}

if (holly_init(&voice, 24000) == 0)
    holly_speak_text(&voice, "Good morning.", on_pcm, NULL);
```

[`examples/hello.c`](examples/hello.c) is a complete program that writes a
WAV file.

| Function | Purpose |
|---|---|
| `holly_init` | Prepare a voice at a sample rate. Returns 0, or -1 if the rate is outside 8,000 to 48,000 |
| `holly_speak_text` | Speak text that ends with a zero byte |
| `holly_speak_text_n` | Speak a given number of bytes of text |
| `holly_speak_phonemes` | Speak phonemes |
| `holly_set_speed`, `holly_set_pitch` | 50 to 200 per cent |
| `holly_reset` | Clear the voice's state before unrelated speech |

The calls return when all the speech has been passed on. Each `holly_t` is
independent, so several can be used at once. To use the separate source files
instead, see [BUILD.md](BUILD.md).

### What the hardware needs

- A 32-bit or larger processor with IEEE 754 floating point. The code checks
  this when it compiles. Without floating-point hardware she may be too slow
  for live speech; this has not been measured.
- About 60 KB of ROM and 8 KB of RAM, plus stack.

## How it works

```
text -> words -> phonemes -> timing and pitch -> movements -> sound
```

1. **Words.** Numbers, dates and abbreviations are written out (`src/text.c`).
2. **Phonemes.** Each letter has a small decision tree that chooses its sound
   from the letters around it. A packed list corrects 1,179 words the trees
   get wrong.
3. **Timing and pitch.** Each sound gets a length and each vowel a pitch,
   from rules fitted to recordings (`src/prosody.c`).
4. **Movements.** For every 5 ms, compact tables say where the resonances of
   the throat and mouth are, how they are moving from the last sound to the
   next, and how much voice, breath and hiss there is
   (`src/movement_tables.c`).
5. **Sound.** A model of the vocal cords and a noise source are passed through
   filters set to those resonances (`src/synth.c`).

## How she was trained

There is no neural network. The tables were made beforehand, in four jobs:

1. **Pronunciation:** decision trees learned British spelling-to-sound rules
   from open dictionaries.
2. **Timing:** the length of each sound was fitted to 194,739 sounds found in
   the recordings.
3. **Pitch:** a small tree learned how pitch rises and falls, from 78,997 vowels.
4. **Voice:** a copy of the synthesiser spoke the same words as the recordings.
   Its 68,040 settings were nudged 6,000 times to bring its sound closer to
   theirs, ignoring differences too quiet to hear.

The final version was then chosen by ear and packed to half its size without
changing the sound. **[TRAINING.md](TRAINING.md)** has the full account: data,
methods, every setting, results and what did not work. The training scripts
themselves are not in this repository.

## Training data and licences

**Holly's voice was fitted to open speech recordings published by Google:**

> **[Crowdsourced high-quality UK and Ireland English Dialect speech data set](https://www.openslr.org/83/)** (OpenSLR 83).
> Copyright 2018, 2019 Google, Inc.
> Licensed under **[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)**
> (Creative Commons Attribution-ShareAlike).

Only the southern English male part was used: 4,331 recordings by 29
volunteers. They were reduced to averages, so Holly does not imitate any one
of them, and no recordings are included here.

| Data | Used for | Licence |
|---|---|---|
| [OpenSLR 83](https://www.openslr.org/83/), Google | The voice, timing and pitch | CC BY-SA 4.0 |
| [Britfone](https://github.com/JoseLlarena/Britfone), Jose Llarena | British pronunciations | MIT |
| [CMUdict](https://github.com/cmusphinx/cmudict), Carnegie Mellon University | Extra words, converted to British | BSD-style |
| [FrequencyWords](https://github.com/hermitdave/FrequencyWords), Hermit Dave | How common each word is | CC BY-SA 4.0 |
| [LibriSpeech](https://www.openslr.org/12/), one American speaker | Three general voice settings from an earlier version | CC BY 4.0 |

**What this means for you.** The code is under the [MIT licence](LICENSE):
use it for anything, and keep the copyright notice. The voice and
pronunciation tables are numbers derived from the data above. To the extent
they count as adapted from the CC BY-SA sources, they are offered under
CC BY-SA 4.0, which asks you to credit the source and share changes to that
data under the same terms. Whether tables of this kind do count is not
settled, so take advice if it matters to your product.
[CREDITS.md](CREDITS.md) has the full attribution to copy.

## Repository

| Path | Contents |
|---|---|
| `include/`, `src/` | The engine and the command-line program |
| `single/holly.h` | The engine as one file, generated from the above |
| `examples/` | A small program that uses it |
| `samples/` | Speech made by Holly |
| `tests/`, `tools/` | Tests, and the scripts for sizes and releases |
| [BUILD.md](BUILD.md) | Building, testing and releasing |
| [TRAINING.md](TRAINING.md) | How the voice was made |
| [CREDITS.md](CREDITS.md), `licenses/` | Data sources, papers and licences |

Bug reports are welcome, especially mispronounced words: please give the
word and how it should sound.
