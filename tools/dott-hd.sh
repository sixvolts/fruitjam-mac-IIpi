#!/bin/sh
# Build the hard-disk image for the Day of the Tentacle desktop check
# (milestone 1 in docs/PLAN-030.md); a development tool.
#
# Copies SRC_HD to OUT_HD, then copies the game's application and its hidden
# data file from the CD image into OUT_HD's root through MacBinary, which
# keeps both forks, the type and creator, and the invisible flag.  SRC_HD is
# never mounted or changed.  All images are the user's own; OUT_HD may not
# be inside a git working tree, so it can't be committed by accident.
#
# Usage: tools/dott-hd.sh SRC_HD CD_IMAGE OUT_HD      (needs hfsutils)

die() { echo "dott-hd: $*" >&2; exit 1; }

[ $# -eq 3 ] || die "usage: $0 SRC_HD CD_IMAGE OUT_HD"
SRC=$1; CD=$2; OUT=$3
APP="Day of the Tentacle"
DATA="Day of the Tentacle Data"
MARGIN=$((5 * 1024 * 1024))

[ -f "$SRC" ] || die "no such image: $SRC"
[ -f "$CD" ] || die "no such image: $CD"
[ ! -e "$OUT" ] || die "$OUT already exists; not overwriting it"
OUTDIR=$(dirname "$OUT")
[ -d "$OUTDIR" ] || die "no such directory: $OUTDIR"
if git -C "$OUTDIR" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
	die "$OUT is inside a git working tree; keep images out of repositories"
fi

TMP=$(mktemp -d "${TMPDIR:-/tmp}/dott-hd.XXXXXX") || die "no temporary directory"
started=0
cleanup() {
	humount >/dev/null 2>&1
	rm -rf "$TMP"
	[ "$started" -eq 1 ] && rm -f "$OUT"
}
trap cleanup EXIT

# Fork sizes of an HFS file in the current volume: "data rsrc"
fork_sizes() {
	hls -la 2>/dev/null | awk -v n="$1" '
		$1 ~ /^f/ { name = $0; sub(/^([^ ]+ +){6}[^ ]+ +/, "", name)
			    if (name == n) { print $3, $4; found = 1 } }
		END { exit !found }'
}

# Out of the CD, into MacBinary files
hmount "$CD" >/dev/null 2>&1 || die "can't mount $CD as HFS"
need=$MARGIN
for f in "$APP" "$DATA"; do
	sizes=$(fork_sizes "$f") || die "$f not found on $CD"
	need=$((need + ${sizes% *} + ${sizes#* }))
done
hcopy -m ":$APP" "$TMP/app.bin" && hcopy -m ":$DATA" "$TMP/data.bin" ||
	die "can't copy the game files out of $CD"
humount >/dev/null 2>&1

# Into a copy of the source disk
started=1
cp -c "$SRC" "$OUT" 2>/dev/null || cp "$SRC" "$OUT" || die "can't copy $SRC to $OUT"
free=$(hmount "$OUT" 2>/dev/null | sed -n 's/^Volume has \([0-9]*\) bytes free$/\1/p')
[ -n "$free" ] || die "can't mount $OUT as HFS"
[ "$free" -ge "$need" ] ||
	die "not enough free space on $OUT: $free bytes free, $need needed; use a larger SRC_HD"
hcopy -m "$TMP/app.bin" ":" && hcopy -m "$TMP/data.bin" ":" ||
	die "can't copy the game files into $OUT"
hattrib +i ":$DATA" || die "can't hide $DATA"
hls -la | grep "Day of the Tentacle"
started=0
