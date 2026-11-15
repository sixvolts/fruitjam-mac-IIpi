# Third-party code and licences

Most of the code written for this project is under the MIT licence
(`LICENSE`); the files listed under GPLv2 below are the exceptions.  This
repository also carries code from other projects, under their own licences.
This is a summary, not legal advice.

## GPLv2 or later: Basilisk II and what builds with it

The Mac IIpi (the 68030 machine) runs Basilisk II's ROM patches and drivers.
These files are under the GNU General Public License, version 2 or later
(`external/basilisk/COPYING`):

| Files | Origin |
|---|---|
| `external/basilisk/` (everything, including `musashi_cpu/`, the glue that runs Basilisk on Musashi) | Basilisk II, (C) 1997-2008 Christian Bauer and contributors, from [kanjitalk755/macemu](https://github.com/kanjitalk755/macemu) commit `f532be3d3d`; local edits are marked `mac030:` |
| The C++ files in `src/mac030/` and `src/mac030/pico/` (the `*_board.cpp` files, `input.cpp`, `platform.cpp`, `stubs.cpp`, `boot030.cpp`), and the C++ tests in `src/mac030/tests/` | Written for this project as Basilisk II's platform layer; some carry Basilisk code.  Each starts with an `SPDX-License-Identifier: GPL-2.0-or-later` line |
| `tools/prep030/` and `tools/mac030-host/` | Written for this project; they build with Basilisk II (same SPDX line) |

The C files in `src/mac030/` (key mapping, clock, disks, message screen,
chime, scan-out, sound ring and so on) are this project's own and MIT.

**What this means for the firmware:** a Mac IIpi firmware image combines
MIT and GPLv2-or-later code, so the image as a whole is distributed under
GPLv2 or later.  If you share
a firmware binary, share or point to the matching source, as the GPL asks.
This repository is that source.

## Other licences

| Path | Project | Licence |
|---|---|---|
| `external/basilisk/musashi_cpu/Musashi/` | [Musashi](https://github.com/kstenerud/Musashi) 680x0 emulator, Karl Stenerud, with [umac](https://github.com/evansm7/umac)'s and this project's changes | Musashi licence (MIT-style; see its `readme.txt`) |
| `external/basilisk/musashi_cpu/Musashi/softfloat/` | SoftFloat release 2b, John R. Hauser, as packaged by MAME | SoftFloat licence (derivative works allowed with its notices kept; see its `README.txt`) |
| `tools/decorate_ops.py` | From umac, Matt Evans | MIT |
| `external/pico-extras/` | [pico-extras](https://github.com/raspberrypi/pico-extras), Raspberry Pi; Adafruit's RP2350B I2S changes | BSD-3-Clause |
| `external/no-OS-FatFS-SD-SPI-RPi-Pico/` | [no-OS-FatFS-SD-SPI-RPi-Pico](https://github.com/carlk3/no-OS-FatFS-SD-SPI-RPi-Pico), Carl J. Kugler III, with FatFs by ChaN; Matt Evans's `disable-rtc` branch | Apache 2.0 (FatFs: its own BSD-style licence; `demo_logging.c`: FreeRTOS demo code, GPLv2 with exception) |
| `lib/Pico-PIO-USB/` | [Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB), sekigon-gonnoc; Scott Shawcroft's `better_timeouts` branch, plus two fixes from this project (low-speed handshake gap, transmit time-outs) | MIT |
| `lib/tinyusb/` (git submodule) | [TinyUSB](https://github.com/hathach/tinyusb), Ha Thach | MIT |
| `src/hid.c`, `include/tusb_config.h` | Based on TinyUSB examples | MIT |
| `src/sd_hw_config.c` | Based on no-OS-FatFS-SD-SPI-RPi-Pico | Apache 2.0 |

Each vendored directory keeps its own licence file.

## Not code

* `src/mac030/StartupMacII.wav` is a recording of the Macintosh II startup
  sound, which Apple made.  It is not covered by this project's licence.
  Build with `-DMAC030_CHIME=` to leave it out.
* No Apple ROM or system software is in this repository.  You supply the
  Mac IIsi ROM and System 7.5.3 yourself; never commit `rom030.*` or disk
  images.
