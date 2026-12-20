#!/usr/bin/env python3
"""P1 Step 1+2: rewrite leaf SRAM opcode handlers' `bx lr` exits.

- Straight-line SRAM leaf handlers (no control-flow/SR/trap changes) get an
  inlined threaded fetch+decode+`bx r3` epilogue (using r10 = optable.map),
  eliminating the return branch, cycle-check overhead, and per-insn ppc store.
- Control-flow/SR/trap SRAM leaf handlers jump directly to
  `mac030_dispatch_next` via `b.w` so cycles (r8) are checked at every branch,
  jump, call, return, trap, and SR update.
- Non-leaf and flash handlers are left untouched and return via `lr` to
  `mac030_dispatch_restore_lr`.
"""

import re
import sys

SEC_RE = re.compile(r'^\.section\s+([^\s,]+)')
TYPE_FN_RE = re.compile(r'^\.type\s+(\w+),\s*%function\b')
SIZE_RE = re.compile(r'^\.size\s+(\w+),')
IT_RE = re.compile(r'^(it[te]{0,3})\b')
BX_LR_RE = re.compile(r'^(\s*)bx\s+lr(\s*(?:@.*)?)\r?\n?$')
BL_OP_RE = re.compile(r'^\s*blx?\s+m68k_op_\w+\b')

CONTROL_PREFIXES = (
    "m68k_op_b",
    "m68k_op_db",
    "m68k_op_jmp",
    "m68k_op_jsr",
    "m68k_op_rts",
    "m68k_op_rte",
    "m68k_op_rtr",
    "m68k_op_rtd",
    "m68k_op_trap",
    "m68k_op_chk",
    "m68k_op_stop",
    "m68k_op_reset",
    "m68k_op_illg",
    "m68k_op_1010",
    "m68k_op_1111",
    "m68k_op_div",
)
BIT_PREFIXES = (
    "m68k_op_bf",
    "m68k_op_btst",
    "m68k_op_bset",
    "m68k_op_bclr",
    "m68k_op_bchg",
)

THREADED_EPILOGUE = (
    "\tldrh.w\tr6, [r5, r9]\n"
    "\tadds\tr5, #2\n"
    "\trev16\tr6, r6\n"
    "\tlsrs\tr3, r6, #5\n"
    "\tldr.w\tr3, [r10, r3, lsl #2]\n"
    "\tand.w\tr2, r6, #31\n"
    "\tldr.w\tr3, [r3, r2, lsl #2]\n"
    "\tbx\tr3\n"
)


def is_threadable(fn_name):
    if "_tos" in fn_name or "_toc" in fn_name:
        return False
    if any(fn_name.startswith(p) for p in BIT_PREFIXES):
        return True
    return not any(fn_name.startswith(p) for p in CONTROL_PREFIXES)


def rewrite_lines(lines):
    out = []
    cur_sec = ""
    cur_fn = None
    it_rem = 0
    threaded = 0
    tailed = 0
    fns_threaded = set()
    fns_tailed = set()

    for lineno, line in enumerate(lines, 1):
        s = line.strip()

        if BL_OP_RE.match(line):
            raise RuntimeError(
                f"tail_dispatch: unexpected direct call to m68k_op_* at line {lineno}: {s}"
            )

        m = SEC_RE.match(s)
        if m:
            cur_sec = m.group(1)
            cur_fn = None
            it_rem = 0
            out.append(line)
            continue
        if s in (".text", ".data", ".rodata", ".bss"):
            cur_sec = s
            cur_fn = None
            it_rem = 0
            out.append(line)
            continue

        m = TYPE_FN_RE.match(s)
        if m:
            cur_fn = m.group(1)
            it_rem = 0
            out.append(line)
            continue

        m = SIZE_RE.match(s)
        if m and m.group(1) == cur_fn:
            cur_fn = None
            it_rem = 0
            out.append(line)
            continue

        in_hot_op = (
            cur_sec.startswith(".time_critical.m68k_op_")
            and cur_fn is not None
            and cur_fn.startswith("m68k_op_")
        )
        if not in_hot_op:
            out.append(line)
            continue

        # Skip non-instruction lines for IT block tracking.
        if not s or s.startswith(".") or s.startswith("@") or s.endswith(":"):
            out.append(line)
            continue

        m = IT_RE.match(s)
        if m:
            it_rem = len(m.group(1)) - 1
            out.append(line)
            continue

        if it_rem > 0:
            it_rem -= 1
            out.append(line)
            continue

        m = BX_LR_RE.match(line)
        if m:
            if is_threadable(cur_fn):
                out.append(THREADED_EPILOGUE)
                threaded += 1
                fns_threaded.add(cur_fn)
            else:
                out.append(f"{m.group(1)}b.w\tmac030_dispatch_next{m.group(2)}\n")
                tailed += 1
                fns_tailed.add(cur_fn)
            continue

        out.append(line)

    if threaded == 0 or tailed == 0:
        raise RuntimeError(
            f"tail_dispatch: unexpected counts threaded={threaded}, tailed={tailed}"
        )

    return out, threaded, len(fns_threaded), tailed, len(fns_tailed)


def rewrite_file(path):
    with open(path, "r") as f:
        lines = f.readlines()
    out, threaded, fns_t, tailed, fns_b = rewrite_lines(lines)
    with open(path, "w") as f:
        f.writelines(out)
    return threaded, fns_t, tailed, fns_b


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(f"usage: {sys.argv[0]} FILE.s")
    threaded, fns_t, tailed, fns_b = rewrite_file(sys.argv[1])
    print(
        f"tail_dispatch: threaded {threaded} exits ({fns_t} fns), "
        f"tailed {tailed} exits ({fns_b} fns)"
    )
