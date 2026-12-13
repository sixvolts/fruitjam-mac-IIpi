#!/bin/sh
# Mac Studio host validation suite for Mac IIpi.
#
# Runs all host unit tests (including 68030 CPU flags/ops/MOVEM/A-trap/glue),
# board-code host tests, ROM patcher refusal tests, and—when the local patched
# ROM and a disk image exist—boots System 7 in mac030-host on a temporary copy.
#
# Usage:
#   tools/validate-host.sh              # unit + host tests + boot smoke test
#   tools/validate-host.sh --firmware   # also build RP2350 firmware
set -e

BUILD_FW=0
for arg in "$@"; do
	case "$arg" in
	--firmware) BUILD_FW=1 ;;
	*) echo "usage: $0 [--firmware]" >&2; exit 2 ;;
	esac
done

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

echo "=== 1/4: Unit tests (src/mac030) ==="
make -C src/mac030 test

echo "=== 2/4: Board-code and ROM patcher tests ==="
make -C tests
sh tests/check_flash_size_test.sh
sh tests/prep030_test.sh

echo "=== 3/4: Build mac030-host ==="
make -C src/mac030 mac030-host

ROM=${MAC030_TEST_ROM:-$ROOT/../images/rom030.bin}
DISK=${MAC030_TEST_DISK:-$ROOT/../images/sd-backup-2026-11-15/hd.img}
if [ -f "$ROM" ] && [ -f "$DISK" ]; then
	echo "=== 4/4: Full-machine Finder boot smoke test (on temporary disk copy) ==="
	TMP=$(mktemp -d "${TMPDIR:-/tmp}/mac030-validate.XXXXXX")
	trap 'rm -rf "$TMP"' EXIT
	mkdir -p "$TMP/mac030"
	cp -c "$DISK" "$TMP/mac030/hd.img" 2>/dev/null || cp "$DISK" "$TMP/mac030/hd.img"
	src/mac030/build/mac030-host "$ROM" "$TMP" --sound 1 --until-app Finder --timeout 60 --png "$TMP/finder.png"
	[ -s "$TMP/finder.png" ] || { echo "FAIL: empty Finder screenshot" >&2; exit 1; }
	echo "mac030-host Finder boot: ok ($(wc -c < "$TMP/finder.png" | tr -d ' ') byte PNG)"
else
	echo "=== 4/4: Skipped Finder boot smoke test (set MAC030_TEST_ROM and MAC030_TEST_DISK) ==="
fi

if [ "$BUILD_FW" -eq 1 ]; then
	echo "=== Bonus: RP2350 release firmware build ==="
	./build.sh
fi

echo "=== ALL HOST VALIDATION CHECKS PASSED ==="
