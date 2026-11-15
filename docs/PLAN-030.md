# 68030 plan

> **A development log.**  It records how the Mac IIpi was built, from the
> Mac Plus emulator it started as.  Commands and paths here are as they were
> at the time: `fruitjam-build.sh -3` is now `build.sh`, and the Mac Plus build
> and `external/umac` have since been removed.

How we get from today's working Mac Plus emulator (68000, 4MB in PSRAM,
System 6.0.8, USB keyboard and mouse) to a 16MHz-class 68030 Mac with 8MB
running System 7 from SD. It follows the phases in the project brief, ordered
by what can start now.

## Where we are (2026-10-21)

- The stock 4MB build boots on the Fruit Jam. The default no-SD build used to
  boot-loop on every build, official release included, because the built-in
  disc image is a DiskCopy 4.2 file. Fixed in `53b78f5`.
- Phase 0 perf reporting and the Phase 1 memtest are written but not yet run.
  Both report over UART0, which we can't read yet.
- The IIci ROM is in hand and checked: `368CADFE`, 512KB, version `067c`
  (32-bit clean). Basilisk II's ROM check accepts exactly this kind of ROM.
- The IIsi ROM (`36B7FB6C`) is the target (see A1b); the Classic II ROM checks out too.

## Shopping list

| Item | What to get | Needed for |
|---|---|---|
| USB-serial adapter | Any **3.3V** adapter (CP2102, FT232, CH340), or a Raspberry Pi Debug Probe. Wire its RX to GPIO 44 and GND to GND; check the Fruit Jam pinout for where GPIO 44 is broken out. 115200 8N1. | All on-board measurements: phases 0, 1, 3 and 5 |
| microSD card | Any 4 to 32GB card, formatted FAT32. | System 7 on the board |
| System 7 images | **7.1** for the Plus emulator now (7.0.1 to 7.5.5 run on a Plus; 7.1 is light). **7.5.x** for the 030 machine later. Raw HFS, or DiskCopy 4.2 now that headers are skipped. A ready-made bootable hard-disk image is easiest. | Plus System 7 test; phases 4 and 5 |

Put a Plus image on the card as `umac0w.img` (writable) or `umac0ro.img`
(read-only).

## Licensing: GPLv2 for now (decided 2026-10-21)

We accept GPLv2 for now to keep the work simpler: A2 ports Basilisk II's ROM
patches and drivers directly. The long-term preference is still to avoid
GPL, so clean-room remains an option for later, and the inventory below is
what it would have to replace (plus whatever we port from Basilisk II from
here on).

The firmware already contains GPLv2 code:

| File | Origin | Used by |
|---|---|---|
| `umac/src/disc.c` | Basilisk II (GPLv2) | Host side of the disk driver |
| `umac/include/b2_macos_util.h` | Basilisk II (GPLv2) | `disc.c` |
| `umac/macsrc/sonydrv.S` | Basilisk II (GPLv2) | 68K disk driver patched into the ROM |
| `umac/include/keymap.h` | Mini vMac (GPLv2) | pico-mac's `kbd.c` |
| `FatFs_SPI/sd_driver/demo_logging.c` | FreeRTOS demo code (GPLv2 with exception) inside an Apache 2.0 file | The SD library's logging |

(`keymap_sdl.h`, also Mini vMac, is only in umac's desktop SDL build.)

The options:

- **Accept GPLv2:** port Basilisk II's ROM patches and EMUL_OP drivers
  directly. This is the fastest route.
- **Clean-room:** use Basilisk II and Mini vMac only as documentation of
  *what* has to be done. Write each patch and driver from Apple's
  documentation (Inside Macintosh, the Guide to the Macintosh Family
  Hardware) and our own disassembly of the ROM, and replace the five files
  above. That keeps everything MIT, like pico-mac, umac and Musashi.
  Rewriting the disk driver is also a good warm-up, because the 030 machine
  needs the same kind of driver. This is not legal advice; get a lawyer's
  view before anything ships commercially.

## Track A: desktop work (can start now, no new hardware)

### A1. Reference boot in stock Basilisk II

Basilisk II never runs on the RP2350. It's here because it already is the
machine we plan to build. Like our design, it runs a patched 32-bit clean
ROM with no MMU and no emulated Mac hardware, and handles disk, video and
input with high-level drivers reached through `0x71xx` EMUL_OP traps. Our
firmware is the same idea with Musashi instead of UAE as the CPU, PSRAM
instead of host RAM, and the SD card instead of host files. Running it
first buys us three things:

1. **A cheap go/no-go on the configuration.** If the IIci ROM with System
   7.5, a 68030, no FPU, 8MB and 1bpp video boots to the Finder, the design
   works for exactly the machine we want. If something in that list breaks
   (no FPU is the likeliest), we find out in an hour instead of after weeks
   of firmware work.
2. **A known-good reference while we build our own.** When our version
   hangs, we compare against a working run of the same ROM and disk: how
   far boot gets, what's on screen, and which drivers have been called by
   then.
3. **A boot-time budget.** Instruction counts and timings from a working
   boot tell us roughly how long the board will take to reach the Finder at
   the speed Phase 3 measures. That's the Phase 5 gate.

Running the program is fine under either licensing choice; only copying its
code is a question.

Steps:

- Install Basilisk II on this Mac. Configure the IIci ROM, `cpu 3`,
  `fpu false`, 8MB, 512x342 at 1bpp, and a System 7.5 disk.
- Gate: System 7.5 boots to the Finder and runs an app.

**Result (2026-10-21): the gate passes only with an FPU.**

Setup: Basilisk II built from kanjitalk755/macemu `f532be3` (arm64,
interpreted UAE core, no JIT); System 7.5.3 installed from the retail CD
onto a 500MB disk image, using the IIci ROM with the FPU on; 68030, 8MB.

| ROM | FPU | Result |
|---|---|---|
| IIci (`368CADFE`) | on | Boots 7.5.3 from CD and from disk to the Finder; apps run |
| IIci | off | Stalls before video in all four runs (two CD boots, two disk boots). The CPU spins in a `move.w d16(a0),d0` / `bgt` loop, waiting on a value that never changes |
| IIsi (`36B7FB6C`) | off | Video starts, then a system-error bomb (no ID shown) |
| IIsi | on | Same bomb |
| Classic II (`3193670E`) | off | "unimplemented trap" bomb, even with Extensions, Control Panels and System 7.5 Update all disabled |
| Classic II | on | Same "unimplemented trap" bomb |
| Quadra 610/650 (`F1A6F343`), 68040 | on | Video starts (build sanity check only) |

What this means:

- **The IIci ROM is still the right choice:** it's the only 030 ROM of the
  three that Basilisk II boots. The IIsi and Classic II failures don't depend
  on the FPU, so they're gaps in Basilisk II's support for those ROMs, not
  FPU problems.
- **The design's "no FPU" assumption fails for the IIci ROM.** It needs an
  FPU just to get through boot. A2 has to choose one of:
  1. **Emulate the FPU.** umac's Musashi already has 68881 emulation and
     SoftFloat. It costs flash and SRAM, but nothing at runtime unless
     software uses floating point. Simplest and most compatible.
  2. **Patch the boot path.** Find where the IIci ROM waits on the FPU (the
     stall loop above) and patch it, so the Mac boots and reports "no FPU".
     Software that needs an FPU would then fail, as on a real FPU-less Mac.
  3. Both: patch first to get a boot, add FPU emulation later.
- Not yet explained: the 7.5.3 install uses only about 3MB of the disk, which
  is small, though it boots and runs fine on the IIci.

### A1b. IIsi ROM in Basilisk II (done 2026-10-21)

**Decision: the target ROM is the IIsi** (`36B7FB6C`), a 68030 Mac that
shipped without an FPU, so its ROM doesn't need one. The IIci stays as a
comparison.

**Why it bombed:** a local Basilisk II build with a trap log showed the IIsi
and Classic II failing on the same call. A few seconds into startup, System
7.5.3 calls `_EgretDispatch` (trap `A092`), which is unimplemented, and the
Mac shows "unimplemented trap". Egret is the microcontroller behind ADB,
PRAM and the clock on the IIsi, Classic II and LC family. The IIci has none,
and Basilisk II doesn't emulate it.

**Result:** with `_EgretDispatch` stubbed to return success, the **IIsi
boots 7.5.3 to the Finder with no FPU**. The only Egret request during boot
was a pseudo command `01/0E` (from memory, "send DFAC", sound chip setup),
which is safe to fake. The patch, build notes and prefs were kept
outside this repository.

What this means for A2 and C:

- **No FPU needed:** the FPU options under A1 only apply to the IIci now.
- **Egret becomes one of our drivers.** Our machine needs an
  `_EgretDispatch` that does more than return success: PRAM and the clock
  (later the board's RTC and CR2032), ADB from USB HID, and harmless
  answers to the rest. Logging every request it receives in A2 shows which
  commands real software needs.

### A2. Desktop 030 harness

A small host program that gives us the real emulator core with a fast
edit-run loop:

- Musashi from umac's tree, built with `M68K_EMULATE_030` on, PMMU off,
  FPU off and prefetch off (umac's `m68kconf.h` has no 030 line yet).
- A flat 32-bit memory map: RAM at 0, the ROM at Basilisk II's ROM base,
  nothing else.
- ROM patches for the IIsi ROM: port Basilisk II's `rom_patches.cpp`,
  which already handles 512KB ROMs with no MMU, plus our `_EgretDispatch`
  (see A1b).
- An EMUL_OP dispatcher (the `0x71xx` opcodes) on Musashi's
  illegal-instruction callback, starting with: reset/init, disk (umac's
  driver), video (a 1bpp framebuffer dumped to PNG or shown with SDL),
  XPRAM, timer, tick and Egret.
- Gate: happy Mac on the desktop with Musashi as the core.
- Then: boot to the Finder. Count instructions from reset to the Finder to
  set the board's boot-time budget.

**Result (2026-10-21): gate passed, and more.** As a first step we swapped
Basilisk II's own CPU core (UAE) for Musashi, keeping everything else (ROM
patches, drivers, the Egret stub), so any breakage could only come from the
CPU. **The IIsi ROM boots System 7.5.3 to the Finder on Musashi as a 68030
with no FPU, and apps run.**

Where it lived: a local macemu checkout, branch `musashi-cpu`, directory
`BasiliskII/src/musashi_cpu` (now `external/basilisk/musashi_cpu` here):

- a copy of umac's Musashi with our fixes;
- `m68kconf.h`;
- `basilisk_glue.cpp`, which implements Basilisk II's CPU interface on
  Musashi;
- a `Makefile` building `libmusashi_cpu.a`, which the Xcode project links in
  place of the UAE core;
- `tools/romdasm`, a ROM disassembler.

Debugging aids built in: an instruction-history dump at the first bad
memory access, and `BII_DIFFTRACE=<file>`, which writes a per-instruction
register trace. The UAE build has a matching trace, which pinned down the
first CPU bug in one run.

**Musashi lessons the firmware's 030 build must carry over.** All of these
are in umac's Musashi fork or its config, so they also matter for pico-mac:

1. **Enable the lower CPU classes.** `M68K_EMULATE_010`, `M68K_EMULATE_EC020`
   and `M68K_EMULATE_020` must be on, not just `030`. With them off, Musashi
   defines the "020 or later" checks as false and `CPU_TYPE_IS_000` as true.
   The 68030 then decodes addressing modes like a 68000 (no scaled index),
   which broke the ROM 3,822 instructions in.
2. **Don't use `M68K_FIXED_CPU_TYPE` for an 030.** Its assert compares the
   public CPU enum with the internal bit flags, and they only agree for the
   68000.
3. **Bug in umac's fork: include order.** `m68kcpu.c` included `m68kops.h`
   before the config. With runtime tables the table builder then became an
   empty inline, the table was never filled, and the first instruction
   jumped to NULL. Fixed by swapping the includes.
4. **Bug in umac's fork: cycle counts.** `SET_CPU_CYCLECOUNT` ignored its
   arguments, leaving most opcodes at 0 cycles, so an execute slice never
   ended. Fixed.
5. **Interrupts.** Without `M68K_EMULATE_INT_ACK`, Musashi drops the
   interrupt level after taking one. A level-triggered source (Basilisk II's
   `InterruptFlags`, and later the firmware's) must be re-asserted every
   slice.
6. **CACR reads 0 on the 030.** No caches are emulated, matching Basilisk
   II's UAE core; the ROM checks CACR and takes a different path otherwise.
7. **Additions:** an FPU-present flag (FPU instructions take the F-line
   trap when it's off, as on a real FPU-less Mac), and an A-line callback
   (used for the Egret stub).

Bugs 3 and 4 only show up with runtime-built tables, which umac's 68000
build doesn't use, but an 030 firmware build will need tables that are
correct for the 030 either way.

Not done yet: counting instructions from reset to the Finder. The next A2
work is a leaner harness: drop the SDL, audio and network parts, and add a
real Egret driver.

### A3. Offline ROM patching tool

The same patch code, run once on the workstation to write a patched ROM
image for the firmware (the `umac -W` flow). ROMs stay user-supplied and out
of git.

### A4. DOTT desktop check (done 2026-11-08)

Milestone 1 of the DOTT-in-colour design:
Day of the Tentacle (Mac CD, v1.0) on our machine in Basilisk II: Musashi
68030, no MMU, no FPU, IIsi ROM, 8MB, 640×480 in 256 colors.

**It plays.** Intro, gameplay, save (⌘S) and reload (⌘O) all work, with the
game copied to the hard disk (`tools/dott-hd.sh`) **and its CD image
mounted**: launched from the hard disk alone it says it can't find its CD.
The board therefore needs Basilisk's CD-ROM driver reading the image from SD
(the spec's fallback), unless a cheaper trick (such as naming the hard disk
like the CD) satisfies the check. No FPU needed.

**Bug found and fixed on the way: a lost wakeup in Basilisk II's macOS
Time Manager thread** (`timer.cpp`, `PRECISE_TIMING_MACH`; macemu
`8a1c5ed5`). The thread was woken by suspend, `thread_abort`, resume; if it
had read the old wakeup time but not yet gone to sleep, the wakeup was lost
and every self-repriming task stopped. DOTT froze within minutes on the
Musashi core (the UAE core, which uses the same timer code, failed
earlier with a system error). Now a mutex and condition variable. **For the board:** run Time
Manager deadlines from the CPU loop on core 1, with no timer thread, so
there is nothing to race.

**Speed sweep.** `BII_MIPS_CAP_FILE` changes the cap while the game runs;
the frame count is the game's own frame counter (`BII_WATCH=774cb2`; the
game paces itself at 10 frames a second). Measured MIPS runs above the cap
because interrupt-time code (Time Manager tasks, sound) isn't paused
mid-burst; it is the real instruction rate, comparable with the board's.
The cap models only instruction rate, not the board's memory or I/O.

| Cap | Measured MIPS | Frames/s (mean) | Seconds under 10 | Feel |
|---|---|---|---|---|
| none | ~118 | 10.0 | 0 | reference |
| 8 | 8.6 | 9.9 | 11 of 66 | same as uncapped |
| 5 | 6.1 | 9.7 | 45 of 200 | same, occasional tearing |
| 4 | 5.2 | 9.3 | 33 of 136 | very playable; one hard stutter in a short cutscene |
| 3 | 4.4 | 9.1 | 27 of 77 | playable; tears when panning |
| 2 | 3.7 | 8.2 | 62 of 123 | runs; panning in large rooms very slow |
| 2, music off | 3.4 | 7.2 | 68 of 95 | no better |
| 2, Interlaced, music off | 3.4 | 8.8 | 29 of 79 | looks worse; tearing unchanged |

Conclusions:

- **Target: about 4.5 MIPS measured** keeps the game near full pace;
  **3.5 MIPS** is the floor where it still plays. The B3 benchmark gave
  4.1 MIPS on the board, so we are close but real System 7 code will run
  slower than the benchmark: keep core speed work on the list.
- **Screen drawing is the bottleneck, not music.** Panning (whole-screen
  redraws in large rooms) is what degrades; music off didn't help. This
  backs the SRAM frame buffer and a fast screen path.
- **Tearing comes from slow screen copies.** There is none uncapped; under
  a cap the game's copy to the screen spans more than one display refresh,
  so the display shows a half-updated frame (Interlaced didn't change how it
  looked). The board scans out the frame buffer while the Mac writes it, so
  expect the same at board speed; a real IIsi/IIci, scanning out of main
  RAM, likely did too. Faster screen writes (SRAM frame buffer) shrink it.

## Track B: on the board (needs the USB-serial adapter)

### B1. Phase 0 baseline

Flash the `-p` build and record MIPS and XIP hit rate for boot, an idle
Finder and an app, at 132MHz. Log them in `docs/PERF.md`.

### B2. Phase 1: overclock + PSRAM

Flash the `-t` memtest at 132MHz, then 264MHz. Read the shmoo grid, soak at
least 30 minutes, and follow the experiment order in `docs/PERF.md`.
Gate: zero errors at 264MHz, then a long System 7 session on the Plus build.

### B3. Phase 3: 030 core benchmark (go/no-go)

- Needs `m68k-elf-gcc` on this Mac to build Dhrystone and a loop mix for the
  030.
- A standalone firmware runs the guest benchmark with Musashi in 030 mode and
  times it with DWT CYCCNT, in three setups: guest RAM in SRAM, guest RAM in
  PSRAM, and PSRAM RAM plus a ROM region in flash.
- Gate: at least 3 guest MIPS in the third setup at 264MHz. Around 2 means
  optimize (Phase 2 below, 300MHz); below 2 means rethink the core.

### B4. Phase 2: get the core out of the XIP cache (if B3 needs it)

- Move the 256KB opcode jump table to SRAM. About 430KB is free, and the
  dispatch loop and memory accessors are already in SRAM.
- Read the framebuffer through the uncached alias or DMA, since the 60Hz
  copy currently flushes the XIP cache every frame.
- Re-measure with the perf build after each change.

## Track C: the 030 machine on the Fruit Jam (Phase 5)

Port the A2 harness to the board as a new build option, keeping the Plus
build intact:

- **Memory:** all 8MB of PSRAM as Mac RAM.
- **ROM:** the pre-patched IIci ROM in flash via XIP.
- **Disk:** the SD card through the EMUL_OP disk driver.
- **Video:** 512x342 1bpp through HSTX, mirrored from guest RAM.
- **Input:** USB HID through the existing path, fed to the emulated ADB
  layer.
- **Flash budget:** about 512KB of ROM plus code, well under 2MB as long as
  the 030 build drops the built-in floppy image (SD only). Add the build-time
  size check here.

Gate: System 7 boots to the Finder from SD, with boot time within about 2x a
real Classic II.

## Order

1. ~~A1 and A1b~~: done. The IIsi boots 7.5.3 in Basilisk II with an Egret stub.
2. ~~Licensing~~: GPLv2 for now.
3. A2: Musashi boots 7.5.3 to the Finder inside Basilisk II (done); next a leaner harness and a real Egret driver, then A3.
4. ~~B1 and B2~~: done 2026-11-08 with a Pico 2 W as the serial probe. Baseline 0.94 MIPS at
   132MHz (System 6 idle); 264MHz + PSRAM passed the memtest soak and a 30-minute System 7.5.3
   session at 1.9 MIPS. See `docs/PERF.md`.
5. B3 once A2's core configuration is settled; B4 if B3 asks for it.
6. C once A2 boots to the Finder and B3 passes.
7. ~~A4~~: done 2026-11-08. DOTT plays at 256 colors on the desktop machine; target about 4.5 MIPS, floor 3.5.
8. ~~Milestone 2 (Track C)~~: done 2026-11-09. System 7.5.3 boots to the Finder from SD on the Fruit Jam in about 55 s (8MB, 640x480 1-bit); see `docs/PERF.md`. About 1 MIPS on the board at the idle Finder: speed is milestone 4's job.

## Risks to watch

- **Musashi 030 with no MMU:** the IIci ROM builds MMU tables at boot.
  Basilisk II patches that out, but it relies on UAE's behavior. Expect some
  patch-by-patch work in A2.
- **FPU:** confirmed in A1. The IIci ROM won't boot without one under
  Basilisk II. See the options under A1's result; this is now a design
  decision for A2, not just a risk.
- **Speed:** every figure in the brief is an estimate until B1 and B3 run.
- **Flash cache pressure:** a 512KB ROM through the 16KB XIP cache. Watch
  `xip_hit` once the 030 machine runs.
