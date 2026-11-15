#!/bin/sh
# Build the Mac IIpi firmware for the Adafruit Fruit Jam.
#
#   ./build.sh                 the firmware, in build/ (build/mac-iipi.uf2)
#   ./build.sh -p              with a MIPS report on the UART once a second, in build_perf/
#   ./build.sh -- -DOPTION=V   extra CMake settings (see CMakeLists.txt), e.g.
#                              -DMAC030_CHIME= (no chime) or
#                              -DUART=1 -DUART_TX=8 -DUART_RX=9 (debug UART on D8/D9)
#
# Needs the Pico SDK at ../pico-sdk (or PICO_SDK_PATH) and arm-none-eabi-gcc.
set -e

DIR=build
PERF=OFF
while getopts "hp" o; do
    case "$o" in
    (p) PERF=ON; DIR=build_perf ;;
    (*) sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
    esac
done
shift $((OPTIND-1))

cd "$(dirname "$0")"
SDK=${PICO_SDK_PATH:-$(cd .. && pwd)/pico-sdk}
[ -d "$SDK" ] || { echo "build.sh: no Pico SDK at $SDK (set PICO_SDK_PATH)" >&2; exit 1; }

set -x
rm -rf "./$DIR"
cmake -S . -B "$DIR" \
    -DPICO_SDK_PATH="$SDK" \
    -DPICOTOOL_FETCH_FROM_GIT_PATH="$(pwd)/picotool" \
    -DBOARD=adafruit_fruit_jam -DPICO_BOARD=adafruit_fruit_jam \
    -DBOARD_FILE=boards/adafruit_fruit_jam.c \
    -DPERF_STATS=$PERF \
    "$@"
make -C "$DIR" -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
