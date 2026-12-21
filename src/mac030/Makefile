# Host builds of the Mac IIpi (tests, prep030, mac030-host).  Run from anywhere:
#   make -C src/mac030 lib      Basilisk II + Musashi as build/libbasilisk.a
#   make -C src/mac030 test     host unit tests
# The firmware build (../../build.sh) uses the same sources through CMake.

B   := build
BII := ../../external/basilisk
MU  := $(BII)/musashi_cpu
M   := $(MU)/Musashi

# -MMD -MP: each build also notes the headers it read (build/*.d), so a
# changed header rebuilds what uses it (a stale libbasilisk.a once made
# prep030 write a broken slot ROM)
CPPFLAGS := -I. -I$(BII)/include -I$(MU) -I$(M) -I$(B) -include config.h -MMD -MP
CFLAGS   := -O2 -g -fwrapv -std=gnu11 -w
CXXFLAGS := -O2 -g -fwrapv -std=gnu++17 -fno-exceptions -fno-rtti -w \
            -include sysdeps.h

BII_SRCS := emul_op rom_patches sony disk cdrom video slot_rom adb xpram timer \
            macos_util rsrc_patches user_strings main prefs prefs_items audio
LIB_OBJS := $(BII_SRCS:%=$(B)/bii_%.o) $(B)/basilisk_glue.o \
            $(B)/m68kcpu.o $(B)/m68kdasm.o $(B)/m68kops.o $(B)/softfloat.o \
            $(B)/musashi_regs.o $(B)/mips_cap.o $(B)/memmap.o $(B)/sane.o $(B)/dott_blit.o $(B)/dott_mix.o $(B)/wc2_blit.o

# The portable board layer shared by prep030, mac030-host and the firmware
# (files_stdio is the host's file layer; the firmware uses pico/files_fatfs.c)
BOARD_CXX := sys_board prefs_board xpram_board strings_board stubs platform timer_board rtc_board video_board audio_board serial_board
BOARD_C   := clock rom030 optable files_stdio adb_keymap scan sound_ring modem wifi_cfg disks msgscreen chime chime_none
BOARD_OBJS := $(BOARD_CXX:%=$(B)/b_%.o) $(BOARD_C:%=$(B)/b_%.o)

all: lib board
lib: $(B)/libbasilisk.a
board: $(BOARD_OBJS)

BOARD_CFLAGS := -O2 -g -fwrapv -std=gnu11 -Wall -Wextra -Wno-unused-parameter
BOARD_CXXFLAGS := -O2 -g -fwrapv -std=gnu++17 -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-parameter -include sysdeps.h

$(B)/b_%.o: %.cpp config.h sysdeps.h | $(B)
	$(CXX) $(CPPFLAGS) $(BOARD_CXXFLAGS) -c -o $@ $<
$(B)/b_%.o: %.c | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<

$(B):
	mkdir -p $(B)

$(B)/m68kmake: $(M)/m68kmake.c | $(B)
	cc -O2 -w -o $@ $<
$(B)/m68kops.c $(B)/m68kops.h: $(M)/m68k_in.c $(B)/m68kmake
	$(B)/m68kmake $(B) $(M)/m68k_in.c

$(B)/bii_%.o: $(BII)/%.cpp config.h sysdeps.h | $(B)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<
$(B)/basilisk_glue.o: $(MU)/basilisk_glue.cpp $(B)/m68kops.h config.h sysdeps.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<
$(B)/m68kcpu.o: $(M)/m68kcpu.c $(B)/m68kops.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
$(B)/m68kdasm.o: $(M)/m68kdasm.c $(B)/m68kops.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
$(B)/m68kops.o: $(B)/m68kops.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
$(B)/softfloat.o: $(M)/softfloat/softfloat.c | $(B)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
$(B)/musashi_regs.o: $(MU)/musashi_regs.c $(B)/m68kops.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<
$(B)/mips_cap.o: $(MU)/mips_cap.c | $(B)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(B)/memmap.o: memmap.c memmap.h | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<
$(B)/sane.o: sane.c sane.h memmap.h | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<

$(B)/dott_mix.o: dott_mix.c dott_mix.h memmap.h | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<
$(B)/dott_blit.o: dott_blit.c dott_blit.h memmap.h | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<
$(B)/wc2_blit.o: wc2_blit.c wc2_blit.h memmap.h | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<

$(B)/libbasilisk.a: $(LIB_OBJS)
	rm -f $@
	ar rcs $@ $^

# The prep step (tools/prep030) and its checker
prep030: $(B)/prep030
rom030_dump: $(B)/rom030_dump
$(B)/prep030: ../../tools/prep030/prep030.cpp $(B)/libbasilisk.a $(BOARD_OBJS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o $@ ../../tools/prep030/prep030.cpp $(BOARD_OBJS) $(B)/libbasilisk.a
$(B)/rom030_dump: ../../tools/prep030/rom030_dump.c rom030.c rom030.h | $(B)
	$(CC) $(TCFLAGS) -o $@ ../../tools/prep030/rom030_dump.c rom030.c

# The board layer as a desktop program
mac030-host: $(B)/mac030-host
$(B)/modem_tcp.o: ../../tools/mac030-host/modem_tcp.c ../../tools/mac030-host/modem_tcp.h modem.h | $(B)
	$(CC) $(CPPFLAGS) $(BOARD_CFLAGS) -c -o $@ $<
$(B)/mac030-host: ../../tools/mac030-host/main.cpp $(B)/modem_tcp.o $(B)/libbasilisk.a $(BOARD_OBJS) scan.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I../../tools/mac030-host -o $@ ../../tools/mac030-host/main.cpp $(B)/modem_tcp.o $(BOARD_OBJS) $(B)/libbasilisk.a

# Host unit tests: each prints "<name>: ok" and exits 0
TESTS := memmap_test clock_test timer_poll_test optable_test atrap_test sane_test cpu_flags_test cpu_ops_test glue_mem_test sys_test sys_short_test cdrom_test xpram_test rom030_test adb_keymap_test kbd_queue_test video_test accessor_test scan_test dott_blit_test dott_masked_test dott_mix_test wc2_blit_test sound_ring_test modem_test serial_test wifi_cfg_test files_fatfs_test disks_test msgscreen_test chime_test
TCFLAGS := -O1 -g -Wall -Wextra -Werror -std=gnu11 -I. -Itests
# Tests that link Basilisk sources build them like the library (warnings off for Basilisk)
TXXFLAGS := $(CPPFLAGS) $(CXXFLAGS) -Itests

OPT_OBJS := $(B)/m68kcpu.o $(B)/m68kops.o $(B)/m68kdasm.o $(B)/softfloat.o $(B)/memmap.o $(B)/sane.o
$(B)/optable_test: tests/optable_test.c optable.c optable.h $(OPT_OBJS)
	$(CC) $(TCFLAGS) $(CPPFLAGS) -Wno-unused-parameter -o $@ tests/optable_test.c optable.c $(OPT_OBJS)
$(B)/atrap_test: tests/atrap_test.c $(OPT_OBJS)
	$(CC) $(TCFLAGS) $(CPPFLAGS) -Wno-unused-parameter -o $@ tests/atrap_test.c $(OPT_OBJS)
$(B)/sane_test: tests/sane_test.c $(OPT_OBJS)
	$(CC) $(TCFLAGS) $(CPPFLAGS) -Wno-unused-parameter -o $@ tests/sane_test.c $(OPT_OBJS)
$(B)/sane_rom_diff: tests/sane_rom_diff.c $(OPT_OBJS)
	$(CC) $(TCFLAGS) $(CPPFLAGS) -Wno-unused-parameter -o $@ tests/sane_rom_diff.c $(OPT_OBJS)
sane-rom-diff: $(B)/sane_rom_diff
	$(B)/sane_rom_diff $(ROM030)
$(B)/cpu_flags_test: tests/cpu_flags_test.c $(OPT_OBJS)
	$(CC) $(TCFLAGS) $(CPPFLAGS) -Wno-unused-parameter -o $@ tests/cpu_flags_test.c $(OPT_OBJS)
$(B)/cpu_ops_test: tests/cpu_ops_test.c $(OPT_OBJS)
	$(CC) $(TCFLAGS) $(CPPFLAGS) -Wno-unused-parameter -o $@ tests/cpu_ops_test.c $(OPT_OBJS)
$(B)/glue_mem_test: tests/glue_mem_test.cpp $(B)/libbasilisk.a $(BOARD_OBJS)
	$(CXX) $(TXXFLAGS) -o $@ tests/glue_mem_test.cpp $(BOARD_OBJS) $(B)/libbasilisk.a

$(B)/sys_test: tests/sys_test.cpp sys_board.cpp files_stdio.c files.h | $(B)
	$(CC) $(TCFLAGS) -c -o $(B)/files_stdio_t.o files_stdio.c
	$(CXX) $(TXXFLAGS) -o $@ tests/sys_test.cpp sys_board.cpp $(B)/files_stdio_t.o
$(B)/sys_short_test: tests/sys_test.cpp sys_board.cpp files.h | $(B)
	$(CXX) $(TXXFLAGS) -DFAKE_FILES -o $@ tests/sys_test.cpp sys_board.cpp
$(B)/cdrom_test: tests/cdrom_test.cpp $(BII)/cdrom.cpp $(B)/memmap.o | $(B)
	$(CXX) $(TXXFLAGS) -o $@ tests/cdrom_test.cpp $(BII)/cdrom.cpp $(B)/memmap.o
$(B)/xpram_test: tests/xpram_test.cpp xpram_board.cpp $(BII)/xpram.cpp files.h | $(B)
	$(CXX) $(TXXFLAGS) -o $@ tests/xpram_test.cpp xpram_board.cpp $(BII)/xpram.cpp
$(B)/rom030_test: tests/rom030_test.c rom030.c rom030.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/rom030_test.c rom030.c

$(B)/msgscreen_test: tests/msgscreen_test.c msgscreen.c msgscreen.h scan.c | $(B)
	$(CC) $(TCFLAGS) -include config.h -o $@ tests/msgscreen_test.c msgscreen.c scan.c
$(B)/chime_test: tests/chime_test.c chime.c chime.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/chime_test.c chime.c
$(B)/disks_test: tests/disks_test.c disks.c disks.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/disks_test.c disks.c
$(B)/adb_keymap_test: tests/adb_keymap_test.c adb_keymap.c adb_keymap.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/adb_keymap_test.c adb_keymap.c
$(B)/kbd_queue_test: tests/kbd_queue_test.c ../kbd.c | $(B)
	$(CC) $(TCFLAGS) -DMAC030=1 -I../../include -o $@ tests/kbd_queue_test.c ../kbd.c
$(B)/video_test: tests/video_test.cpp video_board.cpp $(B)/b_scan.o $(BII)/video.cpp $(B)/memmap.o | $(B)
	$(CXX) $(TXXFLAGS) -o $@ tests/video_test.cpp video_board.cpp $(BII)/video.cpp $(B)/memmap.o $(B)/b_scan.o

$(B)/scan_test: tests/scan_test.c scan.c scan.h | $(B)
	$(CC) $(TCFLAGS) -include config.h -o $@ tests/scan_test.c scan.c

$(B)/accessor_test: tests/accessor_test.c $(MU)/m68kconf.h $(B)/memmap.o
	$(CC) $(TCFLAGS) -include config.h -I$(MU) -o $@ tests/accessor_test.c $(B)/memmap.o

$(B)/dott_blit_test: tests/dott_blit_test.c dott_blit.c dott_blit.h memmap.c memmap.h | $(B)
	$(CC) $(TCFLAGS) -include config.h -o $@ tests/dott_blit_test.c dott_blit.c memmap.c

$(B)/dott_masked_test: tests/dott_masked_test.c dott_blit.c dott_blit.h memmap.c memmap.h | $(B)
	$(CC) $(TCFLAGS) -include config.h -o $@ tests/dott_masked_test.c dott_blit.c memmap.c

$(B)/dott_mix_test: tests/dott_mix_test.c dott_mix.c dott_mix.h memmap.c memmap.h | $(B)
	$(CC) $(TCFLAGS) -include config.h -o $@ tests/dott_mix_test.c dott_mix.c memmap.c

$(B)/wc2_blit_test: tests/wc2_blit_test.c wc2_blit.c wc2_blit.h memmap.c memmap.h | $(B)
	$(CC) $(TCFLAGS) -include config.h -o $@ tests/wc2_blit_test.c wc2_blit.c memmap.c

$(B)/sound_ring_test: tests/sound_ring_test.c sound_ring.c sound_ring.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/sound_ring_test.c sound_ring.c

$(B)/modem_test: tests/modem_test.c modem.c modem.h ../../tools/mac030-host/modem_tcp.c ../../tools/mac030-host/modem_tcp.h | $(B)
	$(CC) $(TCFLAGS) -I../../tools/mac030-host -o $@ tests/modem_test.c modem.c ../../tools/mac030-host/modem_tcp.c

$(B)/serial_test: tests/serial_test.cpp serial_board.cpp serial_board.h $(B)/b_modem.o $(B)/memmap.o | $(B)
	$(CXX) $(TXXFLAGS) -o $@ tests/serial_test.cpp serial_board.cpp $(B)/b_modem.o $(B)/memmap.o

$(B)/wifi_cfg_test: tests/wifi_cfg_test.c wifi_cfg.c wifi_cfg.h modem.c modem.h esp_proto.h files_stdio.c files.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/wifi_cfg_test.c wifi_cfg.c modem.c files_stdio.c

# The board's file layer with the real FatFs and glue.c, on a RAM card
SDFAT := ../../external/no-OS-FatFS-SD-SPI-RPi-Pico/FatFs_SPI
FATFS := $(SDFAT)/ff15/source
$(B)/files_fatfs_test: tests/files_fatfs_test.c pico/files_fatfs.c files.h $(SDFAT)/src/glue.c $(wildcard tests/fatfs_shim/*.h tests/fatfs_shim/*/*.h) | $(B)
	$(CC) -O1 -g -w -std=gnu11 -Itests/fatfs_shim -I. -Itests -I$(FATFS) -o $@ tests/files_fatfs_test.c pico/files_fatfs.c $(SDFAT)/src/glue.c $(FATFS)/ff.c $(FATFS)/ffunicode.c

$(B)/clock_test: tests/clock_test.c clock.c clock.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/clock_test.c clock.c

$(B)/timer_poll_test: tests/timer_poll_test.cpp $(BII)/timer.cpp timer_board.cpp $(B)/memmap.o
	$(CXX) $(TXXFLAGS) -o $@ tests/timer_poll_test.cpp $(BII)/timer.cpp timer_board.cpp $(B)/memmap.o

$(B)/memmap_test: tests/memmap_test.c memmap.c memmap.h | $(B)
	$(CC) $(TCFLAGS) -o $@ tests/memmap_test.c memmap.c

test: $(TESTS:%=$(B)/%)
	@fail=0; for t in $(TESTS); do $(B)/$$t || fail=1; done; exit $$fail

clean:
	rm -rf $(B)

.PHONY: all lib board clean test prep030 rom030_dump mac030-host sane-rom-diff

-include $(wildcard $(B)/*.d)
