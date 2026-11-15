# Basilisk II for the 030 machine

Copied from macemu (Basilisk II, GPLv2), directory
`BasiliskII/src`: [kanjitalk755/macemu](https://github.com/kanjitalk755/macemu)
at commit `f532be3d3d`, plus this project's Musashi CPU glue (`musashi_cpu/`,
written in a local branch and carried here).  Local edits are marked `mac030:`.

Files:

- `emul_op.cpp`
- `rom_patches.cpp`
- `sony.cpp`
- `disk.cpp`
- `video.cpp`
- `slot_rom.cpp`
- `adb.cpp`
- `xpram.cpp`
- `timer.cpp`
- `macos_util.cpp`
- `rsrc_patches.cpp`
- `user_strings.cpp`
- `main.cpp`
- `prefs.cpp`
- `prefs_items.cpp`
- `audio.cpp`
- `musashi_cpu/basilisk_glue.cpp`
- `musashi_cpu/cpu_emulation.h`
- `musashi_cpu/m68kconf.h`
- `musashi_cpu/musashi_regs.c`
- `musashi_cpu/musashi_regs.h`
- `musashi_cpu/mips_cap.c`
- `musashi_cpu/mips_cap.h`
- `include/adb.h`
- `include/audio.h`
- `include/audio_defs.h`
- `include/bincue.h`
- `include/cdrom.h`
- `include/clip.h`
- `include/color_scheme.h`
- `include/debug.h`
- `include/disk.h`
- `include/emul_op.h`
- `include/ether.h`
- `include/ether_defs.h`
- `include/extfs.h`
- `include/extfs_defs.h`
- `include/g_resource.h`
- `include/macos_util.h`
- `include/main.h`
- `include/my_sdl.h`
- `include/pict.h`
- `include/prefs.h`
- `include/prefs_editor.h`
- `include/rom_patches.h`
- `include/rsrc_patches.h`
- `include/scsi.h`
- `include/serial.h`
- `include/serial_defs.h`
- `include/slot_rom.h`
- `include/sony.h`
- `include/sys.h`
- `include/timer.h`
- `include/user_strings.h`
- `include/version.h`
- `include/video.h`
- `include/video_defs.h`
- `include/xpram.h`
- `musashi_cpu/Musashi/m68k.h`
- `musashi_cpu/Musashi/m68k_in.c`
- `musashi_cpu/Musashi/m68kcpu.c`
- `musashi_cpu/Musashi/m68kcpu.h`
- `musashi_cpu/Musashi/m68kdasm.c`
- `musashi_cpu/Musashi/m68kfpu.c`
- `musashi_cpu/Musashi/m68kmake.c`
- `musashi_cpu/Musashi/m68kmmu.h`
- `musashi_cpu/Musashi/readme.txt`
- `musashi_cpu/Musashi/softfloat/README.txt`
- `musashi_cpu/Musashi/softfloat/mamesf.h`
- `musashi_cpu/Musashi/softfloat/milieu.h`
- `musashi_cpu/Musashi/softfloat/softfloat-macros`
- `musashi_cpu/Musashi/softfloat/softfloat-specialize`
- `musashi_cpu/Musashi/softfloat/softfloat.c`
- `musashi_cpu/Musashi/softfloat/softfloat.h`
