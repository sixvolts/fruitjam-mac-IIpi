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

* System 7.5.3 from a hard-disk image, up to four disks
* 256 colors or black and white at 640x480, chosen in the Monitors control panel
* Sound through the Fruit Jam's headphone jack and speaker, at 22kHz
* The Mac II startup chime at every start and Restart
* USB keyboard and mouse, plugged into the Fruit Jam's USB ports
* Shut Down and Restart from the Special menu
* The clock and control-panel settings, saved on the SD card

What doesn't, yet:

* No FPU and no MMU: software that needs a math coprocessor or virtual
  memory won't run
* Disks are found at startup only; there is no floppy, CD-ROM or disk swapping
* No networking, serial ports or printing
* No battery-backed clock (see [Clock](#using-it))
* One screen size, 640x480

## What you need

* An Adafruit Fruit Jam (RP2350B with 8MB of PSRAM)
* A microSD card, FAT32
* An HDMI display, a USB keyboard and a USB mouse
* **A Mac IIsi ROM** (checksum `36B7FB6C`), which you must supply yourself
* **A System 7.5.3 hard-disk image** (raw HFS, no header), which you also
  supply.  Apple released 7.5.3 as a free download; make the disk in an
  emulator such as Basilisk II.

No Apple ROM or system software is in this repository, and nothing derived
from the ROM is built into the firmware.

## Getting started

1. **Build the tools and firmware** (see [Building](#building)), then patch
   your ROM once on your computer:

   ```sh
   tools/prep030.sh path/to/IIsi.rom
   ```

   This writes `rom030.uf2` and `rom030.bin` to `../images/`, outside the
   repository.  It accepts only the IIsi ROM.  Keep the output to yourself:
   it is made from Apple's ROM.

2. **Flash the patched ROM** once.  Hold button 1 on the Fruit Jam and tap
   Reset; the board appears as a drive called `RP2350`.  Copy `rom030.uf2`
   onto it.  The ROM goes to its own part of flash and stays there across
   firmware updates.

3. **Flash the firmware** the same way: `build/mac-iipi.uf2`.

4. **Set up the SD card.**  Make a folder called `mac030` and put your
   System 7.5.3 disk in it as `hd.img`.  Leave it writable: a read-only disk
   locks the Mac out of saving anything.  Every other `.img` file in
   `mac030/` is mounted too, after `hd.img` and in name order, up to four
   disks.

5. Put the card in, plug in the display, keyboard and mouse, and power on.

If something is missing (the ROM, the SD card, a disk image), the screen says
what.  If a firmware update says the patched ROM "is from another firmware
version", run step 1 and 2 again.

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
* **Startup chime:** to use a different sound, build with
  `-DMAC030_CHIME=/path/to/chime.wav` (8- or 16-bit PCM, any rate); to build
  without one, pass `-DMAC030_CHIME=`.

## Building

You need:

* [CMake](https://cmake.org/) and Python 3
* The [Arm GNU toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
  (`arm-none-eabi-gcc`; developed with 14.2) on your `PATH`
* The [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
  2.2.0 or later, checked out next to this repository as `../pico-sdk`

```sh
git clone --recursive https://github.com/sixvolts/fruitjam-mac-IIpi
cd fruitjam-mac-IIpi
./build.sh
```

The firmware lands in `build/mac-iipi.uf2`.  Settings for CMake go after
`--`, for example `./build.sh -- -DMAC030_CHIME=`; `CMakeLists.txt` lists
them.  If the SDK is somewhere else, set `PICO_SDK_PATH`.

**About overclocking:** the Mac IIpi runs the RP2350 at 264MHz, well above
its rated 150MHz.  Like overclocking a PC, it may shorten the chip's life by
an amount nobody can say, and it may vary from chip to chip.  Use it at your
own discretion.

### Debug output

The firmware reports its progress on UART0 (TX on GPIO 44, 115200 baud).
To use the labelled D8/D9 pins instead, build with
`./build.sh -- -DUART=1 -DUART_TX=8 -DUART_RX=9`.  With
`-DREMOTE_BOOTSEL=1` as well, `tools/flash.sh FILE.uf2` can reboot the board
into its flashing mode over that UART, so you don't have to press buttons.
`./build.sh -p` adds a once-a-second speed report (emulated MIPS).

### Testing on a Mac

The Mac IIpi also builds as a macOS program, from the same code, for testing
without the board (macOS only for now):

```sh
make -C src/mac030 test          # unit tests
make -C src/mac030 mac030-host   # the whole machine
src/mac030/build/mac030-host ../images/rom030.bin DIR --until-app Finder --png screen.png
```

`DIR` holds `mac030/hd.img` as on the SD card.  Work on a copy of your disk:
the program writes to it.

## How it works

Core 1 runs the 68030: Musashi, with Basilisk II's ROM patches and its disk,
video, sound, ADB and clock drivers (`external/basilisk`), and a board layer
in `src/mac030` that connects them to the Fruit Jam.  The Mac's 8MB of RAM is
in PSRAM; the patched ROM runs from flash.  Core 0 converts the Mac's frame
buffer to RGB565 for the HDMI output (HSTX), runs the USB host for the
keyboard and mouse, and feeds the I2S sound chip.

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

The code written for this project is under the MIT licence (`LICENSE`).
Basilisk II and the code that builds with it are under GPLv2, so a Mac IIpi
firmware image as a whole is distributed under GPLv2.  `THIRD-PARTY.md` lists
which files are under which licence.  The startup chime is a recording of
Apple's Macintosh II startup sound and is not covered by either licence.
