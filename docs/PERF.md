# Performance log

> **A development log.**  It records how the Mac IIpi was built, from the
> Mac Plus emulator it started as.  Commands and paths here are as they were
> at the time: `fruitjam-build.sh -3` is now `build.sh`, and the Mac Plus build
> and `external/umac` have since been removed.

Every number here is labelled **measured** (taken on hardware or from a build
artifact, with the commit hash) or **estimated**. Change one variable per
experiment.

## How to measure

Build with the 1Hz perf report:

```sh
./fruitjam-build.sh -m4096 -p          # 132MHz, PSRAM
./fruitjam-build.sh -m4096 -p -o       # 264MHz, PSRAM (overclock)
```

The output goes to `build_<tag>_perf/`. Flash the `.uf2` and read UART0 (TX on
GPIO 44 / A4, 115200 8N1), or UART1 on the labeled D8/TX pin if built with
`-- -DUART=1 -DUART_TX=8 -DUART_RX=9`. Core 1 prints one line a second:

```
perf mips=0.912 xip_hit=96.41% xip_acc=4012345 dt_ms=1000
```

| Field | Meaning |
|---|---|
| `mips` | Guest instructions per microsecond of wall time over the interval. umac runs Musashi with `M68K_CYCLE_COUNTING` off, so every instruction is charged a flat 8 cycles and `umac_get_global_cycles() / 8` is the instruction count. |
| `xip_hit` | `ctr_hit / ctr_acc` over the interval. The counters are cleared after each read. |
| `xip_acc` | Total XIP accesses in the interval. |
| `dt_ms` | Length of the interval. The first line covers everything since reset. |

Caveats:

- umac does not throttle to real time. Guest time is derived from the
  instruction count (`global_time_us = global_cycles / 8`, so 1 instruction is
  1µs of guest time). The VIA timers therefore run fast or slow with emulator
  speed, but the 60Hz vsync and 1Hz interrupts come from wall time. `mips` is
  the true speed, not capped at 1.0.
- The XIP counters include **both cores** (core 0 runs USB host from flash) and
  **both flash and PSRAM**. Uncached accesses (`0x14xxxxxx`/`0x15xxxxxx`) count
  as accesses and never as hits.
- At 115200 baud the report line takes a few ms of core 1 time each second
  (under 1%).
- `copy_framebuffer()` reads about 22KB of guest RAM through the cached PSRAM
  alias at 60Hz. That is more than the 16KB XIP cache, so the cache is
  effectively flushed every frame. Expect this to show up in `xip_hit`.

Record conditions for each run: commit, clock, PSRAM QMI timing, vreg, and
workload (boot, idle Finder, app).

## Build facts

**Measured** from the ELF at `59c910b` (`./fruitjam-build.sh -m4096`, Pico SDK
2.2.0, Arm GNU Toolchain 14.2.Rel1):

| Item | Value |
|---|---|
| Flash image (`.bin`) | 2,191,480 bytes (2.09MB), **over the 2MB target** |
| of which built-in disc image `umac_disc` | 1,474,644 bytes (always embedded, even with SD) |
| of which `m68ki_static_instruction_jump_table` | 262,144 bytes, in flash at `0x101cc7d0` |
| of which `umac_rom` (patched Plus ROM) | 131,072 bytes, in flash at `0x10043ea0` |
| SRAM `.data` + `.bss` | 40,064 + 50,416 bytes (about 90KB of 520KB) |
| `umac_framebuffer_mirror` | 38,400 bytes (512x342 is letterboxed into a 640x480 buffer) |
| Already in SRAM | `m68k_execute` (dispatch loop) and umac's `cpu_read_*`/`cpu_write_*` |
| In flash | Jump table, opcode handlers in `m68kops.c`, ROM |

## Phase 1: overclock + PSRAM memtest

The memtest firmware replaces the emulator. Core 0 runs the tests, and
core 1 keeps HSTX video running (a grey dither) so clocks and DMA load match
normal use. USB and audio are not started.

```sh
./fruitjam-build.sh -m4096 -t          # 132MHz control
./fruitjam-build.sh -m4096 -o -t       # 264MHz
```

Timing overrides go after `--`, one variable per run:

```sh
./fruitjam-build.sh -m4096 -o -t -- -DPSRAM_CLKDIV=3
./fruitjam-build.sh -m4096 -o -t -- -DPSRAM_RXDELAY=5
./fruitjam-build.sh -m4096 -o -t -- -DFLASH_CLKDIV=3
./fruitjam-build.sh -m4096 -o -t -- -DVREG_VOLTAGE=1_25
```

These all build into the same `build_..._memtest` directory, so each build
replaces the previous one. The same settings work for the emulator builds,
and the defaults live in `src/clocking.c`.

What it prints on UART0:

1. `memtest start`: the clock, vreg, PSRAM size, the chosen PSRAM clock
   divider and RX delay, and the raw QMI M0/M1 timing registers.
2. `memtest shmoo`: runs a random test through both aliases for each in-spec
   PSRAM clock divider (the fastest and the next two) and each RX delay 0 to
   7, then prints a pass/fail grid. This covers experiments 1 and 2 of the
   brief in a single flash.
3. `memtest pass=N`: an endless soak at the configured timing. Each pass
   runs:
   - data bus (walking ones and zeros) and read-after-write over the
     uncached alias only;
   - address bus, address-in-address, seeded random (with write and read
     MB/s) and byte/halfword lanes over both the uncached and cached
     aliases;
   - a checksum of the first 2MB of flash (the target's size), read
     uncached and compared with one taken at the boot clock before
     overclocking. The memtest itself is only about 36KB, because the
     linker drops the emulator.

   Each pass ends with `errors`, `total_errors` and `uptime_s`. A failing
   test adds `first=` (byte offset), `exp=`, `got=` and `bad_bits=`, the OR
   of all wrong bits.

Gate: `total_errors=0` after at least 30 minutes of soak at 264MHz, then a
long System 7 session on the emulator build with the same settings.

Order of experiments (from the brief): run `-o -t` as is and read the shmoo
grid. If the PSRAM is clean but `test=flash` fails, try `FLASH_CLKDIV=3`.
Raise `VREG_VOLTAGE` to 1.25V and then 1.30V only if the timing changes
don't fix it.

The test routines themselves are portable C with host tests that inject
faults (flipped bit, stuck data line, missing address line):

```sh
make -C tests
```

## Results

| Date | Commit | Build | Clock | Workload | mips | xip_hit | Notes |
|---|---|---|---|---|---|---|---|
| 2026-11-08 | 3dfe88d | `-m4096 -p`, UART1 on D8/D9 | 132MHz | boot, System 6.0.8 from flash (first ~17 s) | 0.79–1.75 (varies) | 99.2–99.7% | Measured. 72–90M XIP accesses/s |
| 2026-11-08 | 3dfe88d | `-m4096 -p`, UART1 on D8/D9 | 132MHz | idle Finder, steady over 25 s | **0.936** | **98.74%** | Measured. 62.6M XIP accesses/s ≈ 67 per guest instruction; ≈141 host cycles per guest instruction; ≈790K XIP misses/s |
| 2026-11-08 | 3dfe88d | `-m4096 -o -p`, UART1 | 264MHz | boot, System 7.5.3 from SD (first ~30 s) | 1.4–3.4 (varies) | 99.1–99.7% | Measured. ~2× the 132MHz boot figures. This IIci-tailored install then bombed (see below) |
| 2026-11-08 | 3dfe88d | `-m4096 -p`, UART1 | 132MHz | idle desktop, System 7.5.3 from SD, extensions off | **0.98** | **98.95%** | Measured. ~67.5M XIP accesses/s |
| | | `-m4096 -p` | 132MHz | app | | | pending (needs an app workload) |
| 2026-11-08 | 3dfe88d | `-m4096 -o -p`, UART1 | 264MHz | 30-minute System 7.5.3 session from SD (extensions off): Finder use and the Jigsaw puzzle | **1.90 avg** (1.5–2.0 for 95% of seconds; peak 2.62) | **99.14%** | Measured. 1,801 one-second readings, no stall, no errors. ≈2× the 132MHz figure (0.98) |

**Phase 1 gate: passed (2026-11-08).** 264MHz with PSRAM is stable on this Fruit Jam: the
memtest soaked 30 minutes (200 passes, 0 errors) and System 7.5.3 ran a 30-minute session with
no stall. The build script's "Overclock + PSRAM is known not to work" warning does not hold for
this board with the computed QMI timing (CLKDIV 2, RXDELAY 4, flash CLKDIV 2, 1.20V). The
overclock roughly doubles guest speed and raises PSRAM bandwidth by about 45%.

SD card (measured): a 32GB card formatted FAT32 (MBR) with a 500MB raw HFS image as
`umac0w.img` mounts and opens read/write at both clocks. The System 7.5.3 install made on the
emulated IIci fails on the emulated Plus at **both** 132MHz and 264MHz in the same way
("one of the file system access modules could not be installed: Apple Photo Access", then a bomb
or lockup, and umac logs `Ignoring write 0000a30a to address 00adbef9`), so it is the install's
IIci/68020-only extensions, not the overclock. With Extensions, Control Panels and the 7.5 Update
disabled (`hd753-noext.img`) it boots to the desktop.

Reading of the idle numbers (estimates): a real Mac Plus runs about 0.6–0.7 MIPS, so this is
roughly 1.3–1.5× a Plus. 141 host cycles per instruction is well above the brief's 40–60
estimate. Each guest instruction makes about 67 XIP accesses, mostly fetching opcode handler
code from flash, so even a 98.7% hit rate leaves ~790K misses a second, plausibly a large
share of runtime. That is what Phase 2 (opcode table and hot handlers in SRAM) targets.

Serial capture used a Raspberry Pi Pico 2 W running debugprobe v2.3.1 (`debugprobe_on_pico2.uf2`):
probe GP5 (UART RX) to Fruit Jam D8/TX, GND to GND, 115200 8N1, built with
`./fruitjam-build.sh -m4096 -p -- -DUART=1 -DUART_TX=8 -DUART_RX=9`.

### Memtest runs

| Date | Commit | Clock | PSRAM clkdiv / rxdelay | Flash clkdiv / rxdelay | vreg | Soak minutes | total_errors | Shmoo passing rxdelays | Notes |
|---|---|---|---|---|---|---|---|---|---|
| 2026-11-08 | 3dfe88d | 132MHz | 1 / 2 | 2 / 2 | 1.10V | 1.5 (7 passes) | 0 | clkdiv 1 (132MHz SCK): **2 only**; clkdiv 2: 1–3; clkdiv 3: 0–4 | Measured. Control run. Bandwidth uncached wr/rd 29.8/20.8MB/s, cached rd 21.9MB/s |
| 2026-11-08 | 3dfe88d | 264MHz | 2 / 4 | 2 / 2 | 1.20V | **30 (200 passes)** | **0** | clkdiv 2 (132MHz SCK): **3–5** (default 4 is centred); clkdiv 3: 2–6; clkdiv 4: 1–7 | Measured. Bandwidth uncached wr/rd 42.5/30.4MB/s, cached rd 32.3MB/s; flash check clean at 132MHz flash SCK |

Notes (measured unless marked):

- At the stock 132MHz system clock, PSRAM at 132MHz SCK works at exactly one RX delay setting:
  no margin. At delays 3 and up every word reads back shifted by 4 bits (sampled one QPI clock
  late); at delay 1 about half the words are wrong.
- At 264MHz the same 132MHz SCK has a three-step window (each step is half as long), with the
  computed default in the middle. So far overclock + PSRAM looks *better* than stock, not broken;
  the build script's warning predates this check. Whether the emulator itself is stable at 264MHz
  is the second half of the Phase 1 gate (a long System 7 session).

## Phase 2: get the emulator out of the XIP cache

All measured 2026-11-08 on top of `7c3e6d4` (uncommitted at the time), 264MHz, PSRAM
CLKDIV 2 / RXDELAY 4, 1.20V, System 7.5.3 (extensions off) from SD, idle desktop.
Method: `tools/bench.sh FILE.uf2 LABEL` flashes over the UART (`REMOTE_BOOTSEL`),
waits for boot, skips 60 one-second readings and takes the median of the next 30.
Each step adds one CMake option to the previous build:

```sh
./fruitjam-build.sh -m4096 -o -p -- -DUART=1 -DUART_TX=8 -DUART_RX=9 -DREMOTE_BOOTSEL=1 \
    -DJUMP_TABLE_SRAM=1 -DFB_UNCACHED=1 -DRAM_WIDE_ACCESS=1 -DCORE0_WFE=1 -DHOT_HANDLERS_SRAM=1
```

| Step (cumulative) | Option | mips (median, min–max) | vs baseline | xip_hit | xip_acc/s |
|---|---|---|---|---|---|
| Baseline | | 1.919 (1.904–1.926) | | 99.21% | 136.2M |
| Opcode jump table copied to SRAM at boot (256KB of `.bss`) | `JUMP_TABLE_SRAM` | 2.218 (2.203–2.227) | +15.6% | 99.59% | 155.1M |
| Framebuffer mirror reads PSRAM uncached, after `xip_cache_clean_range` | `FB_UNCACHED` | 2.228 (2.212–2.237) | +16.1% | 99.78% | 157.3M |
| Guest RAM/ROM accessed with one 16/32-bit load or store plus byte swap (umac did one access per byte) | `RAM_WIDE_ACCESS` (umac `UMAC_WIDE_ACCESS`) | 2.337 (2.319–2.343) | +21.8% | 99.76% | 153.8M |
| Core 0 sleeps in WFE between USB interrupts | `CORE0_WFE` | 2.341 (2.324–2.347) | +22.0% | 99.76% | 154.1M |
| 109 more opcode handlers in SRAM, from a System 7 profile (`tools/fn_hot_sys7.txt`) | `HOT_HANDLERS_SRAM` | **2.483** (2.469–2.488) | **+29.4%** | 99.90% | 158.1M |
| Same, after moving `setup_psram()` to `src/psram.c` | | 2.500 (2.491–2.508) | +30.3% | 99.90% | 158.1M |

Notes:

- `mips` counts 8 cycles per instruction, but Musashi also charges full exception
  cycles for A-line traps and extra cycles for MOVEM, DBcc and the like, so the
  absolute figure is somewhat high. Comparisons between builds are fine; the Phase 3
  benchmark below counts real instructions.
- `FB_UNCACHED` halved the XIP misses but bought little speed: each uncached read is a
  full PSRAM transaction, costing about what the evictions did. The copy is still
  about 5% of core 1 (profile below). Moving it to DMA needs a scratch buffer, because
  the HSTX 1bpp path can't invert pixels.
- `CORE0_WFE` made no measurable difference: core 0's polling loop stays in the cache.
  Kept because it's harmless and saves power.
- `HOT_HANDLERS_SRAM` takes effect when umac's `m68kops.c` is generated. Delete
  `external/umac/external/Musashi/m68kops.[ch]` when switching it on or off.
- SRAM use with everything on: `.data` 50,024 + `.bss` 312,580 bytes (about 355KB of 520KB).

### Profile (sampling, `-DPROFILE=1`)

`-DPROFILE=1` samples core 1's PC about 2,100 times a second via SysTick, starting 60 s
after boot, collects 16,384 samples and dumps them as `prof` lines. Run
`tools/profile.py FIRMWARE.elf uart-session264.log START_LINE` to map them onto functions;
`--hotlist FILE` writes the sampled flash-resident handlers in umac's hot-list format.

With `JUMP_TABLE_SRAM + FB_UNCACHED + RAM_WIDE_ACCESS + CORE0_WFE`:

| Share | Where | Function |
|---|---|---|
| 17.5% | SRAM | `m68k_execute` (dispatch loop) |
| 16.1% | SRAM | `cpu_read_instr_normal` (opcode fetch from guest RAM/ROM) |
| 12.1% / 7.8% | SRAM | `cpu_read_word` / `cpu_read_long` |
| 4.8% | flash | `core1_main` (inlined framebuffer copy) |
| 3.1% / 2.0% | SRAM | `cpu_write_word` / `cpu_write_long` |
| 5.1% | flash | 109 opcode handlers not on umac's System 6 hot list (now `HOT_HANDLERS_SRAM`) |
| 85.5% | SRAM | total already in SRAM |

So, after Phase 2, the emulator is limited by guest memory access and dispatch, not
code fetch. Further gains need changes to the core: cheaper address decode in the
read/write paths, an opcode-fetch fast path, or a different dispatch scheme.

## Phase 3: 68030 core benchmark (B3 gate)

`bench030/` is a standalone firmware: the macemu `musashi-cpu` branch's Musashi in
68030 mode (FPU off, cycle counting off, runtime opcode table in SRAM, `m68k_execute`
and the same hot handlers as the emulator in SRAM) runs a guest benchmark built with
`m68k-elf-gcc -m68030 -O2`. The guest's code is linked at the IIci ROM address
(0x40800000) and its data and stack in low RAM. The guest is a mix of eight integer
kernels (CRC-32, block moves, C and Pascal strings, linked lists, insertion sort,
recursive calls, matrix multiply, a switch-dispatched bytecode interpreter), 15.6M
instructions in all. A host run of the same core counts each kernel's instructions
exactly. The board times each kernel with DWT CYCCNT and reports instructions per
microsecond. A checksum checks every board run against the host, and the host run
against the same C built natively (all eight kernels agree).

```sh
cd bench030 && make            # guest, handlers, host count -> gen/
cmake -S . -B build -DPICO_SDK_PATH=../../pico-sdk -DPICO_BOARD=adafruit_fruit_jam \
      -DOVERCLOCK=1 -DUART=1 -DUART_TX=8 -DUART_RX=9 -DREMOTE_BOOTSEL=1
make -C build && ../tools/flash.sh build/bench030.uf2
```

**Measured 2026-11-08, 264MHz, three passes per setup (identical to 0.01%):**

| Setup | Guest MIPS | Host cycles per guest instruction |
|---|---|---|
| Guest RAM and ROM in SRAM | 2.856 | 92 |
| Guest RAM and ROM in PSRAM (cached) | 2.853 | 92 |
| Guest RAM in PSRAM, ROM in flash (gate setup) | **2.854** | 92 |

Per kernel (gate setup): crc32 3.84, move 2.79, string 3.38, list 3.40, sort 3.37,
call 2.62, matrix 3.00, interp 2.64 MIPS. The interpreter kernel is 52% of the
instructions, which pulls the total toward its 2.64; the unweighted mean of the
eight kernels is 3.13.

**Gate: just under.** 2.85 MIPS against the "at least 3" gate; the plan calls this
zone (around 2 or more, under 3) "optimize". The setups are the same because the
guest's working set (about 15KB) fits in the 16KB XIP cache. This measures the core
(92 host cycles per instruction, nearly all from SRAM), not the memory system. A
System 7 workload has a far larger working set; the Plus emulator's profile above
suggests memory access will then cost more.

### Phase 3 optimization: inline memory fast paths (`BENCH_FASTPATH`)

A profile of the benchmark (`-DBENCH_PROFILE=1`, gate setup) before this change:
`m68k_execute` 27.8%, opcode fetch `bench_read_instr16` 21.5%, `bench_read16`/`32`
10.4%, and the rest spread over the handlers. 94% of samples were in SRAM. The
dispatch loop is about 16 ARM instructions; the cost was a function call for every
opcode fetch and every operand access.

`BENCH_FASTPATH` (on by default) makes the accessors inline in `bench030/m68kconf.h`,
with no change to Musashi's code. RAM accesses go straight to the RAM pointer; program
reads (opcodes, immediates, PC-relative) check the ROM window first. Everything else
(ROM data, MMIO, bad addresses) calls the old functions. This needs
`M68K_SEPARATE_READS` for the immediate and PC-relative reads, and a new
`M68K_INLINE_MEMORY` guard in the macemu fork's `m68k.h` to skip prototypes that the
function-like macros would break. The instruction count and checksum are unchanged on
the host, and match the native build.

**Measured 2026-11-08, 264MHz:**

| Setup | Before | After | Host cycles per instruction |
|---|---|---|---|
| SRAM | 2.856 | 3.632 | 92 → 72 |
| PSRAM | 2.853 | 3.627 | 92 → 72 |
| PSRAM RAM, flash ROM (gate) | 2.854 | **3.625** (+27%) | 92 → 72 |

Per kernel (gate setup): crc32 5.00, move 3.79, string 4.40, list 4.60, sort 4.57,
call 3.49, matrix 3.96, interp 3.24 MIPS.

**B3 gate: passed (3.625 ≥ 3).** About Classic II speed on this workload. The same
memory map (RAM at 0, ROM at 0x40800000) is planned for the 030 machine (Track C), so
these fast paths carry over. The guest's working set fits in the XIP cache, so a
System 7 workload will be slower than this.

### Phase 3 optimization, second pass

Measured 2026-11-08, 264MHz, gate setup unless noted, each step on top of the last.
Every change was checked on the host first (same instruction count and checksum,
and matching the native build). Run with `tools/bench030.sh`.

| Step | Option | Gate MIPS | Cycles/insn | Kept |
|---|---|---|---|---|
| Start (inline memory fast paths) | `BENCH_FASTPATH` | 3.625 | 72 | yes |
| `m68ki_get_ea_ix` (indexed EA, 15% of samples, in flash via a veneer) placed in SRAM with a force-included section declaration | `BENCH_SRAM_HELPERS`, `sram_helpers.h` | 3.680 | 71 | yes |
| CPU type fixed at compile time: every `CPU_TYPE_IS_*` test folds. Needed a fix in the macemu fork: `M68K_FIXED_CPU_TYPE` is a public `M68K_CPU_TYPE_*` value but was used directly as the internal `CPU_TYPE_*` bits, which only agree for the 68000 | `BENCH_FIXED_030` | 3.738 | 70 | yes |
| No address-mask AND (`ADDRESS_68K(A)` as `(A)`; the 030's mask is all ones). The fork now lets a config define `ADDRESS_68K` | `BENCH_NO_ADDR_MASK` | 3.958 | 66 | yes |
| Brief-format indexed EA inlined at each use; only the 020+ full format stays a call (fork: `M68K_INLINE_BRIEF_EA`) | `BENCH_INLINE_EA` | **4.127** | 63 | yes |
| Index the jump table array directly instead of through the pointer | | 4.117 | 64 | no: same instruction count (the array's address is a literal load too) |
| `-O2` instead of the SDK's `-O3` for the Musashi sources | | 3.843 | 68 | no: 7% slower |

**Result: 4.127 MIPS in the gate setup, +14% on this pass and +45% over the first
Phase 3 measurement (2.854).** Per kernel: crc32 5.33, move 4.05, string 4.67,
list 4.79, sort 4.80, call 3.69, matrix 4.23, interp 3.90.

What's left (profile before the last step): the dispatch loop is about 40% of the
time. Per guest instruction it fetches the opcode, makes an indirect call to the
handler, and loads and stores the cycle counter. Handlers keep registers and flags
in a struct in memory. Moving code between SRAM and flash no longer matters: cached
flash is about as fast as SRAM here. Getting much further means a different
dispatch design (for example caching decoded instructions, or translating blocks),
not more tuning.

## Milestone 2: the 030 machine on the board (2026-11-09)

Firmware `./fruitjam-build.sh -3` (264MHz, 8MB PSRAM as Mac RAM, IIsi ROM from
`tools/prep030.sh` in flash at 0x10180000), System 7.5.3 from `mac030/hd.img`
on SD over SPI at 16MHz, 640x480 1-bit.

| What | Result |
|---|---|
| Boot, reset to a usable Finder | about 55 s (stopwatch) |
| Gates | Finder from SD; USB keyboard and mouse; a new folder survives a power cycle; the Plus build still boots |
| Firmware size | 669,216 bytes of the 1,568,768 allowed below the ROM header |
| Static SRAM | 231,088 bytes: 64KB opcode blocks (55,936 used), 64KB Basilisk scratch, 38KB Mac frame buffer, 38KB inverted scan-out copy |
| MIPS, idle Finder | **0.92–1.1** (median 0.92 over 30 s), `-p` build (its per-instruction counter costs a little) |
| XIP | hit rate 98–99%, 130–190M accesses/s: about 140–170 flash accesses per guest instruction |

Notes:

- **Speed is the next problem: about 1 MIPS against bench030's 4.1 and
  DOTT's target of about 4.5.**  Unlike bench030, this build runs Musashi's
  handlers, the dispatch loop and the glue from flash (no hot-code list for
  the 030 build yet), fetches every ROM instruction through the glue's
  non-inline region lookup, and calls `update_irq`'s clock poll every
  ~250 instructions.  The ~150 XIP accesses per guest instruction point at
  code fetch from flash.  This is milestone 4's work (hot code in SRAM by
  profile, an inline ROM fetch path).
- Measured with the probe on UART1 (D8/D9): build with
  `./fruitjam-build.sh -3 -- -DPERF_STATS=1 -DUART=1 -DUART_TX=8 -DUART_RX=9`.
  Nothing came through UART0 on A4/A5 on this board.
- `mac030-host` (same code on the Mac) reaches the Finder after 1.66 billion
  instructions, which would be about 7 minutes at 4 MIPS.  The board takes
  55 s, so most of those instructions are the ROM and System waiting on
  timers, which a faster CPU fills with more spinning.  Instruction counts from
  the desktop overstate the board's boot cost.
- Musashi runs without cycle counting (flat 8 cycles per instruction) and
  without its disassembler on the board: their tables were 320KB and 256KB.
- The first boot after flashing needed the USB mouse replugged; after a cold
  power cycle both keyboard and mouse came up by themselves.
- Flashing the Plus build overwrites the patched ROM (the Plus image is
  2.19MB); re-flash `rom030.uf2` afterwards.

## The 030 machine: hot code in SRAM (2026-11-09)

A sampling profile of the milestone 2 build at the idle Finder
(`-DPROFILE=1`, `tools/profile.py`) found 0% of core 1's time in SRAM:
`m68k_execute` 17%, ROM instruction fetches through the glue
(`bii_read16` + `memmap_mac2host`) 12%, and 248 opcode handlers (24KB) most
of the rest.  A busy-desktop profile looked the same.

Changes (board build only):

- The profile's 248 hot handlers (`tools/fn_hot_mac030.txt`) are decorated
  by `decorate_ops.py`, and `M68K_FAST_FUNC` puts them and `m68k_execute` in
  SRAM (`.time_critical`).
- The hot Musashi helpers (`src/mac030/pico/sram_hot.h`), the glue's memory
  callbacks, `memmap_mac2host`, and the per-slice poll path (`update_irq`,
  the clock poll, `TimerPollDue`) run from SRAM (`MAC030_FAST`).
- The inline accessors read the ROM directly, as they read RAM, so ROM
  instruction fetches no longer call the glue.

| Build (idle Finder, `-p`) | MIPS | XIP hit | XIP accesses/s | Share of samples in SRAM |
|---|---|---|---|---|
| Milestone 2 | 0.92 | 98–99% | 130–190M | 0% |
| Hot code in SRAM | **2.03** (reproduced after a reboot) | 99.76% | 156M | 89% |
| ...plus forced-inline accessors | 1.95 | 99.77% | 167M | (reverted) |

Static SRAM grew from 231KB to 284KB (about 54KB of code moved in).

What the new profile shows next: `m68k_execute` is 40% of samples, with
instruction fetch and memory reads inlined into it, so most of that is
waiting on guest memory (ROM code from flash and RAM in PSRAM share the
QSPI bus and the 16KB XIP cache).  The measurement build's instruction
counter (`basilisk_instr_hook`) is a further 8%, which normal builds don't
pay.  Forcing the accessors inline made things slightly slower, so it was
reverted.

## The 030 machine: cheap speed batch (2026-11-09)

Changes from a reviewer's list, kept one at a time, each measured on the
board at the idle Finder.  The measure is now a cycle-based estimate
(`cycles / 8` per second, from `m68k_execute`'s return), so builds don't
pay for the instruction-count hook.  It reads about 7% above the hook count
(2.03 hook ≈ 2.20 est on the same build).  Reboots vary by up to ~5%, so a
change smaller than that needs a repeat run.

| Step | Change | MIPS est |
|---|---|---|
| B0 | baseline (hot code in SRAM, no hook) | 2.43 |
| B1 | no 24-bit address mask (`ADDRESS_68K(A) (A)`) | 2.53 |
| B2 | fixed 68030 CPU type + inlined brief extension words | 2.55 |
| B3 | opcode block table at a fixed address | 2.60 |
| B4 | constant memory map (RAM/ROM pointers are constants; checked at boot) | 2.93 |
| B5 | out-of-line accessor copies in SRAM | 3.02 |
| B6 | predecrement long writes as one 32-bit write; `bswap` loads/stores | 3.08 |
| B7 | core 0 sleeps (`__wfe`) between interrupts; core 1 has bus priority | **3.36** |

XIP hit rate stays at 99.8%.  Host checks after each step: `mac030-host`
reaches the Finder and all 13 host tests pass.

Total: 2.43 → 3.36 (+38%).  Next, per the review: keeping the program
counter and registers in locals or a threaded dispatch (maybe 3.6–3.9);
past that needs a higher clock or a new dispatch design.

### Profile after the batch (idle Finder, `-DPROFILE=1`, 16,384 samples)

The estimate with sampling on was 3.37–3.39, the same as without it.  95.5% of
samples are already in SRAM, so code in flash is no longer the bottleneck.
The flash leftovers are `OPER_AY_PI_16`, `m68ki_set_sr_noint` and
`m68ki_check_interrupts`, about 2.2% together.

- **The dispatch loop is 41%.**  `m68k_execute`'s loop is about 25 Thumb
  instructions per guest instruction.  It stores IR, PPC and PC to the CPU
  struct, loads and stores the remaining cycle count, and fetches the opcode
  (PSRAM or flash), byte-swaps it and does the two-level table lookup.  The
  hottest sample (12%) is the instruction after the handler returns.  At
  about 3.1 real MIPS (264MHz), a guest instruction costs about 85 cycles,
  about 35 of them in this loop.
- **The EA helpers are about 12%.**  `OPER_AY_DI_32` alone is 7%; it is out
  of line.
- **Handlers make up the rest,** spread thin: no handler above 2%.

Memory stalls aren't separable with PC sampling.  They show as samples on
the instruction after a load: after the opcode fetch from RAM (`rev16`, 6.5%)
and from ROM (3%).

### SRAM survey (2026-11-09)

Static SRAM use is 289KB of 512KB: `.data` 58KB (52KB of that is hot code),
`.bss` 223KB, and a 2KB heap.  The stacks live in the separate 4KB
scratch_x/y banks.

| Item | Size |
|---|---|
| `mac030_opblocks` (opcode blocks; 437 used of 512) | 64KB (56KB used) |
| Basilisk `scratch` (unused hardware bases point here) | 64KB |
| 1-bit frame buffer (`framebuffer`) | 37.5KB |
| 1-bit inverted scanout copy (`scanout`) | 37.5KB |
| Hot code (handlers, `m68k_execute`, EA helpers, glue, USB) | 52KB |
| PIO USB (endpoint pool and code) | 13KB |
| Opcode block map, slot ROM | 8KB |
| Everything else (libc, strings, prefs, SD, drivers) | about 13KB |

For 256 colors: drop both 1-bit buffers (-75KB), then add the 300KB frame
buffer, two RGB565 line buffers (2.5KB) and a palette (1KB).  That ends at
about 511KB, about 1KB spare.  It fits only on paper.

Why the spec's budget looked roomy: it had no line for Basilisk's 64KB
scratch area, and the opcode blocks came in 8KB over.  Hot code came in
33KB under its 85KB allowance.

Ways to make room:

- Shrink `scratch`.  It only absorbs accesses to hardware the board doesn't
  have.  The VIA spans about 8KB, so 16KB is likely enough, but that needs a
  check.  This would free about 48KB.
- Size `mac030_opblocks` to 440 blocks: frees about 9KB.
- Move cold hot-list handlers back to flash, at a small speed cost.

### Making room (2026-11-09)

- **Scratch:** the 64KB window keeps its Mac addresses (they're baked into
  the patched ROM), but only its middle 16KB is backed; the rest reads as
  unmapped.  A host trace while booting to the Finder showed a single
  scratch access, within 1KB of the center.  No re-run of prep030 is needed.
- **Opcode blocks:** `OPTABLE_MAX_BLOCKS` is now 448 (437 used): 56KB.

Static SRAM went from 289KB to 226KB.  The estimate is unchanged (3.35).
Projected for 256 colors (without the 1-bit buffers, plus the 300KB frame
buffer, line buffers and palette): about 455KB of 512KB, 57KB spare.

## Milestone 3: 256 colors (2026-11-10)

640x480 in 8-bit color (or 1-bit) from a 300KB SRAM frame buffer.  Core 0
converts each line through the Mac's palette into a ring of 16 RGB565
line buffers ahead of the HSTX DMA.

- **SRAM:** `.bss` + `.data` + `.heap` end at 0x20076238 (limit
  0x20078000); 28KB heap free after boot.
- **Speed:** idle Finder with the mouse moving, 75 s: median 3.36 MIPS
  (3.33 to 3.37), the same as milestone 2's 3.35.
- **Late lines:** 0 over those 75 s.  Lines are late only while core 0 is
  blocked: about 13,000 (0.4 s) whenever USB enumerates a device (boot,
  replug) and around blocking UART output from core 0.  A late line shows
  stale pixels, not black.
- **DMA slack:** HSTX's 8-word FIFO holds 16 RGB565 pixels (0.7us), against
  256 in 1-bit.  Any DMA stall longer than that made the monitor blink.
  The causes found were SD-card DMA to and from PSRAM, and SD reads
  fetching their fill byte from flash through XIP.  Both now go through
  SRAM.  Each active line is a single DMA transfer ending in the next
  line's blanking, so chaining between transfers has 6.7us of slack.


## Quick wins from the performance fan-out (2026-11-10)

Three read-only reviews (CPU main loop, graphics, storage/ROM) produced a
ranked list; these four were the cheap, low-risk items.

- **Frame-buffer fast path:** screen accesses miss the inline RAM/ROM
  accessors and went through the full region lookup plus the BII_WATCH
  check, about 90 cycles for a 32-bit write.  The glue now tests the frame
  buffer first (`memmap_fb_ptr`).  Booting to the Finder makes about 576K
  long writes and 101K long reads to the screen, all through this path.
- **DOTT's handlers in SRAM:** on the host, ~20% of DOTT's instructions ran
  handlers from flash; 34 added to `tools/fn_hot_mac030.txt`, 15 that never
  ran above 0.02% removed.  SRAM end 0x20077964 (limit 0x20078000); heap
  free after boot 27KB.
- **Disk:** FatFs fast seek on open files (`hd.img`: 9 fragments, so a seek
  no longer walks up to ~100 FAT sectors); no `f_sync` after whole-sector
  writes; SPI transfers of 16 bytes or fewer by the CPU instead of DMA.

Measured: settled idle 3.20 MIPS, the same as before (3.21-3.24); these
changes target drawing, DOTT and the disk, not idle.  The host screenshot of
a fresh boot is pixel-identical.  On the board the machine felt faster in
use; drawing, disk and DOTT speed were not timed.

Still open from the reviews, by expected gain: global register variables
for the CPU state (+14-18%), a cached PC-to-host offset (+5-10%), a native
DOTT doubling blitter (full-screen update ~80-100ms to ~4ms), native A-trap
dispatch (Finder), skipping the ROM's 10 s wait for a SCSI startup disk, and
a faster SD clock (13.2 to 22MHz).

## Second speed batch (2026-11-10)

Each step measured on the board at the idle Finder (estimate, cycles / 8
per second).

| Commit | Change | MIPS est |
|---|---|---|
| `b929a60` | flat 8 cycles charged in the loop (the old estimate read high), 8000-cycle slices, A-trap check and `m68ki_push_32` in SRAM, SD at 22MHz | 3.20 → 3.29 |
| `5bcadc9` | prep030 skips the ROM's wait for a SCSI startup disk | boot to the Finder 12 s → 3 s |
| `6e0dab0` | `m68ki_cpu`, PC, IR and remaining cycles in r4/r5/r6/r8 (global register variables) | 3.29 → 3.50 |
| `39d0d0a` | no `uxth` after `rev16` on 16-bit big-endian reads | 3.50 → 4.00 |
| `166ebae` | DOTT's 2x doubling copy natively (`dott_blit.c`) | DOTT about 4.7 |

Checked 2026-11-14, flashing `39d0d0a` and the current build back to back
on the same card and devices (idle Finder, 45-60 s each, debugger quiet):
`39d0d0a` read 3.99 on one boot and 3.67 on the next; the current build
3.55.  The idle Finder's estimate moves by up to ~9% between boots of the
same firmware (what its idle loop runs differs), so 4.00 was the top of
that range, not a baseline, and no regression is shown.  Comparing builds
needs a fixed guest workload, not the idle Finder.  (Polling PCSR over SWD
at ~1000 reads a second doesn't change the estimate: 3.67 either way.)

## Profiling over SWD (2026-11-13)

The serial adapter is a Pico running Raspberry Pi's debugprobe, which also
speaks SWD (GP2 SWCLK, GP3 SWDIO, GND to the Fruit Jam's SWD pins; 4MHz
works).  With Raspberry Pi's OpenOCD (`pico-sdk-tools` release build)
attached without halting, memory reads over its TCL port don't disturb the
running machine: reading 6KB a second added no late video lines.  probe-rs
halts the cores on every attach (video garbage, USB stalls) and GDB halts
core 0, so neither suits a live machine.

- **ARM profile:** read each core's DWT PCSR (0xE000101C) about 980 times
  a second and attribute the PCs to ELF symbols.
- **68k profile:** read `m68ki_cpu.ppc` (the CPU struct's PC is only
  written at slice ends in the register-variable build) and cluster by
  Mac address; disassemble those spans from Mac RAM (Musashi's
  disassembler built for the host).
- Slicing a session into one-second windows separates scrolling from
  standing still: the windows where DOTT's frame wait never shows are the
  busy ones.

## DOTT natively: masked copy and mixer (2026-11-13/14)

Profiled in a busy scrolling room (40 s, about 52,000 samples):

- **Core 1:** the dispatch loop was 40%, mostly the stall after fetching
  each opcode from PSRAM; 19% of the time ran handlers from flash, the
  hottest four being exactly the mixer's instructions.
- **Core 0:** line conversion about 40%, no late lines; polling for remote
  BOOTSEL (UART) about 16% and for free sound buffers about 10%.  Headroom,
  not a limit.
- **68k:** DOTT's own sound mixer (CODE 1 0x7b10) 30% overall, 32% while
  busy; its masked sprite copy (0xea3e) 11% / 13%; the frame wait 8%.

Both became EMUL_OPs in the existing CODE 1 patch, each checked by a host
test against a step-by-step model of the 68k routine:

| Commit | Change | Mixer | Masked copy | 68k idle | Seconds with no idle (of 41) |
|---|---|---|---|---|---|
| (before) | | 30.1% | 10.8% | 8.4% | 15 |
| `e3f1832` | masked copy natively | 33.5% | 0 | 13.0% | 5 |
| `2e2756d` + `f52de45` | sound pacing fix, mixer natively | 2.4% | 0 | 46.4% | 1 |

`2e2756d` fixed a real bug found on the way: the Mac's next sound block
was requested while Apple Mixer was still producing the last one, so DOTT
was asked to mix up to twice as fast as the DAC played (43 mixer calls a
second instead of 21.5; sound fast and choppy).  The 68k mixer hid it by
being too slow to keep up (29 calls a second).

**DOTT's frame pacing is the game's own.**  Its frame loop (0x3b7cdc)
waits for a Time Manager counter to reach a target of 6 ticks; its clock
advances 60.2 ticks a second, the same as the Mac's `Ticks`, so it draws
at its designed 10 frames a second, and full-screen scrolls come at about
10-14 updates a second.  With the 68k idle 46% while scrolling, more CPU
speed now shows up as headroom for busier scenes, not smoother scrolling.

The DAC plays 22,051.4 frames a second (timed SWD reads over 60 s) against
a nominal 22,050.
