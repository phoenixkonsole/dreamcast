# New parts of the PlayStation emulator: what they have to do

A PlayStation emulator for the Dreamcast is complete except for the parts below. They were files of another project under "GPL version 2 only", have been
taken out, and are to be written anew under **GPL v2 or later** without looking at the old ones. This text says what is needed and how the neighbours
call it, not how the old files did it. The design is yours.

## 1. Rules of origin
Do not open, search, disassemble or download any of this: `/home/user/dreamcast` (repository, its git history, its `build`), `/home/user/pcercuei`,
`/home/user/lab` except what `/home/user/cleanlab` links to, `/root/.claude`, the project "Bloom" by Paul Cercueil anywhere on the net.
Do not reproduce from memory code of that project.
Allowed: everything in this folder, KallistiOS (`/opt/kos`, `/opt/kos-ports` if there), public documents of the hardware (psx-spx, PowerVR/SH-4 manuals),
PCSX-ReARMed's own renderers in `engine/bloom/pcsx/plugins/gpu_unai` and gpulib (GPL v2 or later; name them in the file's head where code is taken over).
Header of each new file: purpose, `SPDX-License-Identifier: GPL-2.0-or-later`. Keep `playstation/PROVENANCE.md`: for each new file what you consulted.
No names of AI models in files or commits. Nothing of Sony, no game data, no pictures of games in this folder.

## 2. Layout
`playstation/sys/*.c` is compiled by itself (Makefile); `*.s` needs its name in `SYS`. Common declarations: `playstation.h`. Dreamcast: SH-4 200 MHz, 16 MB RAM,
8 MB video RAM, tile renderer, no render result readable for free. Whole program single-threaded apart from the drive, sound and the background compiler.
gpulib (`engine/bloom/pcsx/plugins/gpulib`) parses GP0/GP1, keeps the 1024x512x16 VRAM in main memory (`gpu.vram`) with everything that is *loaded* into it, and
calls the renderer for drawing.

## 3. Renderer for the PowerVR (the large part), e.g. `sys/gpu_*.c`
Interface `gpulib/gpu.h`: `renderer_init/finish/do_cmd_list/sync_ecmds/update_caches/flush_queues/set_interlace/set_config/notify_screen_change`. gpulib also has
calls for the Dreamcast, see `gpu.c`, marked "Dreamcast":
- `renderer_notify_screen_change(screen)`: the displayed area changes (flip), called before anything of the next picture is drawn; `int picture_skipped` says then
  whether the picture just ended was left out by frame skipping.
- `renderer_copied(sx,sy,dx,dy,w,h)`: VRAM to VRAM copy; `gpu.vram` is done already, but pictures drawn by the PowerVR are not in `gpu.vram`.
- `renderer_left_out(e3,e4)`: a list was skipped; its drawing area holds no new picture, an old or half one must not appear.
- `hw_render_blank()`: a vertical blank without a changed display.
- `main.c` uses: `float screen_fw, screen_fh` (640 / width, 480 / height of the PlayStation picture), `unsigned screen_bpp`, `unsigned frames_drawn` (new pictures
  shown), `unsigned screen_waited` (microseconds waited for the PowerVR; main.c takes and clears it), `struct rearmed_cbs dc_rearmed_cbs`.
- Over each picture shown: `ui_draw(z)` (`ui.c`) inside the translucent list, if anything is to be drawn; see how `ui_picture()` uses it.

Everything of the GPU has to be right (psx-spx, "GPU"): flat/gouraud/textured/raw polygons, quads, rectangles, lines and poly-lines, fill; texture windows, pages, 4/8/15 bit
with CLUT, page and rectangle flips; colour modulation up to 2x (texel*colour/128); semi-transparency modes 0-3, per texel for textures (bit 15), colour 0000
transparent; mask bit set and test as far as sensible; draw offset, drawing area clip; size limits (1023x511); draw order (painter's, no depth) also between
opaque and translucent ones; display of 256/320/368/512/640 x 240/480, interlace, PAL; 24 bit display (films); dithering may be left out.
Also:
- Several pictures a scene, one a program's picture: programs with 20 or 30 pictures a second must not flicker, and nothing half drawn may show.
  At most what the screen can take is rendered. Programs that never flip (draw into the visible area) still have to appear.
- Pictures that are only *loaded* into the display area (CPU/DMA upload, decoded films 15 and 24 bit) appear, also together with drawing on top of them.
- Textures: a cache in video RAM by page, mode and CLUT, that notices uploads, copies, fills, and CLUT changes. Programs upload small parts every
  picture, and animate palettes. Full video memory must degrade, not crash. Page mode 3 is as 2.
- Several drawing areas in VRAM (double buffer, off-screen targets used as texture afterwards, feedback of the last picture).
- Resolution or display change in the middle of a picture: what was submitted before keeps its own scale.
- Wild input: never crash on any list; coordinates outside, zero sizes, truncated lists (return how many words were consumed as `gpu_unai/gpulib_if.cpp` does),
  cycle counts through `gpu_timing.h`.
- Must not stall the emulated CPU: the PowerVR works while the next picture is computed.

**Better than before** is the order. The former renderer had these weaknesses, so judge your design by them:
1. time: heavy 3D scenes spent much in the command list parser; aim at the fewest cycles a polygon (store queues / direct submission, sorted states, prefetch);
2. pictures drawn by the PowerVR never came back into VRAM, so effects that use the program's own picture (blur, mirrors, fades with a copy, screen wipes) were missing;
   use render-to-texture where it can be found cheaply that one is needed;
3. Fighting Force (demo FFORCE) changes 256 -> 320 in the middle of its loading picture: displaced;
4. 640x480 pictures and many small textures were slow;
5. hitches through reloading whole texture pages when a part changed.

## 4. Display callbacks and frame presentation, e.g. `sys/video.c`
`struct rearmed_cbs dc_rearmed_cbs` (`frontend/plugin_lib.h`): `pl_vout_open/close/set_mode/flip`, `mmap/munmap` (gpulib's VRAM), frame skip automatic (`frameskip` -1,
`fskip_advice` is set by `main.c`), `gpu_frame_count`/`gpu_hcnt` point to PCSX's counters, `gpu_state_change` to PCSX's function. A flip with `vram == NULL` is a dark screen.
`void plugin_call_rearmed_cbs(void)` hands it to the GPU plugin. `gpu_neon.allow_interlace` etc. as the renderer needs.

## 5. Glue for PCSX, e.g. `sys/glue.c` (the linker says what is missing)
- `SysPrintf`, `SysMessage`, `SysLoadLibrary/LoadSym/CloseLibrary/LibError`: PCSX loads plugins by name (`plugins.c`); here all are in the program: a table of the
  functions of gpulib and of `sound.c` by the names PCSX asks for. `OpenPlugins(int)`, `ClosePlugins()`, `ResetPlugins()`: open and close CD-ROM,
  sound, GPU, pads in the way `libpcsxcore/plugins.h` and `gpu.c` want it; the SPU interrupt callback.
- `umask`, `chmod` do nothing; `lightrec_code_inv(void*,uint32_t)` makes the instruction cache right for that range (KallistiOS has a function).
- `psxMemReset()` (the Makefile renames PCSX's own) must leave the BIOS alone: no HLE, no slow boot.

**Memory map**, e.g. `sys/map.c`: `lightrec_init_mmap()` / `lightrec_free_mmap()` (`libpcsxcore/lightrec/mem.h`, caller `psxmem.c`). The recompiled code accesses PlayStation memory at
its own physical addresses through the MMU (large static pages; KallistiOS `mmu_page_map_static`): RAM 2 MB at 0, mirrored four times up to 8 MB; parallel port 64 KB at 0x1F000000, filled with 0xFF;
scratchpad and I/O 64 KB at 0x1F800000; BIOS 512 KB at 0x1FC00000, read only. Set `psxRegs.ptrs.psxM/P/H/R`, clear RAM and I/O, set `code_buffer` (CODE_BUFFER_SIZE bytes), then call `wild_init()`.
All of this lies above KallistiOS' heap and stack at the end of main memory: KallistiOS takes the top of its memory from the weak symbols `arch_stack_16m/32m`
(`/opt/kos/kernel/arch/dreamcast/kernel/stack.c`) and has it as `_arch_mem_top`. `main.c`'s `copy_bios()` and `BIOS_WORD` expect the BIOS 0x10000 above `_arch_mem_top`; the sizes of
MMU pages (1 MB, 64 KB) decide the alignment. `engine/bloom/lightrec` shows with `OFFSET`/map structures what it expects.

## 6. Controllers, in `main.c` or `sys/pads.c`
`held()`, `stick()`, `scripted()` are there. Needed: `read_pads()` once a picture (called by `pl_frame_limit`), `pad[i].start` for the menu (see use), `PAD1_readPort/PAD2_readPort/PAD__open/
PAD__close`, `in_keystate`, `in_type`, `pl_gun_byte2`, `plat_trigger_vibrate` as PCSX declares them. Mapping: README "Bedienung". Start together with another button is a button that
the Dreamcast lacks, so Start alone counts when it is let go, for four pictures; scripted `start` (bit 20) and `select` (21) count at once. Up to four controllers (multitap at port 2
if 3 or 4 is there), mouse, `set.analog`, `set.triggers`, `set.rumble`. The Dreamcast's stick is round, the PlayStation's reaches further into the corners. Extra buttons C, Z, D and a second stick are used if there.
The pad starts digital, `set.analog` is its "Analog" button.

## 7. Start, in `main.c`
Order: with STATS the serial line at 1562500 baud with FIFO (measured time must not wait for output), `dbgio` to scif; language from flashrom (`german`); `make_icon()`, `mc_packed = malloc(MC_MAX)`; `Config`
cleared and set (automatic PAL/NTSC, `CYCLE_MULT_DEFAULT`, GPU list walking automatic, plugin names as your table wants); video 640x480 RGB565; PowerVR; `ui_init()`, `drive_init()`, `EmuInit()`,
`LoadPlugins()`; start picture for 2.5 s or until a button (not with KEYS), with the text "Dreamcast Port by Pascal Papara" and "PCSX-ReARMed, Lightrec, OpenBIOS"; `set_load()`; print
"PS memory: %u KB left". Then for ever: unless `restart == 1`: `want_disc()`, unless `restart == 2` and if there are several discs `choose()` and `disc_select()`, PAL mode
(50 Hz) for PAL discs except on VGA; `restart = 0`; open plugins; `CheckCdrom()`; `disc.pal |= Config.PsxType`; `mc_load()`, `clock_reset()`, `fast_boot(1)`, `EmuReset()`; a `say()`
"L+R+Start: menu, change the disc"; `due` = now; run `psxCpu->Execute` until `psxRegs.stop`; `mc_frame(1)`; close plugins. Each start of the emulator must leave nothing of the last one.

## 8. Tests
`. /home/user/cleanlab/env` (goes into this folder; `$L` = the lab, `$B` = build, `$T` = tests). 4 cores: at most `P=4` at once, and only one such batch. Flycast = emulator of the Dreamcast.
- `$L/bin/mkps.sh -x` builds `build/playstation/playstation-x.elf` with STATS=1; log `$L/b-x.log`. Choose new suffixes, clean old build folders.
- Homebrew (424, names in `$L/all`): `P=4 $L/bin/batch.sh -x 21 LIST` -> `$L/out/NAME-x/` (log.txt, NNN.png each 4 s).
- Demos (104 of sold games, `$L/d2`): `P=4 $L/bin/b30.sh "-x" LIST` (32 s each).
- `$L/out/NAME-base` are log and pictures of the old program, the measure to beat. `whole.py "-base -x" LIST [v]` compares speed, `table.py -x LIST` shows each second,
  `see.sh -x LIST OUT.png 6` and `mont.sh` make sheets of pictures. Look at the pictures yourself. Full runs: demos about 15 minutes, homebrew about 55; use small lists (10-20) in between.
- `$T/swap.sh`, `$T/card.sh` and `$T/gte.sh` must pass at the end; give them folders in `$L`.
- `PS n: ... busy ... idle ... clock ... drawn` in the log: speed = of/ms, `clock` 1024 = full, `drawn` new pictures a second. Equal speed with fewer `drawn` or a lower clock is worse.

**Done** when: all build without warnings of your files that matter, no crash in any title, at least as many titles with a right picture as `-base`, mean speed and clock of the demos better than `-base`, and the
points of section 3 are dealt with or named as open with a reason.
