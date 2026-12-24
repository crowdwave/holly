#!/bin/sh
# Runs the Cortex-M4 build under QEMU (mps2-an386) with semihosting and
# checks that its raw PCM is byte-identical to the host build's output for
# the same input.  usage: tools/qemu_check.sh build/quality64/holly_arm.elf build/holly
#
# All files go into a fresh directory under $TMPDIR (the OS cleans those
# up); the script never deletes anything.  The directory is printed so a
# failure can be inspected.
set -e
STACK_LIMIT=3072    # bytes: three quarters of the stack in tools/rom.ld
ELF="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
HOST="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
TEXT="The quick brown fox jumps over the lazy dog. Is this a question? One, two, three."
PHON="HH AX0 L OW1 . P IY1 - B IY1 - T AY1 - D AY1 ?"
QDIR="$(mktemp -d "${TMPDIR:-/tmp}/holly-qemu.XXXXXX")"
# QEMU option syntax: a literal comma inside a value is written ",,"
QTEXT="$(printf '%s' "$TEXT" | sed 's/,/,,/g')"
QPHON="$(printf '%s' "$PHON" | sed 's/,/,,/g')"
echo "qemu-check: working in $QDIR"
cd "$QDIR"
mkdir text phon
# the harness always writes ./qemu_out.raw, so each run gets its own subdirectory
( cd text && qemu-system-arm -M mps2-an386 -cpu cortex-m4 -nographic \
    -semihosting-config enable=on,target=native,arg="$QTEXT" -kernel "$ELF" >qemu.log 2>&1 ) || true
"$HOST" --text "$TEXT" --raw --wav text/host.raw
( cd phon && qemu-system-arm -M mps2-an386 -cpu cortex-m4 -nographic \
    -semihosting-config enable=on,target=native,arg="-p $QPHON" -kernel "$ELF" >qemu.log 2>&1 ) || true
"$HOST" --phonemes "$PHON" --raw --wav phon/host.raw
status=0
for k in text phon; do
    if [ -f "$k/qemu_out.raw" ] && cmp -s "$k/qemu_out.raw" "$k/host.raw"; then
        echo "qemu-check $k: identical ($(wc -c < "$k/qemu_out.raw" | tr -d ' ') bytes)"
    else
        echo "qemu-check $k: DIFFER or missing (see $QDIR/$k)"
        status=1
    fi
    # tools/rom.ld gives the stack 4096 bytes, and below it lies the engine's own memory: a stack that outgrew it
    # would corrupt the voice without a word
    used=$(sed -n 's/.*stack used: 0*\([0-9]*\) bytes.*/\1/p' "$k/qemu.log")
    if [ -n "$used" ] && [ "$used" -le "$STACK_LIMIT" ]; then
        echo "qemu-check $k: $used bytes of stack (limit $STACK_LIMIT)"
    else
        echo "qemu-check $k: stack ${used:-not reported}, limit $STACK_LIMIT"
        status=1
    fi
done
exit $status
