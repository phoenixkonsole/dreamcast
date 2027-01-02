/* The memory of the PlayStation at its own addresses, through the MMU of the SH-4.
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#include <kos.h>
#include <dc/mmu.h>
#include <string.h>
#include <libpcsxcore/psxcommon.h>
#include <libpcsxcore/psxmem.h>
#include <libpcsxcore/r3000a.h>
#include <libpcsxcore/lightrec/mem.h>
#include "playstation.h"
#include "gpudc.h"

/* KallistiOS has the memory up to TOP; above it, in this order:
 *   TOP           64 KB  scratchpad and I/O
 *   + 0x10000    512 KB  BIOS (main.c puts it there before anything else runs)
 *   RAM            2 MB  RAM of the PlayStation, in pages of 1 MB
 *   CODE           3 MB  what the recompiler writes, used through P1 like the program itself
 * A Dreamcast with 32 MB has the same above its 32 MB. */
#define CODE(end) ((end) - CODE_BUFFER_SIZE)
#define RAM(end)  (CODE(end) - 0x200000)
#define TOP(end)  (RAM(end) - 0x90000)
uintptr_t arch_stack_16m = TOP(0x8d000000), arch_stack_32m = TOP(0x8e000000);
_Static_assert(!(RAM(0x8d000000) & 0xFFFFF) && !(TOP(0x8d000000) & 0xFFFF), "the pages of the MMU need this");

static uint8_t port[4096] __attribute__((aligned(4096)));       /* the parallel port: nothing there, 0xFF everywhere. One page serves for all 64 KB */

int vram_window;                                 /* the 8 MB of video memory are behind the store queues */
static int map(uint32_t at, uint32_t to, uint32_t size, page_size_t page, uint32_t step, page_prot_t may) {
	for (uint32_t i = 0; i < size; i += step) if (mmu_page_map_static(at + i, (to + i) & 0x1FFFFFFF, page, may, at < 0x80000000)) return -1;
	return 0;
}
int lightrec_init_mmap(void) {
	const uint32_t top = _arch_mem_top, ram = top + 0x90000; int bad = 0;
	memset(port, 0xFF, sizeof port); dcache_purge_range((uintptr_t)port, sizeof port);
	memset((void *)ram, 0, 0x200000); memset((void *)top, 0, 0x10000);
	mmu_init_basic();
	for (int i = 0; i < 4; i++) bad |= map(i * 0x200000, ram, 0x200000, PAGE_SIZE_1M, 0x100000, MMU_ALL_RDWR);
	for (int i = 0; i < 16; i++) bad |= map(0x1F000000 + i * 4096, (uint32_t)port, 4096, PAGE_SIZE_4K, 4096, MMU_ALL_RDONLY);
	bad |= map(0x1F800000, top, 0x10000, PAGE_SIZE_64K, 0x10000, MMU_ALL_RDWR);
	bad |= map(0x1FC00000, top + 0x10000, 0x80000, PAGE_SIZE_64K, 0x10000, MMU_ALL_RDONLY);
	if (bad) return -1;
	/* textures go there all the time. KallistiOS turns one pair of pages to and fro for each piece, this is quicker */
	vram_window = !map(VRAM_WINDOW, PVR_TA_TEX_MEM, 0x800000, PAGE_SIZE_1M, 0x100000, MMU_KERNEL_RDWR);
	psxRegs.ptrs.psxM = (void *)0; psxRegs.ptrs.psxP = (void *)0x1F000000; psxRegs.ptrs.psxH = (void *)0x1F800000; psxRegs.ptrs.psxR = (void *)0x1FC00000;
	code_buffer = (void *)(ram + 0x200000);
	wild_init();
	return 0;
}
void lightrec_free_mmap(void) { vram_window = 0; mmu_shutdown_basic(); }

/* In place of PCSX's own, which looks for a BIOS in files: here it is in its place already. A program finds empty memory each time. */
void psxMemReset(void) {
	memset((void *)(_arch_mem_top + 0x90000), 0, 0x200000);         /* by the other address, 0 would be a null pointer for the compiler */
	Config.HLE = 0;
}
