/* gte.c: does the GTE of the Dreamcast compute the same as PCSX-ReARMed's C code, and how long does it take?
 * One difference is known and left: a translation close to 2^31 can overflow the 44 bits, sh4_persp() does not set the flag then.
 * ref_* is that code, compiled without gte_sh4.h (see gte.sh) */
#include <kos.h>
#include <stdlib.h>
#include "psxcommon.h"
#include "r3000a.h"
#include "gte.h"
psxRegisters psxRegs, ref_psxRegs;
gte_handler *ref_gteGetHandler(u32 code), *ref_gteGetHandler_nf(u32 code);
void lprintf(const char *f, ...) {} void ref_lprintf(const char *f, ...) {}
static u32 seed = 1;
static u32 rnd(void) { seed = seed * 1103515245 + 12345; return (seed >> 8) ^ (seed << 13); }
static const u32 ops[] = { 0x180001, 0x280030, 0x080001, 0x480012, 0x486012, 0x48E012, 0x498012, 0x4A6412, 0x0486012 & ~0x80000, 0x49E012, 0xE80413, 0xF80416, 0x108041B, 0x118043F, 0x0F80416 & ~0x80000, 0xC8041E, 0xD80420,
	0x138041C, 0x1280414, 0x780010, 0x980011, 0xF8002A, 0x680029, 0x1400006, 0x158002D, 0x168002E, 0x170000C, 0x178000C, 0xA00428, 0xA80428, 0x198003D, 0x1A8003E, 0x190003D, 0x1A0003E };
int main(void) {
	int bad = 0;
	for (unsigned o = 0; o < sizeof ops / 4; o++) for (int nf = 0; nf < 2; nf++) {
		gte_handler *h = nf ? gteGetHandler_nf(ops[o]) : gteGetHandler(ops[o]), *r = nf ? ref_gteGetHandler_nf(ops[o]) : ref_gteGetHandler(ops[o]);
		static psxCP2Regs in[64], a, b; uint64_t th = 0, tr = 0; int wrong = 0, at = 0;
		for (int round = 0; round < 60; round++) {
			/* from small and tidy, as in games, to anything at all */
			const int kind = round % 3;
			for (int k = 0; k < 64; k++) {
				u32 *p = (u32 *)&in[k];
				for (unsigned i = 0; i < sizeof in[k] / 4; i++) p[i] = kind == 2 ? rnd() : (u32)((s32)rnd() >> 20 & 0xffff) | (u32)((s32)rnd() >> 19) << 16;
				for (int i = 0; i < 3; i++) if (kind != 2) { p[32 + 5 + i] = (s32)rnd() >> 17; p[32 + 13 + i] = rnd() & 0xFFFF; p[32 + 21 + i] = rnd() & 0xFFFF; }
				if (kind == 0) { for (int i = 0; i < 6; i++) p[i] = (u32)((s32)rnd() >> 23 & 0xffff) | (u32)((s32)rnd() >> 23) << 16; p[32 + 5] = (s32)rnd() >> 22; p[32 + 6] = (s32)rnd() >> 22; p[32 + 7] = 2000 + (rnd() & 8191); p[32 + 24] = 160 << 16; p[32 + 25] = 120 << 16; p[32 + 26] = 320 + (rnd() & 511); }
			}
			for (int k = 0; k < 64; k++) {
				a = b = in[k]; h(&a, ops[o]); r(&b, ops[o]);
				if (memcmp(&a, &b, sizeof a)) { if (!wrong++) { at = round; for (unsigned i = 0; i < sizeof a / 4; i++) if (((u32 *)&a)[i] != ((u32 *)&b)[i]) printf("  %08lx reg %u: %08lx for %08lx\n", (unsigned long)ops[o], i, (unsigned long)((u32 *)&a)[i], (unsigned long)((u32 *)&b)[i]); } }
			}
			if (kind) continue;
			uint64_t t = timer_ns_gettime64(); for (int k = 0; k < 64; k++) h(&in[k], ops[o]);
			uint64_t u = timer_ns_gettime64(); for (int k = 0; k < 64; k++) r(&in[k], ops[o]);
			th += u - t; tr += timer_ns_gettime64() - u;
		}
		bad += !!wrong;
		printf("GTE %08lx%s: %4d ns for %4d, %d of 3840 differ%s\n", (unsigned long)ops[o], nf ? " nf" : "   ", (int)(th / 1280), (int)(tr / 1280), wrong, wrong ? (at % 3 == 2 ? " (wild values)" : " (!)") : "");
	}
	printf("GTE done, %d bad\nPS 1:\n", bad);
	for (;;) thd_sleep(1000);
}
