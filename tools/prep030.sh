#!/bin/sh
# The 030 machine's prep step: patch your own Mac IIsi ROM once, on your Mac,
# then flash the result once before flashing the firmware.
#
#   tools/prep030.sh path/to/IIsi.rom [RAM_MB] [OUT_BASE]
#   tools/flash.sh OUT_BASE.uf2            (or drag it onto the RP2350 drive)
#
# RAM_MB is the firmware's MAC030_RAM_MB (default 8).  OUT_BASE defaults to
# ../images/rom030, outside this repository: the output is derived from
# Apple's ROM and must never be committed or shared.

die() { echo "prep030.sh: $*" >&2; exit 1; }
[ $# -ge 1 ] && [ $# -le 3 ] || die "usage: $0 IIsi.rom [RAM_MB] [OUT_BASE]"
ROM=$1; RAM_MB=${2:-8}
cd "$(dirname "$0")/.." || exit 1
OUT=${3:-$(cd .. && pwd)/images/rom030}
mkdir -p "$(dirname "$OUT")" || die "can't create $(dirname "$OUT")"
make -C src/mac030 prep030 >/dev/null || die "build failed"
exec src/mac030/build/prep030 --ram-mb "$RAM_MB" "$ROM" "$OUT"
