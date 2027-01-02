# Where the files of `playstation/sys` come from

`map.c`, `glue.c`, `video.c`, `gpudc.h`, `gpu_hw.c`, `gpu_tex.c`, `gpu_draw.c`, and in `main.c` the controllers and `main()`, were written anew from `SPEC.md`,
the public documents and the sources named here. Nobody who wrote them looked at the renderer that was here before, or at other ports of it.
License of these files: GPL v2 or later.

| File | consulted |
|---|---|
| `map.c` | KallistiOS `mmu.c`, `stack.c`, `startup.S`; PCSX-ReARMed `psxmem.c`, `lightrec/mem.h`, `lightrec/plugin.c` |
| `glue.c` | PCSX-ReARMed `plugins.c/h`, `psxcommon.h/c`, `spu.h`, `misc.h`, `cdrom-async.h` |
| `main.c` (pads, start) | PCSX-ReARMed `pad.c`, `psemu_plugin_defs.h`, `r3000a.c`; KallistiOS `controller.h`, `mouse.h`, `purupuru.h`, `flashrom.h` |
| `gpu_hw.c` | KallistiOS `hardware/pvr/*` (registers and the order in which they want to be written), `asic.h`, `video.c` |
| `gpu_tex.c` | psx-spx ("Graphics Processing Unit"); twiddled textures as described in Sega's "Dreamcast/Dev.Box System Architecture" |
| `gpu_draw.c` | psx-spx; PCSX-ReARMed `gpulib/gpu.c`, `gpu_timing.h`, `gpu_unai/gpulib_if.cpp` (what is returned, cycle counts) |
| `video.c` | PCSX-ReARMed `gpulib/gpu.c`, `gpu.h`, `vout_pl.c`, `frontend/plugin_lib.h` |

`../engine/bloom` holds PCSX-ReARMed, Lightrec, Lightning, OpenBIOS and zlib, each with its own license. `gpulib/gpu.c` is changed where "Dreamcast" stands.
In `lightrec` three things are changed: blocks longer than 600 instructions are cut, old blocks go when the memory is short, and a block that waits for
the compiler no longer waits for ever then. In `lightning/lib/jit_sh-cpu.c` two loops are faster. `ui.c` was there and now draws through the new renderer.
While this was written, long outputs of commands were saved by the tool in a folder outside of this project (below `/root/.claude`) by itself; they were not
opened again. Once the names of the files in a temporary folder shared with other work were listed by mistake; none of them was opened.

## Design of the renderer
- **Order.** Each polygon gets a larger 1/z than the one before, and the depth test lets equal and nearer ones pass. So opaque ones (list OP), those with holes
  (punch through, PT) and translucent ones (TR, in the order given, not sorted by the chip) end up as the painter's order of the PlayStation wants it.
- **Scenes** are collected in main memory in chunks of 8 KB. So several pictures can be open, one can be moved or scaled at its end when the program changes the
  display only then, a clear throws away what was before, and pictures the screen has no time for are left out. Interrupts do everything from there: DMA to the tile
  accelerator, palettes, drawing, flip. The processor waits only if the memory for scenes is full.
- **Textures** keep their indices (4 and 8 bits) in the twiddled order of the PowerVR; a changed palette costs only 16 or 256 colours. They are loaded in cells of
  32 x 32 texels when needed, and VRAM has version numbers in pieces of 16 words x 32 lines. A cell that a picture on its way needs is not overwritten, the page
  gets up to three copies, and each knows which of its cells are old. Texture windows are textures of their own that repeat.
- **Translucency** of textures is for each texel (bit 15). The alpha value of the palette decides how much background remains, so one pass does for B/2+F/2, B+F and B+F/4.
  B-F is 1-((1-B)+F): invert, add, invert. Colours above 128, which brighten a texture, are added in a second pass.
- **Areas.** Each picture in VRAM that is drawn into has its own scene. One that begins with a clear or covers everything goes straight to the screen in 640 x 480.
  Otherwise it is drawn into a texture that the next picture begins with. What a program has loaded into an area appears in the order of drawing.
- **Back into VRAM.** A map of 64 x 64 pieces says what only the PowerVR has drawn. If the program reads it, copies it or uses it as a texture, it is brought to `gpu.vram`.
- **Own pictures as textures.** A texture page that lies in a surface is used from there directly, as 16 bit texture, without the way through main memory.
  Two surfaces take turns, so that a picture can be drawn with the one before. Whether the PowerVR's pictures can be read back is tried once at the start.
- **The fast way.** What was found out for a polygon (page, palette, kind of colours, cells loaded) is kept in a table of 256 places. The next polygon with the
  same state goes from the list of the program straight into the chunk, without the general path. Everything that changes VRAM or the state makes the table old.
- **Mask bit.** The alpha of the tile buffer holds it, 0 is "bit 15 set". The PowerVR needs a second pass for textures, so that is done only once a program has
  asked for the test. Not done: the test for polygons with texture, and bit 15 through E6 for textures with holes. Dithering is left out.
- **Writing into video memory** goes through pages of the MMU of its own for the store queues (`map.c`), as switching those of KallistiOS lost data now and then.
- **Films** with 24 bits are shown when the visible half has changed, not each time something is loaded.
- **Clock.** `clock_frame()` in `main.c` was there; it now goes down at once if much is missing, and up again as far as the time left allows.

## Added at the end
- **Display that was only reset** (`gpulib/gpu.c`): after GP1(00) the display is off. Some small programs never switch it on; what they draw is shown after a second.
- **Size of the display changed without a new picture** (`video.c`): the picture that is there is shown again in the new size. Old screens grow when the program draws more into them than they hold.
- **Skipped pictures**: the mark of a picture that was left out ends when the next one begins. Before, it took the next one with it.
- **Clock**: time spent waiting for the PowerVR is no reason to lower it, when the processor rests for more than half of the time.
- `tests/gte.sh` only built its test; it runs it now, too. `gte.c` and the GTE itself are unchanged.
