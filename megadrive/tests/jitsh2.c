/* Random programs through the interpreter of the SH-2 and through the recompiler, with qemu-sh4: make -C megadrive/tests sh2-test
 * (c) 2026 Pascal Papara, GPL v2 or later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <setjmp.h>
#include "sh2.h"
#include "sh2jit.h"
static u32 seed; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
static u32 in(u32 n) { return (rnd() >> 7) % n; }
static u32 sum;
u16 mars_comm[8];
u32 mars_sh_read(Sh2 *s, u32 a, int size) { if (a >= 0x4020 && a < 0x4030) return size == 1 ? ((u8 *)mars_comm)[(a & 15) ^ 1] : size == 2 ? mars_comm[a >> 1 & 7] : (u32)mars_comm[a >> 1 & 7] << 16 | mars_comm[(a >> 1 & 7) + 1]; u32 v = (a * 0x9E3779B1u) ^ 0x1234567; return size == 1 ? v >> 24 : size == 2 ? v >> 16 : v; }
static u16 frame[0x10000] __attribute__((aligned(4096)));
void mars_sh_write(Sh2 *s, u32 a, u32 v, int size) {
	if (a >= 0x4020 && a < 0x4030) { if (size == 1) ((u8 *)mars_comm)[(a & 15) ^ 1] = v; else if (size == 2) mars_comm[a >> 1 & 7] = v; else mars_comm[a >> 1 & 7] = v >> 16, mars_comm[(a >> 1 & 7) + 1] = v; return; }
	if (a >= 0x04020000 && a < 0x04040000) { for (int i = 0; i < size; i++) { u32 b = v >> (size - 1 - i) * 8 & 255; if (b) ((u8 *)frame)[((a & 0x1FFFF) + i) ^ 1] = b; } return; }
 sum = (sum ^ (a * 0x01000193 ^ v * 31 ^ size)) * 0x9E3779B1u; }
int mars_dreq(Sh2 *s, int c) { return 0; }
static u32 CODE = 0x06001000;                    /* now and then in the cache */
#define DATA 0x06010000                          /* another page without programs */
#define NEAR 0x06004000                          /* the page of the program */
static u16 prog[3000]; static int len;
static void w(u32 v) { prog[len++] = v; }
/* r8, r9, r10, r14, r3: aligned addresses; r11: of bytes; r13 counts loops; the others are numbers */
static const u8 ptr[] = { 8, 9, 10, 14, 3 }, num[] = { 0, 1, 2, 4, 5, 6, 7, 12 };
static int P(void) { return ptr[in(5)]; } static int N(void) { return num[in(8)]; }
static int any(void) { return in(5) ? N() : P(); }
static void alu(void) {
	static const u16 two[] = { 0x6003, 0x6007, 0x6008, 0x6009, 0x600A, 0x600B, 0x600C, 0x600D, 0x600E, 0x600F, 0x2007, 0x2008, 0x2009, 0x200A, 0x200B, 0x200C, 0x200D, 0x200E, 0x200F, 0x3000, 0x3002, 0x3003, 0x3006, 0x3007, 0x3005, 0x300D, 0x3008, 0x300A, 0x300B, 0x300C, 0x300E, 0x300F, 0x0007 };
	static const u16 single[] = { 0x4000, 0x4001, 0x4004, 0x4005, 0x4010, 0x4020, 0x4021, 0x4011, 0x4015, 0x4024, 0x4025, 0x4008, 0x4018, 0x4028, 0x4009, 0x4019, 0x4029, 0x0029, 0x000A, 0x001A, 0x400A, 0x401A, 0x0002, 0x0012, 0x401E };
	switch (in(6)) {
	case 0: case 1: { u16 o = two[in(33)]; if (o == 0x2007) o = 0x2008; w(o | N() << 8 | any() << 4); break; }
	case 2: { u16 o = single[in(22)]; w(o | N() << 8); break; }
	case 3: w(0x7000 | N() << 8 | in(256)); break;
	case 4: if (in(3)) w(0xE000 | N() << 8 | in(256)); else w((u16[]){ 0x8800, 0xC800, 0xC900, 0xCA00, 0xCB00 }[in(5)] | in(256)); break;
	case 5: w((u16[]){ 0x0008, 0x0018, 0x0028, 0x0009, 0x0009 }[in(5)]); break;
	}
}
static int slotted, macs;                        /* what MAC leaves with S in the unused half of MACH differs between SH-2 and SH-4: one or the other */
static void mem(void) {
	int p = P(), v = any(), b = 11;
	if (!slotted && !in(12)) { if (in(3)) w(0xE000 | in(200) - 100 & 0xFFFF & 0xE0FF); w(in(5) ? 0xCC00 | in(4) << 8 | in(256) : 0x0022 | N() << 8); return; }
	switch (in(slotted ? 9 : 14)) {
	case 0: w(0x5000 | N() << 8 | p << 4 | in(16)); break;
	case 1: w(0x1000 | p << 8 | v << 4 | in(16)); break;
	case 2: w((u16[]){ 0x6000, 0x6001, 0x6002 }[in(3)] | N() << 8 | p << 4); break;
	case 3: w((u16[]){ 0x2000, 0x2001, 0x2002 }[in(3)] | p << 8 | v << 4); break;
	case 4: w(0x6006 | N() << 8 | p << 4); break;
	case 5: w(0x2006 | p << 8 | v << 4); break;
	case 6: w((u16[]){ 0x8000, 0x8100, 0x8400, 0x8500 }[in(4)] | p << 4 | in(16)); break;
	case 7: w(in(2) ? 0x6004 | N() << 8 | b << 4 : 0x2004 | b << 8 | N() << 4); break;
	case 8: w((u16[]){ 0x4002, 0x4012, 0x4022, 0x4013, 0x4006, 0x4016 }[in(6)] | p << 8); break;
	case 9: w(0xE000 | in(31) * 4); w((u16[]){ 0x000C, 0x000D, 0x000E }[in(3)] | N() << 8 | p << 4); break;
	case 10: w(0xE000 | in(31) * 4); w((u16[]){ 0x0004, 0x0005, 0x0006 }[in(3)] | p << 8 | any() << 4); break;
	case 11: if (!macs) break; { int q = P(); w((in(2) ? 0x000F : 0x400F) | p << 8 | q << 4); if (prog[len - 1] >> 12) { w(0x7000 | p << 8 | 2); w(0x7000 | q << 8 | 2); } break; }
	case 12: w((u16[]){ 0xC000, 0xC100, 0xC200, 0xC400, 0xC500, 0xC600 }[in(6)] | in(64)); break;
	case 13: w(0x7000 | p << 8 | (in(16) - 8 & 63) * 4); break;
	}
}
static void lit(void) {                          /* a number out of the program, jumped over */
	if (!in(3)) {                                 /* and it is a variable: read, changed and read again, sometimes in sight of the translator */
		int n = N(), m = N(), far = in(2); while (len & 1) w(9); w(0xC703);
		if (far) { w(0x6C03); w(0x2C02 | N() << 4); w(0xD002 | n << 8); w(0xA004); w(9); } else { w(0xD003 | n << 8); w(0x7000 | n << 8 | in(256)); w(0x2002 | n << 4); w(0xD001 | m << 8); w(0xA003); }
		w(9); w(9); w(rnd()); w(rnd()); return;
	}
	int n = N(), odd; while (len & 1) w(9); w(0xD000 | n << 8 | 1); w(0xA003); w(9); w(9); w(rnd()); w(rnd());
	if (in(2)) { static const u32 where[] = { DATA + 0x7000, NEAR + 0x2200, 0x04010000, 0x04030000, 0x20004000, 0x20004000, 0x26018000 }; u32 a = where[in(7)] + in(64) * 4; prog[len - 6] = 0xD001 | P() << 8; prog[len - 2] = a >> 16; prog[len - 1] = a; }
	(void)odd;
}
static void status(void) { int n = N(), m = N(); w(0xE000 | n << 8 | (in(8) << 4 | (macs ? in(2) : in(4)))); if (in(2)) w(0x400E | n << 8); else { w(0x2002 | 15 << 8 | n << 4); prog[len - 1] = 0x2006 | 15 << 8 | n << 4; w(0x4F07); } if (in(2)) w(0x7000 | N() << 8 | 3); if (in(2)) w(0x0002 | m << 8); else { w(0x4F03); w(0x60F6 | m << 8); } }
static void one(void) { if (!in(25)) { status(); return; } int k = in(20); if (k < 10) alu(); else if (k < 19) mem(); else lit(); }
static void slot(void) { if (!in(12)) { w((u16[]){ 0x9000, 0xD000, 0xC700 }[in(3)] | in(9) | (in(2) ? N() << 8 : 0)); if (prog[len - 1] >> 8 > 0xC7 && prog[len - 1] >> 12 == 12) prog[len - 1] = 0xC703; return; } slotted = 1; if (in(3)) alu(); else mem(); slotted = 0; }
static void divide(void) { int a = N(), b = P(); /* never 0: qemu 8 has its own idea of T then */ if (in(2)) w(0x0019); else w(0x2007 | a << 8 | b << 4); for (int i = in(12) + 1; i--; ) { w(0x3004 | a << 8 | b << 4); } }
static int depth;
static void part(int n) {
	while (n-- > 0) switch (in(depth > 2 ? 6 : 11)) {
	default: one(); break;
	case 5: if (!in(4)) divide(); break;
	case 6: { int at = len; w(0); int s = in(2); if (s) { do { len = at + 1; slot(); } while (0); u16 o = prog[at + 1]; } depth++; part(in(4) + 1); depth--; prog[at] = (s ? 0x8D00 : 0x8900) | in(2) << 9 | (len - at - 2 & 255); if (len - at > 120) len = at; break; }
	case 7: if (depth) break; { w(0xED00 | in(6) + 1); int at = len; depth += 3; part(in(5) + 1); depth -= 3; int s = in(2); w(0x4D10); int d = at - len - 2; if (d < -120) { len = at; break; } w((s ? 0x8F00 : 0x8B00) | (d & 255)); if (s) slot(); break; }
	case 8: { int at = len; w(0); slot(); depth++; part(in(3)); depth--; prog[at] = 0xA000 | (len - at - 2); break; }
	case 9: { /* a function behind a jump */
		int at = len; w(0); w(9); int fn = len; depth += 3; part(in(4)); depth -= 3; w(0x000B); slot(); prog[at] = 0xA000 | (len - at - 2); int d = fn - len - 2; w(0xB000 | (d & 0xFFF)); slot(); break; }
	case 10: { while (len & 1) w(9); int at = len; w(0xD100 | 1); w(0xA003); w(9); w(9); w(0); w(0); int r = in(2), h = in(2); if (h) w(0x6C13); /* to r12 */ if (r) w(0x7000 | (h ? 12 : 1) << 8); w((r ? 0x402B : 0x400B) | (h ? 12 : 1) << 8); slot(); int back = len; if (r) { prog[at + 4] = CODE >> 16; prog[at + 5] = (CODE + len * 2) & 0xFFFF; } else {
			int j = len; w(0); w(9); prog[at + 4] = CODE >> 16; prog[at + 5] = (CODE + len * 2) & 0xFFFF; depth += 3; part(in(3)); depth -= 3; w(0x000B); slot(); prog[j] = 0xA000 | (len - j - 2); } (void)back; break; }
	}
}
typedef struct { u32 r[16], pr, t, mach, macl, pc, sum, mem; s32 left; } Seen;
static u16 image[SH2_MEMORY / 2], first[0x10000];
static void begin(Sh2 *s, u32 k) {
	memcpy(sh2_memory + 0x10000, image, 0x10000); memcpy(sh2_memory + (NEAR & 0xFFFF), image, 0x4000); memcpy(frame, image, 0x20000 < sizeof image ? 0x20000 : sizeof image); sum = 1;
	seed = k * 7919 + 13; for (int i = 0; i < 5; i++) rnd();
	for (int i = 0; i < 16; i++) s->r[i] = in(3) ? rnd() : in(200) - 100;  for (int i = 0; i < 16; i++) if (!in(6)) s->r[i] &= ~255;      /* bytes of 0 are something special in the picture */
	static const u32 where[] = { DATA + 0x8000, NEAR + 0x2000, 0x04010000, 0x20004010, 0x26018000 }; memset(mars_comm, k, 16);
	for (int i = 0; i < 5; i++) s->r[ptr[i]] = where[in(5)] + in(64) * 4 + (in(6) ? 0 : 0); for (int i = 0; i < 5; i++) if (s->r[ptr[i]] >> 16 == 0x0401 && in(2)) s->r[ptr[i]] += 0x20000;
	s->r[11] = in(2) ? DATA + 0x4000 + in(99) : NEAR + 0x1000 + in(77); s->r[13] = 0; s->r[15] = DATA + 0xF000; s->gbr = in(3) ? 0x20004000 : DATA + 0x100 * 4;
	s->vbr = k * 1028; s->pr = 0; s->t = rnd() >> 9 & 1; s->sr = 0xF0; s->mach = rnd(); s->macl = rnd(); s->pc = CODE; s->level = 0; s->left = s->slice = s->hold = 0; s->asleep = 0; s->done = 0;
}
static u32 hash(void *p, int n) { u32 h = 5; for (u32 *q = p; n > 0; n -= 4) h = (h ^ *q++) * 0x01000193 + 7; return h; }
static void end(Sh2 *s, Seen *o) { memset(o, 0, sizeof *o); memcpy(o->r, s->r, 64); o->pr = s->pr; o->t = s->t; o->mach = s->mach; o->macl = s->macl; o->pc = s->pc; o->sum = sum ^ hash(mars_comm, 16); o->mem = hash(sh2_memory + 0x10000, 0x10000) ^ hash(sh2_memory + (NEAR & 0xFFFF), 0x4000) * 3 ^ hash(frame, 0x20000) * 5; }
static sigjmp_buf out; static void crash(int s) { siglongjmp(out, s); }
static Seen a, b; static int sig;
static int differs(Sh2 *s, u32 t) {              /* -1: runs too long */
	u8 *home = sh2_memory + (CODE >> 29 == 6 ? SH2_SDRAM + s->id * 0x10000 : 0) + (CODE & 0xFFFF); memcpy(home, prog, len * 2); sh2_flush(); begin(s, t); sh2_interpret(s, 20000); end(s, &a); if (a.pc < CODE + len * 2 - 4 || a.pc >= CODE + len * 2) return -1;
	sig = sigsetjmp(out, 1); if (!sig) for (int r = 0; r < 2; r++) { for (int i = 0; i < len; i++) if (((u16 *)home)[i] != prog[i]) { ((u16 *)home)[i] = prog[i]; sh2_touch(CODE + i * 2, 2); } begin(s, t); sh2_run(s, 20000); end(s, &b); }           /* the second time everything is linked */
	a.pc = b.pc = 0; return sig || memcmp(&a, &b, sizeof a);
}
int main(int argc, char **argv) {
	int from = atoi(argv[1]), n = atoi(argv[2]), wrong = 0, run = 0, long_ = 0; sh2_exact = 1; if (sh2_init()) return 1;
	seed = 77; for (int i = 0; i < SH2_MEMORY / 2; i++) image[i] = rnd() >> 8;
	for (int i = 0; i < 2; i++) for (u32 k = 0; k <= 0x20000000; k += 0x20000000) { sh2_map(&sh2[i], k + 0x06000000, sh2_memory, 0x40000, 3); sh2_map(&sh2[i], k + 0x04000000, frame, 0x20000, 3); sh2_map(&sh2[i], k + 0x04020000, frame, 0x20000, 1); }
	signal(SIGSEGV, crash); signal(SIGILL, crash); signal(SIGBUS, crash); signal(SIGTRAP, crash);
	for (int t = from; t < from + n; t++) {
		seed = t * 2654435761u + 12345; for (int i = 0; i < 9; i++) rnd(); macs = in(4);
		len = depth = 0; CODE = in(4) ? 0x06001000 : 0xC0001000; part(4 + in(40)); while (len & 1) w(9); w(0xAFFE); w(9); if (len > 2400) continue;
		Sh2 *s = &sh2[t & 1]; memcpy(sh2_memory + (CODE >> 29 == 6 ? SH2_SDRAM + s->id * 0x10000 : 0) + (CODE & 0xFFFF), prog, len * 2); sh2_touch(CODE, len * 2);
		
		int bad = differs(s, t); if (bad < 0) { long_++; continue; } run++;
		if (bad && ++wrong <= 3) {
			for (int again = 1; again; ) { again = 0; for (int i = 0; i < len - 2; i++) if (prog[i] != 9 && prog[i] != 0x19 && (prog[i] & 0xF00F) != 0x2007) { u16 o = prog[i]; prog[i] = 9; if (differs(s, t) == 1) again = 1; else prog[i] = o; } }
			differs(s, t); printf("SH-2 test %d wrong, %d words%s\n", t, len, sig ? ", CRASH" : ""); if (!sig) for (int i = 0; i < sizeof a / 4; i++) if (((u32 *)&a)[i] != ((u32 *)&b)[i]) printf("  %d: %08x, should be %08x\n", i, ((u32 *)&b)[i], ((u32 *)&a)[i]);
			begin(s, t); for (int i = 0; i < 16; i++) printf(" %08x", s->r[i]); printf(" gbr %08x t %d\n", s->gbr, s->t); for (int i = 0; i < len - 2; i++) if (prog[i] != 9) printf(" %x:%04x", i, prog[i]); puts("");
			{ FILE *f = fopen("jit.bin", "wb"); extern u16 *sh2_start, *sh2_stop; fwrite(sh2_start, 2, sh2_stop - sh2_start, f); fclose(f); if (getenv("ONE")) return 1; }
		}
	}
	printf("SH-2: %d programs, %d wrong, %d too long. %d blocks, %d -> %d instructions, %d stepped, %d killed\n", run, wrong, long_, sh2_stats.blocks, sh2_stats.guest, sh2_stats.host, sh2_stats.stepped, sh2_stats.killed);
	return wrong != 0;
}
