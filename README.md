# Mac IIpi

A 68030 Macintosh on the Adafruit Fruit Jam:
an emulated Mac IIsi with 8MB of RAM, running System 7.5.3 in 256 colors
at 640x480 over HDMI, with sound, a USB keyboard and mouse, and its disks on
a microSD card.  It plays Day of the Tentacle.

The Mac IIpi grew out of [pico-mac](https://github.com/adafruit/pico-mac), the
Mac Plus emulator for the Raspberry Pi Pico and the Fruit Jam, and keeps its
USB, SD card, PSRAM and video groundwork.  It runs the
[Musashi](https://github.com/kstenerud/Musashi) 680x0 emulator as a 68030
with [Basilisk II](https://github.com/cebix/macemu)'s ROM patches and
drivers, on the RP2350's second core.

## What works

* System 7.1 and 7.5.3 from a hard-disk image, up to four `.img` disks
* Read-only CD-ROM images (`.iso` and `.toast`) through `.AppleCD`, up to two discs
* 256 colors, 16 colors or black and white at 640x480, chosen in the Monitors
  control panel
* Sound through the Fruit Jam's headphone jack and speaker, at 22kHz
* The Mac II startup chime at every start and Restart
* USB keyboard and mouse
* Shut Down and Restart from the Special menu
* The clock and control-panel settings, saved on the SD card

What doesn't, yet:

* No FPU and no MMU: software that needs a math coprocessor or virtual
  memory won't run
* Disks and CD-ROMs are found at startup only; there is no floppy or live disk swapping
* No networking, serial ports or printing
* No battery-backed clock (see [Using it](#using-it))
* One screen size, 640x480

## What you need

* An Adafruit Fruit Jam (RP2350B with 8MB of PSRAM)
* A microSD card, FAT32 or exFAT
* An HDMI display that takes 640x480 at 60Hz (most monitors do; some TVs
  don't), a USB keyboard and a USB mouse
* **A Mac IIsi ROM** (checksum `36B7FB6C`), which you must supply yourself
* **A System 7.5.3 hard-disk image**, which you also make yourself (see
  [Making the System disk](#making-the-system-disk))
* A computer (macOS or Linux) to build the firmware and patch the ROM

No Apple ROM or system software is in this repository, and nothing derived
from the ROM is built into the firmware.

## Getting started

1. **Get the firmware.**  If the project's Releases page has a
   `mac-iipi.uf2`, download it; otherwise build it (see
   [Building](#building)), which gives you `build/mac-iipi.uf2`.

2. **Flash the firmware.**  Connect the Fruit Jam's USB-C port to your
   computer.  Hold button 1 and tap Reset: the board appears as a drive
   called `RP2350`.  Copy `mac-iipi.uf2` onto it.  The board restarts, and
   the display says the Mac IIpi can't start because there is no patched ROM
   yet.  That's expected, and shows the display works.

3. **Patch your ROM**, once, on your computer, from this repository's
   folder:

   ```sh
   tools/prep030.sh path/to/IIsi.rom
   ```

   This builds a small patcher (the first time takes a minute) and writes
   `rom030.uf2` and `rom030.bin` to `images/` next to the repository, outside
   it.  It accepts only the IIsi ROM.  Keep the output to yourself: it is
   made from Apple's ROM.

4. **Flash the patched ROM** the same way as the firmware: hold button 1, tap
   Reset, copy `rom030.uf2` onto the `RP2350` drive.  It goes to its own part
   of flash and stays there across firmware updates.

5. **Set up the SD card.**  Make a folder called `mac030` and put your
   System 7.5.3 disk in it as `hd.img`.  Leave it writable: a read-only disk
   locks the Mac out of saving anything.  Every other `.img` file in `mac030/`
   is mounted too, after `hd.img` and in name order, up to four disks; `.iso`
   and `.toast` files mount as read-only CD-ROMs through `.AppleCD`, up to two
   discs.  The Mac starts from `hd.img` (see
   [Choosing the startup disk](#choosing-the-startup-disk) for another).

6. **Start it.**  Put the card in, plug the keyboard and mouse into the
   Fruit Jam's USB-A ports, and power on (or tap Reset).  You hear the chime,
   see the happy Mac, and reach the Finder.  The first start after an
   unclean switch-off takes longer while the Mac checks its disk.

If something is missing (the ROM, the SD card, a disk image), the screen says
what, with a **Try Again** button: fix it and press a key.  If a firmware
update says the patched ROM "is from another firmware version", repeat steps
3 and 4.  A flashing question mark means the Mac found no system on its
disks: check the disk image (next section).

## Making the System disk

The Mac IIpi boots from a raw HFS hard-disk image: the bytes of the disk, with
no header in front.  The easiest way to make one is
[Basilisk II](https://github.com/kanjitalk755/macemu) on your computer:

1. Get the System 7.5.3 installer.  Apple gave it away as a free download in
   1996; copies are kept by Mac preservation sites.
2. In Basilisk II's settings, create a new hard disk (a few hundred MB is
   plenty; FAT32 limits a file on the card to 4GB).  Basilisk II's disk files
   are raw images, as the Mac IIpi needs.
3. Boot the installer in Basilisk II, initialise the new disk when the Mac
   asks, and install System 7.5.3.  In **Customize** (or Custom Install),
   choose the system for **any supported computer** (Universal), so it suits
   a Mac IIsi rather than whichever Mac Basilisk II is pretending to be.
4. Add your software, shut the Mac down, and copy the disk file to the card
   as `mac030/hd.img`.

Images made by Disk Copy (`.image`, `.dc42`) or other tools that put a header
in front of the data need converting to raw first.

## Using it

* **Keyboard:** a PC keyboard works with the Mac keys where they sit on an
  Apple keyboard.  Alt is Command and the Windows key is Option.  Caps Lock
  latches, as on an Apple keyboard.
* **Mouse:** either button clicks.
* **Shut Down** saves your settings and shows "It is now safe to switch off
  your Mac IIpi".  Switch off there, or press a key or click to start again.
  Switching off without shutting down makes the Mac check its disk next time.
* **Restart** works as on a real Mac, chime and all.
* **Clock:** the Fruit Jam has no battery-backed clock.  The time you set in
  the Date & Time control panel is saved to `mac030/clock.bin` when you set it
  and every 10 minutes, so after the board has been off, the clock is behind
  by the time it was off.  Without that file the clock starts at 1 January 2026.
* **Settings** from the control panels (PRAM) are kept in `mac030/xpram.bin`.

### Choosing the startup disk

The Mac IIpi starts from `hd.img` until you choose another disk in the
Startup Disk control panel; Restart then starts from that one.  The choice
is kept in `mac030/startup.txt`, a text file holding the disk's name, for
example:

```
sys71.img
```

You can also write the file yourself, on your computer, to choose before
the Mac starts.  The other disks still mount.  Delete the file, or empty
it, to go back to `hd.img`.

## Building

You need:

* A C and C++ compiler, `make` and `git` (on macOS, the Xcode Command Line
  Tools; on Debian or Ubuntu, `build-essential` and `git`)
* [CMake](https://cmake.org/) 3.13 or later, and Python 3
* The [Arm GNU toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
  (`arm-none-eabi-gcc`; developed with 14.2) on your `PATH`
* The [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
  2.2.0 or later, next to this repository as `../pico-sdk` (its submodules
  aren't needed)

```sh
git clone -b 2.2.0 https://github.com/raspberrypi/pico-sdk
git clone --recursive https://github.com/sixvolts/fruitjam-mac-IIpi
cd fruitjam-mac-IIpi
./build.sh
```

The firmware lands in `build/mac-iipi.uf2`.  The first build also downloads
and builds `picotool` (into `./picotool`), which needs a network connection
and takes a few minutes.  If you cloned without `--recursive`, run
`git submodule update --init` first.  If the SDK is somewhere else, set
`PICO_SDK_PATH`.

Settings for CMake go after `--`, for example:

* `./build.sh -- -DMAC030_288MHZ=OFF` lowers `clk_sys` to 264MHz (1.20V core,
  132MHz flash and PSRAM) if a board prefers less core overclock.
* `./build.sh -- -DPSRAM_CLKDIV=2` overclocks PSRAM to 144MHz at 288MHz
  `clk_sys` (11MHz past the APS6404L's 133MHz rating) for a small extra
  graphics boost; stability varies by chip.  Leave Flash at its default 96MHz
  (`FLASH_CLKDIV=3`) — 144MHz Flash fails on some boards.
* `./build.sh -- -DMAC030_CHIME=` builds without the startup chime;
  `-DMAC030_CHIME=/path/to/chime.wav` uses a different sound (8- or 16-bit
  PCM, any rate).
* `CMakeLists.txt` lists the others.

**About overclocking:** the Mac IIpi runs the RP2350 at 288MHz by default
(576MHz USB PLL, 1.25V core), well above its rated 150MHz, while keeping both
Flash and PSRAM safely inside their 133MHz rating at 96MHz (`CLKDIV=3`).  Like
overclocking a PC, running above rated clocks may shorten the chip's life by an
amount nobody can say, and stability may vary from chip to chip (try
`-DMAC030_288MHZ=OFF` for 264MHz / 1.20V if needed).  Use it at your own
discretion.

### Debug output

The firmware reports its progress, and why it stopped if it did, on UART0:
TX on pin A4 (GPIO 44), 115200 baud, through any 3.3V USB-serial adapter.
To use the D8/D9 pins instead, build with
`./build.sh -- -DUART=1 -DUART_TX=8 -DUART_RX=9`.

For development:

* `./build.sh -p` adds a once-a-second speed report (emulated MIPS); its
  firmware is `build_perf/mac-iipi-perf.uf2`.
* With `-DREMOTE_BOOTSEL=1` as well as the D8/D9 UART, `tools/flash.sh
  FILE.uf2` reboots the board into its flashing mode over that UART and
  copies the file, so you don't have to press buttons.  It is written for
  macOS and a Raspberry Pi Debug Probe.

### Running on macOS (for development)

The Mac IIpi also builds as a macOS program, from the same code, for testing
without the board:

```sh
make -C src/mac030 test          # unit tests
make -C src/mac030 mac030-host   # the whole machine
src/mac030/build/mac030-host ../images/rom030.bin DIR --until-app Finder --png screen.png
```

`DIR` holds `mac030/hd.img` as on the SD card.  Work on a copy of your disk:
the program writes to it.

## How it works

Core 1 runs the 68030: Musashi, with Basilisk II's ROM patches and its disk,
CD-ROM (`.AppleCD`), video, sound, ADB and clock drivers (`external/basilisk`),
plus native ARM accelerators for Mac IIsi A-trap dispatch, SANE (`_FP68K`),
QuickDraw blits, and game-specific blitters/mixers (`src/mac030`).  The Mac's
8MB of RAM is in PSRAM; the patched ROM runs from flash.  Core 0 converts the
Mac's frame buffer to RGB565 for the HDMI output (HSTX), runs the USB host for
the keyboard and mouse, and feeds the I2S sound chip.

Logic that doesn't need the board (key mapping, the clock, disk lists, the
message screen, the chime) is plain C with unit tests in `src/mac030/tests`.
`docs/PLAN-030.md` and `docs/PERF.md` are the development log: the plan, the
decisions and the measurements that got the machine here.

## Credits

* [pico-mac](https://github.com/evansm7/pico-mac) by Matt Evans
* The Fruit Jam port of pico-mac (HSTX video, PSRAM, USB host, sound) by
  Jeff Epler and Adafruit
* [umac](https://github.com/evansm7/umac) by Matt Evans, whose Musashi
  speed-ups and opcode tools the Mac IIpi still uses
* [Basilisk II](https://github.com/cebix/macemu) by Christian Bauer and the
  macemu contributors, from [kanjitalk755's macemu](https://github.com/kanjitalk755/macemu)
* [Musashi](https://github.com/kstenerud/Musashi) by Karl Stenerud
* TinyUSB, Pico-PIO-USB, pico-extras and no-OS-FatFS-SD-SPI-RPi-Pico (see
  `THIRD-PARTY.md`)

The Mac IIpi was developed with help from Claude, Anthropic's AI assistant.

## Licence

Most of the code written for this project is under the MIT licence
(`LICENSE`).  Basilisk II, and the files written to build with it (listed in
`THIRD-PARTY.md`), are under the GNU GPL, version 2 or later, so a Mac IIpi
firmware image as a whole is distributed under GPLv2 or later.
`THIRD-PARTY.md` lists which files are under which licence.  The startup
chime is a recording of Apple's Macintosh II startup sound and is not covered
by either licence.
