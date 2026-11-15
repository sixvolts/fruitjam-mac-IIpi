#!/bin/sh
# Patch your own Mac IIsi ROM for the Mac IIpi, once, on your computer, then
# flash the result (rom030.uf2) to the Fruit Jam.  See the README.
#
#   tools/prep030.sh path/to/IIsi.rom [RAM_MB] [OUT_BASE]
#
# RAM_MB is the firmware's MAC030_RAM_MB (default 8).  OUT_BASE defaults to
# ../images/rom030 (next to this repository, outside it): the output is made
# from Apple's ROM and must never be committed or shared.

die() { echo "prep030.sh: $*" >&2; exit 1; }
[ $# -ge 1 ] && [ $# -le 3 ] || die "usage: $0 IIsi.rom [RAM_MB] [OUT_BASE]"
RAM_MB=${2:-8}
# Paths as given, from where you ran this; then work from the repository
abs() { case $1 in /*) echo "$1" ;; *) echo "$(pwd)/$1" ;; esac; }
[ -f "$1" ] || die "no ROM file at $1"
ROM=$(abs "$1")
[ -n "$3" ] && OUT=$(abs "$3")
cd "$(dirname "$0")/.." || exit 1
OUT=${OUT:-$(cd .. && pwd)/images/rom030}
echo "prep030.sh: building the patcher (the first time takes a minute)..."
make -C src/mac030 prep030 >/dev/null || die "build failed"
mkdir -p "$(dirname "$OUT")" || die "can't create $(dirname "$OUT")"
exec src/mac030/build/prep030 --ram-mb "$RAM_MB" "$ROM" "$OUT"
