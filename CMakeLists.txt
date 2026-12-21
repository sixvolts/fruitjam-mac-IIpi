# CMakeLists
#
# MIT License
#
# Copyright (c) 2021, 2024 Matt Evans
# Copyright (c) 2026 sixvolts
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.
#
#
cmake_minimum_required(VERSION 3.13)

# The Mac IIpi firmware for the Adafruit Fruit Jam.  ./build.sh sets the
# board options; settings below can be overridden with -D on its command line.

set(PICO_TINYUSB_PATH ${CMAKE_CURRENT_SOURCE_DIR}/lib/tinyusb)
set(PIOUSB_PATH ${CMAKE_CURRENT_SOURCE_DIR}/lib/Pico-PIO-USB)	# carries two local fixes (THIRD-PARTY.md)

# Debug UART (default: UART0 on GPIO 44/45)
set(UART 0 CACHE STRING "Debug UART")
set(UART_TX 44 CACHE STRING "Debug UART TX pin")
set(UART_RX 45 CACHE STRING "Debug UART RX pin")

# SD card on SPI.  25MHz asks for 22MHz from the 132MHz peripheral clock.
set(SD_TX 35 CACHE STRING "SD SPI TX pin")
set(SD_RX 36 CACHE STRING "SD SPI RX pin")
set(SD_SCK 34 CACHE STRING "SD SPI SCK pin")
set(SD_CS 39 CACHE STRING "SD SPI CS pin")
set(SD_MHZ 25 CACHE STRING "SD SPI speed in MHz")

# HDMI (HSTX) pins
set(HSTX_CKP 13 CACHE STRING "HSTX CK+ pin")
set(HSTX_D0P 15 CACHE STRING "HSTX D0+ pin")
set(HSTX_D1P 17 CACHE STRING "HSTX D1+ pin")
set(HSTX_D2P 19 CACHE STRING "HSTX D2+ pin")

set(PSRAM_CS 47 CACHE STRING "PSRAM chip select pin")

# Pins for PIO-based USB host
set(PIN_USB_HOST_DP 1 CACHE STRING "USB D+ pin")
set(PIN_USB_HOST_DM 2 CACHE STRING "USB D- pin")

option(USE_AUDIO "Sound through the I2S DAC" ON)

set(MAC030_CHIME "${CMAKE_CURRENT_SOURCE_DIR}/src/mac030/StartupMacII.wav" CACHE FILEPATH "The .wav startup chime built into the firmware (empty: no chime)")
set(MAC030_RAM_MB 8 CACHE STRING "Mac RAM in MB (the ROM must be prepped for the same size)")

# Development options
option(PERF_STATS "Print guest MIPS on the UART once a second" OFF)
option(MAC030_COUNT_INSNS "With PERF_STATS, count instructions exactly (costs ~8%)" OFF)
option(REMOTE_BOOTSEL "Reboot into BOOTSEL when !BOOTSEL! arrives on the debug UART" OFF)
option(PROFILE "Sample core 1 PCs after boot and dump them on the UART (tools/profile.py)" OFF)

# QMI and core voltage overrides for overclocking experiments.  Empty keeps
# the defaults in src/clocking.c.
set(PSRAM_CLKDIV "" CACHE STRING "PSRAM QMI clock divider (default: 2 -> 144MHz at 288MHz, 132MHz at 264MHz; use 3 for 96MHz)")
set(PSRAM_RXDELAY "" CACHE STRING "PSRAM QMI RX delay in half system clocks (default: at least 6.67ns)")
set(FLASH_CLKDIV "" CACHE STRING "Flash QMI clock divider after clock setup (default: 3 at 288MHz, 2 at 264MHz)")
set(FLASH_RXDELAY "" CACHE STRING "Flash QMI RX delay after clock setup (default: 3 at 288MHz, 2 at 264MHz)")
set(VREG_VOLTAGE "" CACHE STRING "Core voltage, e.g. 1_25 for 1.25V (default: 1.25V at 288MHz, 1.20V at 264MHz)")
option(MAC030_288MHZ "Run clk_sys at 288 MHz (576 MHz pll_usb) instead of 264 MHz" ON)

if (PERF_STATS)
  set(FIRMWARE "mac-iipi-perf")
else()
  set(FIRMWARE "mac-iipi")
endif()

# initialize the SDK based on PICO_SDK_PATH; this must happen before project()
include(pico_sdk_import.cmake)
project(${FIRMWARE})
pico_sdk_init()

# For TUSB host stuff:
set(FAMILY rp2040)
set(BOARD raspberry_pi_pico)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ggdb -g3 -O3 -DPICO")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ggdb -g3 -O3 -DPICO")

# Each core's stack gets a whole 4KB scratch bank (nothing else uses them);
# core 1 runs the emulator, whose deepest calls need more than the SDK's 2KB
add_compile_definitions(PICO_STACK_SIZE=0x1000 PICO_CORE1_STACK_SIZE=0x1000)

add_compile_definitions(
  MAC030=1 MAC030_RAM_MB=${MAC030_RAM_MB}
  USE_SD=1 SD_TX=${SD_TX} SD_RX=${SD_RX} SD_SCK=${SD_SCK} SD_CS=${SD_CS} SD_MHZ=${SD_MHZ}
  HSTX_CKP=${HSTX_CKP} HSTX_D0P=${HSTX_D0P} HSTX_D1P=${HSTX_D1P} HSTX_D2P=${HSTX_D2P}
  USE_PSRAM=1 PIN_PSRAM_CS=${PSRAM_CS}
  PIN_USB_HOST_DP=${PIN_USB_HOST_DP} PIN_USB_HOST_DM=${PIN_USB_HOST_DM}
  PICO_DEFAULT_UART=${UART} PICO_DEFAULT_UART_TX_PIN=${UART_TX} PICO_DEFAULT_UART_RX_PIN=${UART_RX})

if (PERF_STATS)
  add_compile_definitions(PERF_STATS=1)
endif()
foreach(KNOB PSRAM_CLKDIV PSRAM_RXDELAY FLASH_CLKDIV FLASH_RXDELAY)
  if (NOT "${${KNOB}}" STREQUAL "")
    add_compile_definitions(${KNOB}=${${KNOB}})
  endif()
endforeach()
if (NOT "${VREG_VOLTAGE}" STREQUAL "")
  add_compile_definitions(VREG_VOLTAGE_OVERRIDE=VREG_VOLTAGE_${VREG_VOLTAGE})
endif()
if (MAC030_288MHZ)
  add_compile_definitions(MAC030_288MHZ=1)
endif()
if (REMOTE_BOOTSEL)
  add_compile_definitions(REMOTE_BOOTSEL=1)
  set(EXTRA_REMOTE_BOOTSEL_SRC src/remote_bootsel.c)
  set(EXTRA_REMOTE_BOOTSEL_LIB pico_bootrom)
endif()
if (PROFILE)
  add_compile_definitions(PROFILE=1)
  set(EXTRA_PROFILE_SRC src/profile.c)
  set(EXTRA_PROFILE_LIB hardware_exception)
endif()

# SD card
set(FF_DISABLE_RTC ${PICO_RP2350})  # RP2350 doesn't have RTC, so disable it
add_subdirectory(external/no-OS-FatFS-SD-SPI-RPi-Pico/FatFs_SPI build)

# Sound
if (USE_AUDIO)
  add_subdirectory(external/pico-extras/src/rp2_common/pico_audio_i2s)
  add_subdirectory(external/pico-extras/src/common/pico_audio)
  add_subdirectory(external/pico-extras/src/common/pico_util_buffer)
  # DMA_IRQ_0: DMA_IRQ_1 goes to the SD card (set_spi_dma_irq_channel)
  add_compile_definitions(ENABLE_AUDIO=1 PICO_AUDIO_I2S_PIO=1 PICO_AUDIO_I2S_DMA_IRQ=0 PICO_AUDIO_I2S_DATA_PIN=24 PICO_AUDIO_I2S_CLOCK_PIN_BASE=26 PICO_AUDIO_I2S_MONO_INPUT=1)
  set(EXTRA_AUDIO_SRC src/mac030/pico/sound030.c src/fruitjam_dac.c)
  set(EXTRA_AUDIO_LIB pico_util_buffer pico_audio pico_audio_i2s hardware_i2c)
endif()

# The Mac: Basilisk II, its Musashi and the board layer's C++ as one
# library, built with Basilisk's headers only.  The firmware adds the Pico glue.
set(MAC030_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/mac030)
set(BII_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/basilisk)
set(MU_DIR ${BII_DIR}/musashi_cpu)
set(MAC030_GEN ${CMAKE_CURRENT_BINARY_DIR}/mac030gen)

# Musashi's opcode handlers are generated on the build machine; the ones
# the profile found hot (tools/fn_hot_mac030.txt) are marked to run from SRAM
set(MAC030_HOT_LIST ${CMAKE_CURRENT_SOURCE_DIR}/tools/fn_hot_mac030.txt)
add_custom_command(OUTPUT ${MAC030_GEN}/m68kops.c ${MAC030_GEN}/m68kops.h
  COMMAND mkdir -p ${MAC030_GEN}
  COMMAND cc -O2 -w -o ${MAC030_GEN}/m68kmake ${MU_DIR}/Musashi/m68kmake.c
  COMMAND ${MAC030_GEN}/m68kmake ${MAC030_GEN} ${MU_DIR}/Musashi/m68k_in.c
  COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/decorate_ops.py ${MAC030_GEN}/m68kops.c ${MAC030_HOT_LIST}
  DEPENDS ${MU_DIR}/Musashi/m68k_in.c ${MU_DIR}/Musashi/m68kmake.c ${MAC030_HOT_LIST} ${CMAKE_CURRENT_SOURCE_DIR}/tools/decorate_ops.py
  VERBATIM
  )
# ...and the Musashi helpers it found hot
set_source_files_properties(${MU_DIR}/Musashi/m68kcpu.c ${MAC030_GEN}/m68kops.c
  PROPERTIES COMPILE_OPTIONS "-include;${MAC030_DIR}/pico/sram_hot.h")
# The handlers keep the CPU state in registers (Musashi/m68kcpu.h, m68kexec.c)
set_source_files_properties(${MAC030_GEN}/m68kops.c PROPERTIES COMPILE_DEFINITIONS MAC030_GREG_FILE=1)
if (NOT MAC030_COUNT_INSNS)
  # Rewrite SRAM leaf handlers' exits into inline threaded dispatch (or b.w mac030_dispatch_next)
  set_property(SOURCE ${MU_DIR}/m68kexec.c APPEND PROPERTY COMPILE_DEFINITIONS MAC030_TAIL_DISPATCH=1)
  set_property(SOURCE ${MAC030_GEN}/m68kops.c APPEND PROPERTY COMPILE_OPTIONS
    "-wrapper" "${CMAKE_CURRENT_SOURCE_DIR}/tools/tail_dispatch_wrap.py")
  set_property(SOURCE ${MAC030_GEN}/m68kops.c APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/tail_dispatch.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/tail_dispatch_wrap.py")
endif()

set(BII_NAMES emul_op rom_patches sony disk cdrom video slot_rom adb xpram timer
    macos_util rsrc_patches user_strings main prefs prefs_items audio)
list(TRANSFORM BII_NAMES PREPEND ${BII_DIR}/ OUTPUT_VARIABLE BII_CPP)
list(TRANSFORM BII_CPP APPEND .cpp)
# The startup chime: the .wav converted at build time, or none if empty
if (MAC030_CHIME)
  set(MAC030_CHIME_SRC ${MAC030_GEN}/chime_pcm.c)
  add_custom_command(OUTPUT ${MAC030_CHIME_SRC}
    COMMAND mkdir -p ${MAC030_GEN}
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/wav2chime.py ${MAC030_CHIME} ${MAC030_CHIME_SRC}
    DEPENDS ${MAC030_CHIME} ${CMAKE_CURRENT_SOURCE_DIR}/tools/wav2chime.py
    VERBATIM)
  message(STATUS "Mac IIpi: startup chime from ${MAC030_CHIME}")
else()
  set(MAC030_CHIME_SRC ${MAC030_DIR}/chime_none.c)
endif()
add_library(mac030_core STATIC
  ${BII_CPP}
  ${MU_DIR}/basilisk_glue.cpp ${MU_DIR}/musashi_regs.c ${MU_DIR}/mips_cap.c
  ${MU_DIR}/Musashi/m68kcpu.c ${MAC030_DIR}/pico/dasm_stub.c ${MU_DIR}/Musashi/softfloat/softfloat.c
  ${MAC030_GEN}/m68kops.c ${MU_DIR}/m68kexec.c
  ${MAC030_DIR}/sys_board.cpp ${MAC030_DIR}/prefs_board.cpp ${MAC030_DIR}/xpram_board.cpp
  ${MAC030_DIR}/strings_board.cpp ${MAC030_DIR}/stubs.cpp ${MAC030_DIR}/platform.cpp
  ${MAC030_DIR}/timer_board.cpp ${MAC030_DIR}/rtc_board.cpp ${MAC030_DIR}/video_board.cpp ${MAC030_DIR}/input.cpp
  ${MAC030_DIR}/audio_board.cpp ${MAC030_DIR}/sound_ring.c
  ${MAC030_DIR}/serial_board.cpp ${MAC030_DIR}/modem.c ${MAC030_DIR}/wifi_cfg.c
  ${MAC030_DIR}/clock.c ${MAC030_DIR}/disks.c ${MAC030_DIR}/msgscreen.c ${MAC030_DIR}/chime.c ${MAC030_CHIME_SRC} ${MAC030_DIR}/rom030.c ${MAC030_DIR}/optable.c
  ${MAC030_DIR}/adb_keymap.c ${MAC030_DIR}/memmap.c ${MAC030_DIR}/sane.c ${MAC030_DIR}/scan.c ${MAC030_DIR}/dott_blit.c ${MAC030_DIR}/dott_mix.c ${MAC030_DIR}/wc2_blit.c
  ${MAC030_DIR}/pico/boot030.cpp
  )
target_include_directories(mac030_core PRIVATE
  ${MAC030_DIR} ${BII_DIR}/include ${MU_DIR} ${MU_DIR}/Musashi ${MAC030_GEN})
target_compile_definitions(mac030_core PRIVATE PICO_ON_DEVICE=1)
if (MAC030_COUNT_INSNS)
  target_compile_definitions(mac030_core PRIVATE MAC030_COUNT_INSNS=1)
endif()
# Keep -w scoped to upstream Basilisk II / Musashi; enable warnings on src/mac030/*
set_property(SOURCE
  ${BII_CPP}
  ${MU_DIR}/basilisk_glue.cpp ${MU_DIR}/musashi_regs.c ${MU_DIR}/mips_cap.c
  ${MU_DIR}/Musashi/m68kcpu.c ${MU_DIR}/Musashi/softfloat/softfloat.c
  ${MAC030_GEN}/m68kops.c ${MU_DIR}/m68kexec.c
  APPEND PROPERTY COMPILE_OPTIONS "-w")
target_compile_options(mac030_core PRIVATE -Wall -Wextra -Wno-unused-parameter -fwrapv
  "SHELL:-include \"${MAC030_DIR}/config.h\""
  "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${MAC030_DIR}/sysdeps.h\">"
  "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti;-std=gnu++17>")

if (TARGET tinyusb_device)
  add_executable(${FIRMWARE}
    src/mac030/pico/main030.c src/mac030/pico/files_fatfs.c src/mac030/pico/video030.c
    src/mac030/pico/usb_sram.c src/mac030/pico/esp_spi.c
    src/gtf.c
    src/kbd.c
    src/hid.c
    src/clocking.c
    src/psram.c
    src/sd_hw_config.c
    ${EXTRA_AUDIO_SRC}
    ${EXTRA_REMOTE_BOOTSEL_SRC}
    ${EXTRA_PROFILE_SRC}

    ${PICO_TINYUSB_PATH}/src/portable/raspberrypi/pio_usb/hcd_pio_usb.c
    ${PIOUSB_PATH}/src/pio_usb.c
    ${PIOUSB_PATH}/src/pio_usb_host.c
    ${PIOUSB_PATH}/src/usb_crc.c
    )

  # files_fatfs.c gives SD reads an SRAM fill buffer; usb_sram.c puts
  # TinyUSB's PRIMASK=1 FIFO ops in SRAM and bounds-checks HID descriptor parsing
  target_link_options(${FIRMWARE} PRIVATE
    -Wl,--wrap=spi_transfer
    -Wl,--wrap=tu_fifo_read
    -Wl,--wrap=tu_fifo_write
    -Wl,--wrap=tuh_hid_parse_report_descriptor)

  target_link_libraries(${FIRMWARE}
    pico_stdlib
    pico_multicore
    tinyusb_host
    tinyusb_board
    hardware_dma
    hardware_pio
    hardware_sync
    FatFs_SPI
    ${EXTRA_AUDIO_LIB}
    ${EXTRA_REMOTE_BOOTSEL_LIB}
    ${EXTRA_PROFILE_LIB}
    mac030_core
    )

  target_include_directories(${FIRMWARE} PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${PICO_TINYUSB_PATH}/hw
    ${PICO_TINYUSB_PATH}/src
    ${MAC030_DIR} ${MAC030_DIR}/pico ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${PIOUSB_PATH}/src
    ${CMAKE_CURRENT_LIST_DIR}
    )

  pico_enable_stdio_uart(${FIRMWARE} 1)
  pico_add_extra_outputs(${FIRMWARE})	# the .uf2

  # The firmware must end before the patched ROM's header at 0x1017F000
  add_custom_command(TARGET ${FIRMWARE} POST_BUILD
    COMMAND sh ${CMAKE_CURRENT_LIST_DIR}/tools/check-flash-size.sh ${FIRMWARE}.bin 1568768
    VERBATIM)

else()
  message(FATAL_ERROR "lib/tinyusb is empty: run  git submodule update --init  (or clone with --recursive)")
endif()
