#!/usr/bin/env python3
"""GCC -wrapper driver: runs tail_dispatch.py on the .s file right before `as`."""

import os
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)
import tail_dispatch


def find_asm_input(args):
    skip_next = False
    flags_with_arg = {"-o", "-I", "--defsym", "-mcpu", "-march", "-mfpu", "-mfloat-abi"}
    cand = None
    for a in args:
        if skip_next:
            skip_next = False
            continue
        if a in flags_with_arg:
            skip_next = True
            continue
        if a.startswith("-"):
            continue
        if a.endswith(".s") or a.endswith(".S"):
            cand = a
    return cand


def main():
    if len(sys.argv) < 2:
        sys.exit("tail_dispatch_wrap: missing subprogram")
    prog = sys.argv[1]
    base = os.path.basename(prog)
    if base == "as" or base.endswith("-as"):
        s_path = find_asm_input(sys.argv[2:])
        if not s_path:
            sys.exit(f"tail_dispatch_wrap: could not find .s input in {sys.argv[2:]}")
        tail_dispatch.rewrite_file(s_path)
    os.execv(prog, sys.argv[1:])


if __name__ == "__main__":
    main()
