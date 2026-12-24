#!/bin/sh
# The speech is, sample for sample, what tests/golden.txt records: a change that alters it must say so by changing
# that file.  usage: test_golden.sh PROGRAM OUT_DIR [--record]
set -e
mkdir -p "$2"
for rate in 16000 24000; do
    "$1" --stdin --rate $rate --raw --wav "$2/golden_$rate.raw" < tests/utterances.txt
    python3 -c 'import hashlib, sys; print(sys.argv[1], hashlib.sha256(open(sys.argv[2], "rb").read()).hexdigest())' \
        $rate "$2/golden_$rate.raw"
done > "$2/golden.txt"
if [ "$3" = --record ]; then cp "$2/golden.txt" tests/golden.txt; fi
cmp "$2/golden.txt" tests/golden.txt || { echo "test_golden: the speech has changed"; exit 1; }
echo "test_golden: ok"
