#!/bin/sh
# Flash a UF2 onto the Fruit Jam without pressing buttons.
#
# Sends "!BOOTSEL!" to the board through the debug UART (a debugprobe on
# /dev/cu.usbmodem*, wired probe GP4 -> Fruit Jam D9/RX), which firmware
# built with -DREMOTE_BOOTSEL=1 answers by rebooting into BOOTSEL.  Then
# writes the UF2 to the RP2350 drive.  If the running firmware doesn't
# have the feature, hold button 1 and tap Reset instead; this script waits.
#
# Usage: tools/flash.sh FILE.uf2 [SERIAL_PORT]

set -e
UF2=$1
PORT=${2:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)}
[ -f "$UF2" ] || { echo "usage: $0 FILE.uf2 [SERIAL_PORT]" >&2; exit 2; }
DRIVE=/Volumes/RP2350

if [ -n "$PORT" ]; then
	echo "Sending !BOOTSEL! to $PORT"
	python3 -I - "$PORT" <<'EOF'
import os, sys, termios
fd = os.open(sys.argv[1], os.O_WRONLY | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[4] = attrs[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, attrs)
os.write(fd, b"\n!BOOTSEL!\n")
os.close(fd)
EOF
else
	echo "No serial port found; put the board in BOOTSEL by hand"
fi

i=0
until [ -f "$DRIVE/INFO_UF2.TXT" ]; do
	i=$((i + 1))
	[ $i -eq 15 ] && echo "No BOOTSEL drive yet: hold button 1 and tap Reset (waiting up to 10 minutes)"
	[ $i -gt 600 ] && { echo "Gave up waiting for $DRIVE" >&2; exit 1; }
	sleep 1
done
sleep 1
# The Fruit Jam's bootloader reports v1.1; the probe's Pico reports v1.0
grep -q "v1.1" "$DRIVE/INFO_UF2.TXT" || { echo "$DRIVE is not the Fruit Jam; not flashing" >&2; exit 1; }

echo "Writing $(basename "$UF2")"
# dd, because cp can hang on the board's drive when it reboots mid-close
dd if="$UF2" of="$DRIVE/flash.uf2" bs=64k 2>&1 | tail -1
i=0
while [ -d "$DRIVE" ]; do
	i=$((i + 1))
	[ $i -gt 60 ] && { echo "Drive still mounted: the flash may not have taken" >&2; exit 1; }
	sleep 1
done
echo "Done: the board rebooted into the new firmware"
