#!/bin/sh
# tools/check-flash-size.sh keeps the 030 firmware out of the ROM area (plan Task 9).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/flash-size.XXXXXX")
trap 'rm -rf "$T"' EXIT
failures=0
fail() { echo "FAIL: $*"; failures=$((failures + 1)); }

dd if=/dev/zero of="$T/ok.bin" bs=1 count=0 seek=1568768 2>/dev/null
dd if=/dev/zero of="$T/big.bin" bs=1 count=0 seek=1568769 2>/dev/null
sh tools/check-flash-size.sh "$T/ok.bin" 1568768 >/dev/null 2>&1 || fail "1568768 bytes rejected"
out=$(sh tools/check-flash-size.sh "$T/big.bin" 1568768 2>&1); rc=$?
[ $rc -eq 1 ] || fail "1568769 bytes: exit $rc, want 1"
case "$out" in *"firmware is 1568769 bytes; limit is 1568768"*) ;; *) fail "message: $out";; esac

echo "$([ $failures -eq 0 ] && echo ok || echo FAILED): $failures failure(s)"
[ $failures -eq 0 ]
