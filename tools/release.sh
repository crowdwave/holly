#!/bin/sh
# Builds the command-line program for every released platform into dist/VERSION/, with checksums.
#   sh tools/release.sh        on macOS, for all of them; on Linux, for all but macOS
# Zig supplies the compiler and C library for each platform.  Set ZIG if it is installed; otherwise uvx fetches it
# for this run only.
set -e
cd "$(dirname "$0")/.."
ZIG=${ZIG:-uvx --from ziglang==0.17.1 python-zig}
VERSION=$(sed -n 's/^#define HOLLY_VERSION "\(.*\)"/\1/p' src/main.c)
OUT=dist/$VERSION
if [ -e "$OUT" ]; then echo "$OUT exists: move it away first"; exit 1; fi
mkdir -p "$OUT"
SOURCES=$(ls src/*.c)
FLAGS="-std=c99 -O2 -Wall -Wextra -Werror -ffp-contract=off -fno-fast-math -s"

pack() {        # pack PLATFORM PROGRAM: the program with its licences and instructions
    dir=$OUT/holly-$VERSION-$1
    cp README.md TRAINING.md LICENSE CREDITS.md "$dir/"
    cp -R licenses "$dir/"
    case $1 in
        windows-*) (cd "$OUT" && python3 -m zipfile -c "holly-$VERSION-$1.zip" "holly-$VERSION-$1") ;;
        *) python3 - "$dir" <<'PY' ;;
import os, sys, tarfile
def nobody(entry):              # the builder's name and number stay out of the archive
    entry.uid = entry.gid = 0
    entry.uname = entry.gname = ""
    return entry
with tarfile.open(sys.argv[1] + ".tar.gz", "w:gz") as archive:
    archive.add(sys.argv[1], os.path.basename(sys.argv[1]), filter=nobody)
PY
    esac
}

build() {       # build PLATFORM ZIG_TARGET PROGRAM
    mkdir -p "$OUT/holly-$VERSION-$1"
    # shellcheck disable=SC2086  # flags, sources and the zig command are lists of words
    $ZIG cc -target "$2" $FLAGS $SOURCES -o "$OUT/holly-$VERSION-$1/$3"
    pack "$1"
}

build linux-x86_64 x86_64-linux-musl holly
build linux-arm64 aarch64-linux-musl holly
build linux-armv7 arm-linux-musleabihf holly
build linux-riscv64 riscv64-linux-musl holly
build windows-x86_64 x86_64-windows-gnu holly.exe
build windows-arm64 aarch64-windows-gnu holly.exe
if [ "$(uname)" = Darwin ]; then
    mkdir -p "$OUT/holly-$VERSION-macos-universal"
    # shellcheck disable=SC2086
    cc -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 -std=c99 -O2 -Wall -Wextra -Werror -ffp-contract=off $SOURCES \
        -o "$OUT/holly-$VERSION-macos-universal/holly"
    pack macos-universal
fi
(cd "$OUT" && shasum -a 256 ./*.tar.gz ./*.zip | sed 's# \./# #' > SHA256SUMS)
cat "$OUT/SHA256SUMS"
