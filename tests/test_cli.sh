#!/bin/sh
# CLI behaviour: determinism, WAV sample count, error on bad output path,
# phoneme mode, every corpus line renders, written forms, homographs.
set -e
BIN="$1"
OUT=build/cli_test
mkdir -p "$OUT"
"$BIN" --text "Hello, this is a new tiny voice." --wav "$OUT/a.wav"
"$BIN" --text "Hello, this is a new tiny voice." --wav "$OUT/b.wav"
cmp "$OUT/a.wav" "$OUT/b.wav" || { echo "test_cli: output not deterministic"; exit 1; }
# header data size must equal file size - 44
python3 - "$OUT/a.wav" <<'PY'
import sys, struct, os
p = sys.argv[1]; b = open(p, "rb").read()
assert b[:4] == b"RIFF" and b[8:12] == b"WAVE"
riff, data = struct.unpack("<I", b[4:8])[0], struct.unpack("<I", b[40:44])[0]
assert riff == len(b) - 8 and data == len(b) - 44, (riff, data, len(b))
assert data % 2 == 0 and data > 16000, data
PY
"$BIN" --phonemes "HH AX0 L OW1 ." --wav "$OUT/p.wav"
if "$BIN" --text "x" --wav "$OUT/no/such/dir.wav" 2>/dev/null; then echo "test_cli: should fail on bad path"; exit 1; fi
if "$BIN" --wav "$OUT/x.wav" 2>/dev/null; then echo "test_cli: should fail without input"; exit 1; fi
n=0
grep -v '^#' tests/utterances.txt | while IFS= read -r line; do
    "$BIN" --text "$line" --wav "$OUT/line.wav" || { echo "test_cli: failed on: $line"; exit 1; }
done
"$BIN" --stdin --wav "$OUT/stdin.wav" < tests/utterances.txt
# written forms are read like their spelt-out equivalents (tests/reading.txt)
grep -v '^#' tests/reading.txt | while IFS='|' read -r written spoken; do
    a=$("$BIN" --text "$written" --dump)
    b=$("$BIN" --text "$spoken" --dump)
    [ "$a" = "$b" ] || { echo "test_cli: '$written' read as:"; echo "$a"; echo "expected (from '$spoken'):"; echo "$b"; exit 1; }
done
# a homograph follows the word before it: verb after "will", noun after "a"
h=$("$BIN" --text "I will record a record." --dump)
v=$(echo "$h" | awk -F' - ' '{print $3}')
n=$(echo "$h" | awk -F' - ' '{sub(/ \.$/, "", $5); print $5}')
[ -n "$v" ] && [ "$v" != "$n" ] || { echo "test_cli: homograph not resolved: $h"; exit 1; }
# short all-capitals words that are not words are said letter by letter
h=$("$BIN" --text "The BBC." --dump)
[ "$h" = "DH AX0 - B IY1 B IY1 S IY1 ." ] || { echo "test_cli: initialism: $h"; exit 1; }
"$BIN" --text "rate test" --rate 16000 --wav "$OUT/r.wav"
# numbers that are not whole numbers in range are refused, not guessed at
for bad in "--rate 16k" "--rate 96000" "--rate 800" "--rate -1" "--speed fast" "--voice oq=0" "--voice rq=nan" \
           "--voice oq" "--voice wobble=1"; do
    # shellcheck disable=SC2086  # the option and its value are two words
    if "$BIN" --text "x" $bad --wav "$OUT/bad.wav" 2>/dev/null; then echo "test_cli: should refuse $bad"; exit 1; fi
done
"$BIN" --text "voice test" --voice oq=0.6,rq=0.04,breath=-28 --wav "$OUT/v.wav"
"$BIN" --text "speed test" --speed 150 --pitch 80 --wav "$OUT/s.wav"
echo "test_cli: ok"
