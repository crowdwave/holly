# Building Holly

## The quick way

You need a C compiler (clang or gcc) and `make`. There are no libraries to
install.

| System | How to get them |
|---|---|
| macOS | `xcode-select --install` |
| Debian, Ubuntu, Raspberry Pi OS | `sudo apt install build-essential` |
| Fedora | `sudo dnf install gcc make` |
| Windows | [MSYS2](https://www.msys2.org), or no `make` at all: see below |

```sh
git clone https://github.com/crowdwave/holly
cd holly
make
build/holly --text "Good morning." --wav hello.wav
```

## Without make

Holly is ten C files and needs no configuration. Any C99 compiler will do:

```sh
cc -std=c99 -Os -ffp-contract=off src/*.c -o holly
```

On Windows with MinGW-w64, or with [Zig](https://ziglang.org), which includes
a C compiler:

```sh
gcc -std=c99 -Os -ffp-contract=off src/*.c -o holly.exe
zig cc -std=c99 -Os -ffp-contract=off src/*.c -o holly.exe
```

In `cmd.exe` and PowerShell, `src/*.c` may need to be written out as the ten
file names. Microsoft's own compiler has not been tried.

`-ffp-contract=off` makes every machine produce exactly the same samples.
Holly works without it, but the samples may differ slightly. Do not use
`-ffast-math`.

## In your own project

Compile these eight files and put `include/` on the include path:

```
src/dsp.c src/phonemes.c src/synth.c src/prosody.c
src/movement_tables.c src/text.c src/text_rules.c src/holly.c
```

To build the example:

```sh
cc -std=c99 -Os -ffp-contract=off -Iinclude examples/hello.c src/dsp.c \
    src/phonemes.c src/synth.c src/prosody.c src/movement_tables.c \
    src/text.c src/text_rules.c src/holly.c -o hello
./hello                     # writes hello.wav
```

`src/main.c` and `src/wav.c` are only for the command-line program.

Define `HOLLY_EMBEDDED=1` when building for a device. It leaves out the
analysis hooks and makes every table constant so that it stays in ROM. Every
file that includes `holly.h` must be compiled with the same setting.

## For a microcontroller

```sh
make arm                    # needs arm-none-eabi-gcc and python3
```

This builds for a Cortex-M4F, prints the ROM and RAM used by each file, and
fails if the engine exceeds 64 KB. `tools/arm_stub.c` and `tools/rom.ld` are
a complete bare-metal program and linker script to start from. The flags that
matter are:

```
-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 -Os
-ffunction-sections -fdata-sections -ffreestanding
-ffp-contract=off -DHOLLY_EMBEDDED=1        and, when linking, -Wl,--gc-sections
```

The ARM build has been run in an emulator, not timed on a real chip.

## Checks

```sh
make test                   # needs python3
make check                  # everything below, in about 20 seconds
```

| Target | Checks | Also needs |
|---|---|---|
| `test` | The arithmetic, WAV writer, 4,351 pronunciations and command line; 900 random or damaged inputs; and that the speech matches `tests/golden.txt` sample for sample | `python3` |
| `sanitize` | The tests again, watching for memory errors and undefined behaviour | |
| `lint` | Static analysis | `cppcheck` |
| `analyze` | gcc's path analysis of the ARM build | `arm-none-eabi-gcc` |
| `standards` | The code as C11, C17 and C23; the public header from C++; the example using only the public header | |
| `qemu-check` | The ARM build makes exactly the same speech as the desktop one, in under 64 KB of ROM and 3 KB of stack | `arm-none-eabi-gcc`, `qemu-system-arm` |
| `scripts` | The shell and Python scripts | `shellcheck`, `uvx` |
| `secrets` | No password or key anywhere in the history | `gitleaks` |

`make check` runs them all at once, with a log for each in `build/gate/`. A
check whose tool is missing counts as a failure.

If you mean to change how Holly sounds, `make examples` records the new speech
and makes the [page of examples](https://crowdwave.github.io/holly/) again from
`docs/examples.tsv`. It needs `lame`. The tests fail if that page was made with
any other voice.

To run the checks automatically in your clone:

```sh
make hooks
```

Each commit then has the quick ones, and is refused if it adds a file over
1 MB, a password, or a path from your own computer. Each push has all of them,
unless it changes only documents.

Warnings are errors, and the full list is at the top of the `Makefile`.

`CC`, `CXX` and `ARMCC` choose other compilers, for example `make CC=clang`.

## Release builds

```sh
sh tools/release.sh
```

This runs every check, then writes an archive for each platform, with
checksums and a table of sizes, to `dist/`. It refuses to run with uncommitted
changes. Programs are built for size (`-Os`). It uses
Zig to build for every platform from one machine. Install
[uv](https://docs.astral.sh/uv/) and the script fetches Zig for that run, or
set `ZIG` to the path of your own copy. The macOS program is built only on a
Mac.

The version number is `HOLLY_VERSION` in `src/main.c`.
