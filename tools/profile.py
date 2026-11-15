#!/usr/bin/env python3
"""Map a PROFILE build's "prof" samples onto functions.

Usage: tools/profile.py FIRMWARE.elf LOG [START_LINE] [--hotlist FILE]

Prints functions by share of samples, with whether each runs from flash or
SRAM and the cumulative flash bytes needed to move the hottest ones into
SRAM.  With --hotlist FILE, also writes every flash-resident Musashi opcode
handler (m68k_op_*) that was sampled to FILE, hottest first, in the format of
tools/fn_hot_mac030.txt (the build puts those handlers in SRAM).
"""
import bisect, collections, os, subprocess, sys

args = [a for a in sys.argv[1:]]
hotlist = None
if "--hotlist" in args:
    i = args.index("--hotlist"); hotlist = args[i + 1]; del args[i:i + 2]
elf, log = args[0], args[1]
start = int(args[2]) if len(args) > 2 else 1

nm = os.environ.get("NM", "arm-none-eabi-nm")
syms = []
for line in subprocess.run([nm, "-S", "-n", "-C", elf], capture_output=True, text=True, check=True).stdout.splitlines():
    parts = line.split(maxsplit=3)
    if len(parts) == 4 and parts[2].lower() == "t":
        syms.append((int(parts[0], 16) & ~1, int(parts[1], 16), parts[3]))
syms.sort()
addrs = [s[0] for s in syms]

lines = open(log, "rb").read().decode("latin-1").replace("\r", "").split("\n")[start - 1:]
pcs = [int(w, 16) for l in lines if l.startswith("prof ") for w in l.split()[1:]]
if not pcs:
    sys.exit("no prof lines in the log")

counts = collections.Counter()
for pc in pcs:
    i = bisect.bisect_right(addrs, pc & ~1) - 1
    if i >= 0 and pc < syms[i][0] + max(syms[i][1], 2):
        counts[syms[i]] += 1
    else:
        counts[(0, 0, f"?{pc:08x}")] += 1

total = len(pcs)
in_sram = sum(c for s, c in counts.items() if 0x20000000 <= s[0] < 0x30000000)
print(f"{total} samples, {100 * in_sram / total:.1f}% already in SRAM\n")
print(" share   cum  where  size   flash-cum  function")
cum = flash_bytes = 0
for s, c in counts.most_common(60):
    cum += c
    where = "sram " if 0x20000000 <= s[0] < 0x30000000 else "flash"
    if where == "flash":
        flash_bytes += s[1]
    print(f"{100*c/total:5.1f}% {100*cum/total:5.1f}% {where} {s[1]:5d} {flash_bytes:9d}  {s[2]}")

if hotlist:
    handlers = [s for s, c in counts.most_common() if s[2].startswith("m68k_op_") and s[0] < 0x20000000]
    share = sum(counts[s] for s in handlers)
    with open(hotlist, "w") as f:
        for s in handlers:
            f.write(s[2] + "\n")
    print(f"\nwrote {hotlist}: {len(handlers)} handlers, {sum(s[1] for s in handlers)} bytes, "
          f"{100*share/total:.1f}% of samples")
