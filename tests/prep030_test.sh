#!/bin/sh
# Tests for prep030 (plan Task 7).  Without a ROM it checks the refusals;
# with MAC030_ROM=<the user's IIsi ROM> it also checks the output, and with
# MAC030_ROM_DUMP=<desktop Basilisk's BII_ROMDUMP file> compares the patched
# ROM with the desktop's, except the slot ROM.  No ROM is ever in the repo.
#   sh tests/prep030_test.sh

cd "$(dirname "$0")/.." || exit 1
make -C src/mac030 prep030 rom030_dump >/dev/null || { echo "FAIL: build"; exit 1; }
P=src/mac030/build/prep030
DUMP=src/mac030/build/rom030_dump
T=$(mktemp -d "${TMPDIR:-/tmp}/prep030-test.XXXXXX")
trap 'rm -rf "$T"' EXIT
failures=0
fail() { echo "FAIL: $*"; failures=$((failures + 1)); }

# Refusals
dd if=/dev/zero of="$T/short.rom" bs=1 count=524287 2>/dev/null
out=$("$P" "$T/short.rom" "$T/out" 2>&1); rc=$?
[ $rc -eq 1 ] || fail "short ROM: exit $rc, want 1"
case "$out" in *524288*) ;; *) fail "short ROM message: $out";; esac

dd if=/dev/zero of="$T/zero.rom" bs=1024 count=512 2>/dev/null
out=$("$P" "$T/zero.rom" "$T/out" 2>&1); rc=$?
[ $rc -eq 1 ] || fail "wrong ROM: exit $rc, want 1"
case "$out" in *36B7FB6C*) ;; *) fail "wrong ROM message: $out";; esac

mkdir -p "$T/repo" && git -C "$T/repo" init -q
out=$("$P" "$T/zero.rom" "$T/repo/rom030" 2>&1); rc=$?
[ $rc -eq 1 ] || fail "output in git tree: exit $rc, want 1"
[ ! -e "$T/repo/rom030.bin" ] || fail "wrote into a git tree"

if [ -z "$MAC030_ROM" ]; then
	echo "skipped: no ROM (set MAC030_ROM to check prep030's output)"
else
	"$P" "$MAC030_ROM" "$T/rom030" >/dev/null 2>&1 || fail "prep030 failed on $MAC030_ROM"
	size=$(wc -c < "$T/rom030.bin" | tr -d ' ')
	[ "$size" = 528384 ] || fail ".bin is $size bytes, want 528384"
	"$DUMP" check "$T/rom030.bin" 8 || fail "header check failed"
	"$DUMP" uf2 "$T/rom030.uf2" "$T/rom030.bin" || fail "UF2 check failed"
	"$P" --ram-mb 16 "$MAC030_ROM" "$T/rom030-16" >/dev/null 2>&1 || fail "prep030 --ram-mb 16 failed"
	"$DUMP" check "$T/rom030-16.bin" 16 || fail "16MB header check failed"
	if [ -n "$MAC030_ROM_DUMP" ]; then
		"$DUMP" compare "$T/rom030.bin" "$MAC030_ROM_DUMP" || fail "differs from the desktop's patched ROM"
	else
		echo "skipped: desktop comparison (set MAC030_ROM_DUMP)"
	fi
fi

echo "$([ $failures -eq 0 ] && echo ok || echo FAILED): $failures failure(s)"
[ $failures -eq 0 ]
