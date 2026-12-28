/* Tasks for the signal processor that are known and done natively.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "n64.h"
int hle_off;                                        /* for comparisons: everything runs on rsp.c */
int hle_task(void) {
	const u32 *t = &spmem[0xFC0 / 4]; if (hle_off) return 0;
	if (t[0] == 1 && t[4] && t[6]) {                /* the starter of the operating system lies in the IMEM; the task is in the DMEM */
		if ((sp.pc & 0xFFF) != 0) return 0;
		int k = gfx_kind(t[4] & 0x7FFFFF, t[6] & 0x7FFFFF, t[7]); if (!k) return 0;
		gfx_task(t[12] & 0x7FFFFF, t[4], k);
	} else return 0;
	sp.status |= 0x200 | SPS_HALT | SPS_BROKE; if (sp.status & SPS_INTR) mi_raise(MI_SP);
	return 1;
}
