#!/bin/sh
# Fail the build if the firmware image would reach the 030 machine's ROM
# header at 0x1017F000 (src/mac030/rom030.h): 1,568,768 bytes from the start
# of flash.
#   tools/check-flash-size.sh FIRMWARE.bin LIMIT
[ $# -eq 2 ] || { echo "usage: $0 FIRMWARE.bin LIMIT" >&2; exit 2; }
size=$(wc -c < "$1" | tr -d ' ') || exit 2
if [ "$size" -gt "$2" ]; then
	echo "firmware is $size bytes; limit is $2 (the 030 machine's ROM starts there)" >&2
	exit 1
fi
echo "firmware is $size bytes of $2 ($(( (${2} - size) / 1024 ))KB spare)"
