#!/bin/sh
# The one-file engine (first argument) speaks as the many-file one (second) does, sample for sample, and leaves no
# name but the public functions to the linker.
set -e
SINGLE="$1"
BIN="$2"
OBJECT="$3"
OUT=$(dirname "$SINGLE")
for rate in 16000 24000; do
    for text in tests/utterances.txt tests/reading.txt; do
        "$SINGLE" $rate < "$text" > "$OUT/single.pcm"
        "$BIN" --stdin --rate $rate --raw --wav "$OUT/many.pcm" < "$text"
        [ -s "$OUT/single.pcm" ] || { echo "test_single: no samples"; exit 1; }
        cmp "$OUT/single.pcm" "$OUT/many.pcm" || { echo "test_single: $text at $rate Hz differs"; exit 1; }
    done
done
others=$(nm -g "$OBJECT" | awk 'NF == 3 { sub(/^_/, "", $3); print $3 }' | grep -vE '^(main|holly_(init|reset|set_speed|set_pitch|speak_text|speak_text_n|speak_phonemes))$' || true)
[ -z "$others" ] || { echo "test_single: names left visible: $others"; exit 1; }
echo "test_single: ok"
