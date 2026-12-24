# Holly build (BUILD.md).
#   make            host binary build/holly
#   make test       host unit tests
#   make lint       cppcheck over every source
#   make scripts    shellcheck and ruff over every script
#   make secrets    gitleaks over the whole history
#   make sanitize   the tests again under the address and undefined-behaviour sanitizers
#   make standards  the sources as C11, C17 and C23, and the public header as C++
#   make analyze    gcc's path-sensitive analyzer over the engine, as built for the target
#   make arm        Cortex-M4F size build + size report
#   make check      every gate, the independent ones at once (BUILD.md describes each)
#   make hooks      run the gates before every commit and push from this clone

CC      ?= cc
ARMCC   ?= arm-none-eabi-gcc
ARMSIZE ?= arm-none-eabi-size
ARMNM   ?= arm-none-eabi-nm

# Warnings both compilers know (clang on the host, gcc for the target); BUILD.md lists them.
STD  = -std=c99
WARN = -Wall -Wextra -Werror -Wpedantic -Wshadow -Wundef -Wpointer-arith -Wcast-align -Wcast-qual \
       -Wstrict-prototypes -Wmissing-prototypes -Wmissing-declarations -Wold-style-definition -Wredundant-decls \
       -Wdouble-promotion -Wfloat-conversion -Wconversion -Wsign-conversion \
       -Wvla -Wswitch-enum -Wwrite-strings -Wformat=2 -Wnull-dereference -Wimplicit-fallthrough \
       -Wunused-macros -Wmissing-include-dirs
# gcc only: the target build adds them
GCC_WARN = -Wlogical-op -Wduplicated-cond -Wduplicated-branches -Wjump-misses-init \
           -Wshift-overflow=2 -Wshift-negative-value -Wstrict-overflow=2
# No FMA contraction and no fast-math: host and target PCM must be bit-identical.
FPFLAGS = -ffp-contract=off -fno-fast-math
# For size: the voice runs hundreds of times faster than speech either way.
CFLAGS  ?= -Os $(STD) $(WARN) $(FPFLAGS)
# Where the host binary and the tests are built: `make sanitize` builds a second set of its own.
BUILD   ?= build

ENGINE_SRC = src/dsp.c src/phonemes.c src/synth.c src/prosody.c src/movement_tables.c src/text.c src/text_rules.c src/holly.c
HOST_SRC   = $(ENGINE_SRC) src/wav.c src/main.c

all: $(BUILD)/holly

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/holly: $(HOST_SRC) include/*.h src/*.h Makefile | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $(HOST_SRC)

# ---- Cortex-M4F deployment build ------------------------------------
# bench_size.py counts text+rodata+data of the engine objects; the QEMU
# harness object is reported separately and excluded.
ARMFLAGS = -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 \
           -Os -ffunction-sections -fdata-sections -fno-unwind-tables \
           -fno-asynchronous-unwind-tables -fno-common -ffreestanding \
           -nostdlib $(STD) $(WARN) $(GCC_WARN) $(FPFLAGS) -DHOLLY_EMBEDDED=1
ARM_ENGINE = src/dsp.c src/phonemes.c src/synth.c src/prosody.c src/movement_tables.c src/text.c src/holly.c

ROM_LIMIT = 65536

arm:
	$(MAKE) arm-profile PROFILE=quality64 PDEFS= RULES=src/text_rules.c LIMIT=$(ROM_LIMIT)

arm-profile:
	mkdir -p build/$(PROFILE)
	for f in $(ARM_ENGINE) $(RULES); do \
	    $(ARMCC) $(ARMFLAGS) $(PDEFS) -c $$f -o build/$(PROFILE)/$$(basename $$f .c).o || exit 1; done
	$(ARMCC) $(ARMFLAGS) -c tools/arm_stub.c -o build/$(PROFILE)/arm_stub.o
	$(ARMCC) $(ARMFLAGS) $(PDEFS) -Wl,--gc-sections -Wl,-Map=build/$(PROFILE)/arm.map -T tools/rom.ld \
	    -o build/$(PROFILE)/holly_arm.elf build/$(PROFILE)/*.o -lgcc
	$(ARMSIZE) -A build/$(PROFILE)/holly_arm.elf > build/$(PROFILE)/arm.size
	python3 tools/bench_size.py build/$(PROFILE)/holly_arm.elf build/$(PROFILE)/arm.map \
	    build/$(PROFILE)/arm.size --profile $(PROFILE) --limit $(LIMIT) | tee build/$(PROFILE)/size_report.txt

# Run the quality64 ARM build under QEMU and compare its PCM with the host's.
qemu-check: build/holly arm
	sh tools/qemu_check.sh build/quality64/holly_arm.elf build/holly

# The tests check the engine's own arithmetic against the maths library; the engine itself links without it.
TEST_LIBS = -lm

test: $(BUILD)/holly
	$(CC) $(CFLAGS) -o $(BUILD)/test_dsp tests/test_dsp.c src/dsp.c src/synth.c src/phonemes.c src/prosody.c src/movement_tables.c $(TEST_LIBS)
	$(CC) $(CFLAGS) -o $(BUILD)/test_wav tests/test_wav.c src/wav.c $(TEST_LIBS)
	$(CC) $(CFLAGS) -o $(BUILD)/test_phonemes tests/test_phonemes.c src/phonemes.c $(TEST_LIBS)
	$(CC) $(CFLAGS) -o $(BUILD)/test_text tests/test_text.c $(ENGINE_SRC) $(TEST_LIBS)
	$(BUILD)/test_dsp && $(BUILD)/test_wav && $(BUILD)/test_phonemes && $(BUILD)/test_text
	$(CC) $(CFLAGS) -o $(BUILD)/test_fuzz tests/test_fuzz.c $(ENGINE_SRC)
	$(BUILD)/test_fuzz tests/utterances.txt
	sh tests/test_cli.sh $(BUILD)/holly $(BUILD)/cli_test
	sh tests/test_golden.sh $(BUILD)/holly $(BUILD)/cli_test

# After a deliberate change to the voice: record the new speech, and make the page of examples again.
golden: $(BUILD)/holly
	sh tests/test_golden.sh $(BUILD)/holly $(BUILD)/cli_test --record

examples: golden
	python3 tools/examples.py $(BUILD)/holly

# ---- code quality gates (BUILD.md) --------------------------------------------
# cppcheck: defects, not style.  A finding is fixed, or suppressed at its line under a comment giving the reason.
lint:
	cppcheck --quiet --error-exitcode=1 --std=c99 --enable=warning,performance,portability --inline-suppr \
	    -Iinclude -Isrc $(HOST_SRC) tests/*.c
	cppcheck --quiet --error-exitcode=1 --std=c99 --enable=warning,performance,portability --inline-suppr \
	    -DHOLLY_EMBEDDED=1 -Iinclude -Isrc $(ENGINE_SRC)

# Every test again with the sanitizers on; any report ends the run.
SANITIZE = -fsanitize=address,undefined,float-divide-by-zero -fno-sanitize-recover=all -fno-omit-frame-pointer -g
sanitize:
	$(MAKE) test BUILD=build/sanitize CFLAGS="-O1 $(STD) $(WARN) $(FPFLAGS) $(SANITIZE)"

# The sources mean the same under the later standards, and a C++ program can include and link the public header
# with nothing of the tree on its include path but copies of the two files under include/.  The example is built
# the same way, so it can use nothing but the public API.
standards: | $(BUILD)
	for std in c11 c17 c2x; do \
	    $(CC) -std=$$std $(WARN) $(FPFLAGS) -fsyntax-only $(HOST_SRC) tests/*.c || exit 1; done
	mkdir -p $(BUILD)/cxx/installed
	cp include/holly.h include/holly_state.h $(BUILD)/cxx/installed/
	printf '#include "holly.h"\nint main() { static holly_t engine; return holly_init(&engine, HOLLY_RATE_MIN); }\n' \
	    > $(BUILD)/cxx/header_check.cpp
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I$(BUILD)/cxx/installed -c $(BUILD)/cxx/header_check.cpp -o $(BUILD)/cxx/header_check.o
	for f in $(ENGINE_SRC); do \
	    $(CC) $(CFLAGS) -c $$f -o $(BUILD)/cxx/$$(basename $$f .c).o || exit 1; done
	$(CXX) -o $(BUILD)/cxx/header_check $(BUILD)/cxx/header_check.o $(patsubst src/%.c,$(BUILD)/cxx/%.o,$(ENGINE_SRC))
	$(BUILD)/cxx/header_check
	$(CC) $(CFLAGS) -I$(BUILD)/cxx/installed -o $(BUILD)/cxx/hello examples/hello.c $(ENGINE_SRC)
	cd $(BUILD)/cxx && ./hello

# gcc's analyzer follows paths through the code (null dereference, use of an uninitialised value, out-of-bounds
# access) in the configuration the target runs.
analyze: | $(BUILD)
	for f in $(ARM_ENGINE) src/text_rules.c; do \
	    $(ARMCC) $(ARMFLAGS) -fanalyzer -c $$f -o $(BUILD)/analyze.o || exit 1; done

# The scripts: shellcheck, and ruff at a fixed version so that every machine finds the same.
RUFF = uvx ruff@0.17.5
scripts:
	shellcheck tools/*.sh tests/*.sh tools/githooks/*
	$(RUFF) format --check --line-length 120 tools
	$(RUFF) check --line-length 120 tools

secrets:
	gitleaks git --no-banner --log-level error .

check:
	sh tools/gate.sh full

hooks:
	git config core.hooksPath tools/githooks

clean:
	rm -rf build

.PHONY: all golden examples arm arm-profile qemu-check test lint scripts secrets sanitize standards analyze check hooks clean
