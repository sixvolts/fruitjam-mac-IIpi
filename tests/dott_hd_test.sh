#!/bin/sh
# Tests for tools/dott-hd.sh, using small blank HFS images made here (no
# real disk or CD images).  Needs hfsutils.  Run with: sh tests/dott_hd_test.sh

cd "$(dirname "$0")/.." || exit 1
SCRIPT="$PWD/tools/dott-hd.sh"
T=$(mktemp -d "${TMPDIR:-/tmp}/dott-hd-test.XXXXXX")
trap 'humount >/dev/null 2>&1; rm -rf "$T"' EXIT
failures=0

fail() { echo "FAIL $1: $2"; failures=$((failures + 1)); }

# blank_hfs FILE MB NAME
blank_hfs() {
	dd if=/dev/zero of="$1" bs=1m count="$2" 2>/dev/null
	hformat -l "$3" "$1" >/dev/null && humount >/dev/null	# hformat mounts it
}

# macbinary OUT NAME TYPE CREATOR DATA_FILE RSRC_FILE: write a MacBinary II file
macbinary() {
	python3 -I - "$@" <<'EOF'
import sys, struct
out, name, typ, crea, dpath, rpath = sys.argv[1:]
data = open(dpath, 'rb').read(); rsrc = open(rpath, 'rb').read()
h = bytearray(128)
n = name.encode('mac_roman'); h[1] = len(n); h[2:2+len(n)] = n
h[65:69] = typ.encode(); h[69:73] = crea.encode()
struct.pack_into('>II', h, 83, len(data), len(rsrc))
h[122] = 129; h[123] = 129
crc = 0
for b in h[:124]:
    crc ^= b << 8
    for _ in range(8):
        crc = ((crc << 1) ^ 0x1021) & 0xffff if crc & 0x8000 else (crc << 1) & 0xffff
struct.pack_into('>H', h, 124, crc)
pad = lambda b: b + bytes(-len(b) % 128)
open(out, 'wb').write(bytes(h) + pad(data) + pad(rsrc))
EOF
}

# fake_cd FILE MB DATA_BYTES: an HFS volume with the two game files
fake_cd() {
	blank_hfs "$1" "$2" "Day of the Tentacle"
	printf 'app data' > "$T/app.data"; printf 'app resources' > "$T/app.rsrc"
	: > "$T/empty"
	dd if=/dev/urandom of="$T/game.data" bs="$3" count=1 2>/dev/null
	macbinary "$T/app.bin" "Day of the Tentacle" APPL dOtT "$T/app.data" "$T/app.rsrc"
	macbinary "$T/data.bin" "Day of the Tentacle Data" DATA dOtT "$T/game.data" "$T/empty"
	hmount "$1" >/dev/null
	hcopy -m "$T/app.bin" ":" && hcopy -m "$T/data.bin" ":" &&
		hattrib +i ":Day of the Tentacle Data"
	humount >/dev/null
}

t_exists() {
	blank_hfs "$T/src.img" 32 "Src"; fake_cd "$T/cd.img" 8 1048576
	echo keep > "$T/out.img"
	err=$(sh "$SCRIPT" "$T/src.img" "$T/cd.img" "$T/out.img" 2>&1); rc=$?
	[ $rc -eq 1 ] || fail t_exists "exit $rc, want 1"
	case "$err" in *out.img*) ;; *) fail t_exists "message does not name the file: $err";; esac
	[ "$(cat "$T/out.img")" = keep ] || fail t_exists "existing file changed"
	rm -f "$T"/*.img
}

t_in_git() {
	blank_hfs "$T/src.img" 32 "Src"; fake_cd "$T/cd.img" 8 1048576
	mkdir -p "$T/repo" && git -C "$T/repo" init -q
	sh "$SCRIPT" "$T/src.img" "$T/cd.img" "$T/repo/out.img" >/dev/null 2>&1; rc=$?
	[ $rc -eq 1 ] || fail t_in_git "exit $rc, want 1"
	[ ! -e "$T/repo/out.img" ] || fail t_in_git "image written inside a git tree"
	rm -rf "$T"/*.img "$T/repo"
}

t_too_small() {
	blank_hfs "$T/src.img" 4 "Src"; fake_cd "$T/cd.img" 16 8388608
	err=$(sh "$SCRIPT" "$T/src.img" "$T/cd.img" "$T/out.img" 2>&1); rc=$?
	[ $rc -eq 1 ] || fail t_too_small "exit $rc, want 1"
	case "$err" in *"not enough free space"*) ;; *) fail t_too_small "message: $err";; esac
	[ ! -e "$T/out.img" ] || fail t_too_small "out.img left behind"
	rm -f "$T"/*.img
}

t_copy() {
	blank_hfs "$T/src.img" 32 "Src"; fake_cd "$T/cd.img" 8 1048576
	sh "$SCRIPT" "$T/src.img" "$T/cd.img" "$T/out.img" >/dev/null 2>&1; rc=$?
	[ $rc -eq 0 ] || fail t_copy "exit $rc, want 0"
	hmount "$T/out.img" >/dev/null 2>&1
	ls=$(hls -la 2>&1); humount >/dev/null 2>&1
	echo "$ls" | grep -q '^f  APPL/dOtT *13 *8 .* Day of the Tentacle$' ||
		fail t_copy "application missing or forks wrong: $ls"
	echo "$ls" | grep -q '^fi DATA/dOtT *0 *1048576 .* Day of the Tentacle Data$' ||
		fail t_copy "data file missing, visible or wrong size: $ls"
	rm -f "$T"/*.img
}

t_exists; t_in_git; t_too_small; t_copy
echo "$([ $failures -eq 0 ] && echo ok || echo FAILED): $failures failure(s)"
[ $failures -eq 0 ]
