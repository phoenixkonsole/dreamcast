/* Tasks for the signal processor that are known and done natively.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include "n64.h"
int hle_off;                                        /* for comparisons: everything runs on rsp.c */
int rsp_music(u32 list, int parts, u32 text, u32 data);
int alist_kind(u32 data); void alist_task(u32 list, u32 size, u32 data);
#ifdef __sh__
void alistf_task(u32 list, u32 size, u32 data);
#define alist_task alistf_task
#endif
void (*hle_check)(u32 list, u32 size, u32 data);    /* for tests: does it and compares, after that rsp.c does it */
int hle_task(void) {
	const u32 *t = &spmem[0xFC0 / 4]; if (hle_off) return 0;
	static int waits; if (waits && !gfx_held()) waits = 0;
	if (waits || (t[0] == 1 && t[1] & 1 && gfx_held())) {       /* the list was not finished, or something else had to be done in between */
		waits = 0;
		if (sp.status & 0x80) { sp.status |= 0x100 | SPS_HALT | SPS_BROKE; if (sp.status & SPS_INTR) mi_raise(MI_SP); return 1; }
		if (!gfx_goes_on()) { waits = 1; ev_in(EV_SP, 6000); return 1; }
	} else if (t[0] == 1 && t[4] && t[6]) {                /* the starter of the operating system lies in the IMEM; the task is in the DMEM */
		if ((sp.pc & 0xFFF) != 0) return 0;
		int k = gfx_kind(t[4] & 0x7FFFFF, t[6] & 0x7FFFFF, t[7]); if (!k) return 0;
		/* Not at once: a real one is busy for a while. There are programs that start it and only then note that it is busy, and
		 * wait for ever when it is ready before that. With the brake (main.c) the processor needs longer to get there, so the
		 * first one of each picture takes longer, too; not all of them, for some programs have many small ones */
		static int ripe; static u64 last;
		if (!ripe) { u64 t = now(); int first = pace && t - last > 1500000; if (first) last = t; ripe = 1; stats.tasks--; ev_in(EV_SP, first ? 28000 * (pace + 4) : 20000); return 1; } ripe = 0;
		if (!gfx_task(t[12] & 0x7FFFFF, t[4], k)) { waits = 1; ev_in(EV_SP, 6000); return 1; }
	} else if (t[0] == 2 && t[6] && !(sp.pc & 0xFFF) && alist_kind(t[6] & 0x7FFFFF)) {
		if (hle_check) hle_check(t[12], t[13], t[6] & 0x7FFFFF); else alist_task(t[12], t[13], t[6] & 0x7FFFFF);
		if (hle_check) return 1;
	} else if (t[0] == 2 && t[4] && t[6] && !(sp.pc & 0xFFF) && (s32)t[13] > 0 && rsp_music(t[12] & 0x7FFFFF, (int)t[13], t[4] & 0x7FFFFF, t[6] & 0x7FFFFF)) {
	} else return 0;
	sp.status |= 0x200 | SPS_HALT | SPS_BROKE; if (sp.status & SPS_INTR) mi_raise(MI_SP);
	return 1;
}
