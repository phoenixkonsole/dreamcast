/* The recompiler against the interpreter: random pieces of program, all registers, flags and memory.    (c) 2026 Pascal Papara. GPL v3 or later.
 *   make -C xbox/tests jit && qemu-sh4 build/xbox/jit-sh4 [pieces] [start] [1: show the piece] */
#include "platform.h"
#include "gen.h"
int verbose; static u32 io_sum; u32 io_read(u32 a, int n) { io_sum = io_sum * 31 + a + n; return (a * 0x01234567 + n) & (n == 4 ? ~0u : (1u << n * 8) - 1); } void io_write(u32 a, u32 v, int n) { io_sum = io_sum * 31 + a + n + (n == 4 ? v : v & ((1u << n * 8) - 1)); }
u64 rdtsc_(void) { return 0; } void hle(u32 a) { cpu.look = 1; cpu.eip = a; } u32 mem_peek(u32 a) { return G32(a); } void mem_copied(u32 a, u32 b, u32 n) {}
void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); } void die(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); exit(3); }
static void stack_op(void) {
	u32 k = rnd() % 14, r; REGN(r);
	switch (k) { case 0: case 1: case 2: b1(0x50 | r); break; case 3: case 4: b1(0x58 | r); break; case 5: b1(0x8B); b1(0x44 | r << 3); b1(0x24); b1(rnd() & 60); break; case 6: b1(0x89); b1(0x44 | r << 3); b1(0x24); b1(rnd() & 60); break;
	case 7: b1(0x8B); b1(0xEC); b1(0x8B); b1(0x45 | r << 3); b1(rnd() & 124); break; case 8: b1(0x6A); b1(rnd()); break; case 9: b1(0x68); b4(rnd()); break; case 10: b1(0x8D); b1(0x44 | r << 3); b1(0x24); b1(rnd()); break; case 11: b1(0x83); b1(0xC4 | (rnd() & 1) * 0x28); b1(rnd() & 28); break;
	case 12: b1(0xFF); b1(0x74); b1(0x24); b1(rnd() & 60); break; case 13: b1(0x8D); b1(0x6C); b1(0x24); b1(rnd() & 60); b1(0xC9); break; }
}
static void shaped(int align) {                     /* an address made of registers, here with a known value */
	u32 a = DATA + 256 + (rnd() & 255 & ~(align - 1)), i = rnd() & 15, s = rnd() & 3, way = rnd() % 5, r; if (rnd() & 1) a |= 0x80000000; if (!(rnd() & 15)) a = 0xFD000000 + (rnd() & 0xFFFC);
	do r = rnd() & 7; while (r == ESP || r == EBX || r == ECX || r == ESI || r == EDI); static const u8 ops[] = { 0x03, 0x8B, 0x89, 0x39, 0x3B, 0x85, 0x01, 0x2B, 0x23, 0x31, 0x88, 0x8A, 0x3A, 0x38, 0xFF, 0x83, 0xC7, 0x1B };
	s32 d = way == 4 ? (s32)rnd() : (s32)(rnd() & 127) - 64; if (way == 1) d &= ~3; b1(0xBB); b4(a - d - (way >= 3 ? i << s : 0)); if (way >= 3) { b1(0xB9); b4(i); }
	int rep = 1 + (rnd() & 1); while (rep--) {
		int op = ops[rnd() % sizeof ops], g = op == 0xFF ? rnd() & 1 : op == 0x83 ? rnd() & 7 : op == 0xC7 ? 0 : r;
		if ((op & 0xFD) == 0x88 || (op & 0xFD) == 0x38) if (g == 5) g = 4;
		if (way == 2 && op != 0x83 && op != 0xC7) { b1(0x0F); op = 0xB6 | (rnd() & 9); g = r; } b1(op);
		if (way < 3) { b1(0x80 | g << 3 | EBX); b4(d); } else { b1(0x84 | g << 3); b1(s << 6 | ECX << 3 | EBX); b4(d); } if (op == 0x83) b1(rnd()); if (op == 0xC7) b4(rnd());
	}
	if (!(rnd() & 3)) { b1(0xBE); b4(DATA + 256 + (rnd() & 255 & ~(align - 1))); b1(0xBF); b4(DATA + 600 + (rnd() & 255 & ~(align - 1))); static const u8 q[] = { 0xA4, 0xA5, 0xAA, 0xAB, 0xAC, 0xAD }; for (int k = rnd() & 3; k >= 0; k--) b1(q[rnd() % 6]); if (rnd() & 1) { b1(0xB9); b4(rnd() & 31); b1(0xF3); b1(q[rnd() & 3]); } }
}
/* things that change the depth of the stack; what was pushed is popped again soon */
static int d;
static void deep(void) {
	u32 r = rnd();
	if (d < 3 && r & 1) { d++; switch (r >> 1 & 7) { case 0: case 1: b1(0xD9); operand(0, 0, 4); break; case 2: case 3: b1(0xDD); operand(0, 0, 8); break; case 4: b1(0xDB); operand(0, 0, 4); break; case 5: b1(0xDF); operand(rnd() & 1 ? 0 : 5, 0, 8); break; case 6: b1(0xD9); b1(0xC0 | (rnd() & 7)); break; case 7: b1(0xD9); b1(0xE8 + rnd() % 7); break; } }
	else if (d) { d--; switch (r >> 1 & 7) { case 0: case 1: b1(0xD9); operand(3, 0, 4); break; case 2: b1(0xDD); operand(3, 0, 8); break; case 3: b1(0xDB); operand(3, 0, 4); break; case 4: b1(0xDF); operand(rnd() & 1 ? 3 : 7, 0, 8); break; case 5: b1(0xDE); b1(0xC0 | (rnd() & 1) << 3 | (rnd() & 7)); break; case 6: b1(0xDE); b1(0xE0 | (rnd() & 1) << 3 | (rnd() & 7)); break; case 7: b1(0xDD); b1(0xD8 | (rnd() & 7)); break; } }
	else { static const u8 f[] = { 0xD8, 0xDC }; switch (r >> 1 & 3) { case 0: b1(f[r >> 4 & 1]); operand(2, 0, 8); break; case 1: b1(0xD8); b1(0xD0 | (rnd() & 7)); break; case 2: b1(0xDD); b1(0xE0 | (rnd() & 7)); break; case 3: b1(0xD9); operand(7, 0, 4); break; } b1(0xDF); b1(0xE0); if (r & 256) { b1(0xF6); b1(0xC4); b1(r & 512 ? 0x41 : 5); } }
}
/* what is made of comparisons: the flags go by way of AH, and the parity decides */
static void decide(void) {
	u32 r = rnd() >> 7 ^ rnd() << 11 ^ rnd() << 3, c = rnd() >> 9 & 15; static const u8 mask[] = { 0x44, 0x41, 5, 1, 0x40, 4, 0xC5, 0x45 };
	if (r & 1) { b1(0x0F); b1(0x2E | (r >> 1 & 1)); b1(0xC0 | (r >> 2 & 63)); if (r & 256) { b1(0x9F); if (r & 512) { b1(0xF6); b1(0xC4); b1(r & 1024 ? mask[r >> 11 & 7] : rnd()); } } else if (r & 2048) c = 2 + (c & 5); }
	else if (r & 2) { b1(0xA8); b1(r & 4 ? mask[r >> 4 & 7] : rnd()); } else { b1(0x84 | (r >> 2 & 1)); b1(0xC0 | (r >> 3 & 63)); }
	if (r & 1 << 19) for (int k = rnd() >> 8 & 3; k >= 0; k--) { static const u8 o[] = { 0x10, 0x11, 0x28, 0x29, 0x57, 0x58, 0x14, 0xC6, 0x12, 0x16 }; u32 w = rnd() >> 5; u8 p = o[w % 10]; if (p < 0x12 || p == 0x58) b1(0xF3); b1(0x0F); b1(p); if (w & 1 << 10 && p != 0x57 && p != 0x58 && p != 0x14 && p != 0xC6) { b1(5 | (w >> 12 & 7) << 3); b4(DATA + (w >> 16 & 255) * 16); } else b1(0xC0 | (w >> 12 & 63)); if (p == 0xC6) b1(w >> 20); }
	if (r & 1 << 20) { b1(0xB8 | (r >> 21 & 3)); b4(rnd()); } b1(0x0F); b1(0x90 | c); b1(0xC0 | (rnd() & 7)); if (r & 1 << 25) { b1(0x0F); b1(0x90 | (rnd() & 15)); b1(0xC0 | (rnd() & 7)); }
}
/* flags that come out of a function: compare, perhaps something between, return, and the caller decides */
static void outside(void) {
	u32 w = rnd() >> 6, r; b1(0xEB); b1(0); u8 *over = at_; for (int i = w & 1; i >= 0; i--) { REGN(r); b1(0xB8 | r); b4(rnd()); } REGN(r); static const u8 o[] = { 0x39, 0x85, 0x29, 0x09, 0x21, 0x01 }; b1(o[(w >> 1) % 6]); b1(0xC0 | (w >> 5 & 7) << 3 | r);
	if (w & 256) { REGN(r); b1(0xB8 | r); b4(rnd()); } if (w & 512) { b1(0xC2); b1(0); b1(0); } else b1(0xC3); over[-1] = at_ - over;
	b1(0xE8); u32 d = (u32)over - (u32)at_ - 4; b4(d); b1(0x0F); b1(0x90 | (w >> 10 & 15)); b1(0xC0 | (rnd() & 7)); if (w & 1 << 15) { b1(0x0F); b1(0x40 | (w >> 16 & 15)); REGN(r); b1(0xC0 | r << 3 | (w >> 20 & 7 & ~4)); }
}
/* very small numbers are 0 for the SH-4 */
static int tiny(u32 a, u32 b) { return !(a & 0x7F800000) && !(b & 0x7F800000); }
int main(int n, char **v) {
	long many = n > 1 ? atol(v[1]) : 20000, start = n > 2 ? atol(v[2]) : 1, bad = 0; int show = n > 3 && *v[3] != '-'; static u8 before[65536], after[65536];
	if (mmap((void *)DATA, 0x20000, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (void *)DATA) die("no memory");
	jit_keep_empty = 1; extern int jit_all_odd; jit_all_odd = n > 5; catch_faults(); if (!jit_start(4 << 20)) die("no space"); u32 sum = 0; static u32 missed;
	for (long t = start; t < start + many && bad < 10; t++) {
		d = 0; seed_ = t * 7919; rnd(); rnd(); jit_all_flags = rnd() & 1; int mode = n > 4 ? atoi(v[4]) : rnd() & 7, fpu = mode == 1, vec = mode == 2 || mode == 3; for (int i = 0; !vec && i < 8; i++) { float f = (s32)(rnd() % 7) - 3; cpu.x[i].f[0] = f; if (!(rnd() & 15)) cpu.x[i].u[0] = 0x7FC00000; } for (int i = 0; vec && i < 8; i++) { cpu.mm[i] = number() | (u64)number() << 32; for (int k = 0; k < 4; k++) { cpu.x[i].f[k] = (s32)rnd() / (float)(1 << rnd() % 30); if (!(rnd() & 7)) cpu.x[i].u[k] = number(); if (!(cpu.x[i].u[k] & 0x7F800000)) cpu.x[i].u[k] |= 0x3F000000; } } jit_all_odd = !(rnd() & 3); gen_shapes = 0; gen_align = rnd() & 7 ? 4 : 1;
		u32 from = CODE + (rnd() & 0xFF0); at_ = (u8 *)from; int len = 1 + rnd() % 20; u8 *hole[4]; int holes = 0, undefined = 0; u32 loop = 0;
		if (!(rnd() & 3)) { b1(0x68); b4(1 + rnd() % 5); loop = (u32)at_; }
		for (int i = 0; i < len; i++) {
			u32 k = rnd() % 16; if (loop) { if (k < 3) k = 9; }
			if (vec && rnd() & 7) { if (mode == 3) gen_sse(); else gen_mmx(); } else if (fpu && rnd() & 3) { if (rnd() & 1) gen_x87(); else deep(); } else if (k == 15) decide(); else if (k == 14 && !loop) outside(); else if (k < 2) stack_op(); else if (k < 5) shaped(gen_align); else if (k == 5 && holes < 4) { if (rnd() & 1) { b1(0x70 | (rnd() & 15)); b1(0); } else { b1(0x0F); b1(0x80 | (rnd() & 15)); b4(0); } hole[holes++] = at_; }
			else { u8 *q = at_; gen_int(); int o = q[0] == 0x66 ? q[1] : q[0], m = q[0] == 0x66 ? q[2] : q[1]; if (((o & 0xFE) == 0xF6 && (m & 0x30) == 0x30)) at_ = q; }      /* no division: it may trap */
			while (holes && !(rnd() & 3)) { u8 *h = hole[--holes]; if (h[-6] == 0x0F && !h[-1] && !h[-2] && !h[-3] && !h[-4]) *(u32a *)(h - 4) = at_ - h; else { if (at_ - h > 127) { holes++; break; } h[-1] = at_ - h; } }
		}
		while (holes) { u8 *h = hole[--holes]; if (h[-6] == 0x0F && !h[-1] && !h[-2] && !h[-3] && !h[-4]) *(u32a *)(h - 4) = at_ - h; else if (at_ - h <= 127) h[-1] = at_ - h; }
		if (loop) { b1(0xFF); b1(0x0C); b1(0x24); b1(0x0F); b1(0x85); u32 d = loop - (u32)at_ - 4; b4(d); }
		b1(0xE9); u32 d = HLE(1) - (u32)at_ - 4; b4(d);
		for (int i = 0; i < 8; i++) cpu.r[i] = number(); cpu.r[ESP] = DATA + 4096; for (int i = 0; i < 65536; i += 4) { u32 x = number(); if ((fpu || (vec && rnd() & 1)) && i < 1024) { float f = (s32)rnd() / (float)(1 << rnd() % 30); memcpy(&x, &f, 4); } if (mode == 3 && !(x & 0x7F800000)) x |= 0x3F000000; *(u32 *)(DATA + i) = x; } memcpy(before, (void *)DATA, 65536);
		cpu.flags = (rnd() & 0x8D5) | 0x202; cpu.mxcsr = 0x1F80; cpu.fcw = 0x27F | (rnd() & 1 ? 0xC00 : rnd() & 7 ? 0 : (rnd() & 3) << 10); cpu.fsw = 0; cpu.top = rnd() & 7; cpu.tag = 255; cpu.is_whole = 0; for (int i = 0; i < 8; i++) cpu.st[i] = rnd() & 7 ? (s32)rnd() / (double)(1 << rnd() % 30) : i - 3.5; cpu.fl = 0; cpu.fa = cpu.fb = cpu.fr = 0; cpu.look = 0; x86_bad = 0; cpu.eip = from; Cpu was = cpu;
		if (show) { FILE *f = fopen(v[3], "wb"); fwrite((void *)from, 1, (u32)at_ - from, f); fclose(f); if (n > 3 && *v[3] != '-' && sum < 2) printf("from %08x, fcw %x top %d flags %d\n", from, cpu.fcw, cpu.top, jit_all_flags); }
		io_sum = 0; int steps = 0; skip_on = 1; if (sigsetjmp(skip, 1)) { skip_on = 0; missed++; continue; } while (!IS_HLE(cpu.eip) && !x86_bad && ++steps < 20000) x86_step(); skip_on = 0; u32 w = x86_bad, io1 = io_sum; flags_sync(); Cpu right = cpu; memcpy(after, (void *)DATA, 65536);
		if (w || steps >= 20000) { missed++; continue; } memcpy((void *)DATA, before, 65536); cpu = was; io_sum = 0; jit_forget(CODE, 8192);
		for (int again = 0; again < 2; again++) { jit_go(); flags_sync(); if (again == 0 && !(rnd() & 3)) { memcpy((void *)DATA, before, 65536); cpu = was; io_sum = 0; } else break; }
		int wrong = 0; for (int i = 0; i < 8; i++) if (cpu.r[i] != right.r[i]) wrong |= 1; if (jit_all_flags && (cpu.flags ^ right.flags) & 0x8D5) wrong |= 2; if (memcmp(after, (void *)DATA, 65536)) for (int i = 0; i < 65536; i += 4) { u32 x = *(u32 *)(DATA + i), y = *(u32 *)(after + i); if (x != y && !((fpu || vec) && tiny(x, y))) wrong |= 4; } if (io1 != io_sum) wrong |= 8; for (int i = 0; i < 8; i++) { if (cpu.mm[i] != right.mm[i]) wrong |= 128; for (int k = 0; k < 4; k++) if (cpu.x[i].u[k] != right.x[i].u[k] && !tiny(cpu.x[i].u[k], right.x[i].u[k]) && !(cpu.x[i].f[k] != cpu.x[i].f[k] && right.x[i].f[k] != right.x[i].f[k])) wrong |= 128; } if (cpu.top != right.top || cpu.tag != right.tag || cpu.fcw != right.fcw || (cpu.fsw ^ right.fsw) & 0x4500) wrong |= 32; for (int i = 0; i < 8; i++) if (jit_all_flags && memcmp(&cpu.st[i], &right.st[i], 8) && !(cpu.st[i] != cpu.st[i] && right.st[i] != right.st[i])) { wrong |= 64; if (bad < 10) printf("  st %d: %.17g, should be %.17g\n", i, cpu.st[i], right.st[i]); } if (cpu.eip != right.eip) wrong |= 16; sum++;
		if (wrong) { bad++; printf("piece %ld (%d bytes): wrong %d\n", t, (int)((u32)at_ - from), wrong); for (int i = 0; i < 8; i++) if (cpu.r[i] != right.r[i]) printf("  r%d %08x, should be %08x\n", i, cpu.r[i], right.r[i]); if (wrong & 128) for (int i = 0; i < 8; i++) { if (cpu.mm[i] != right.mm[i]) printf("  mm%d %016llx, should be %016llx\n", i, (unsigned long long)cpu.mm[i], (unsigned long long)right.mm[i]); for (int k = 0; k < 4; k++) if (cpu.x[i].u[k] != right.x[i].u[k]) printf("  x%d.%d %08x, should be %08x\n", i, k, cpu.x[i].u[k], right.x[i].u[k]); } if (wrong & 32) printf("  top %d tag %x fsw %x, should be %d %x %x\n", cpu.top, cpu.tag, cpu.fsw, right.top, right.tag, right.fsw); if (wrong & 2) printf("  flags %03x, should be %03x\n", cpu.flags & 0x8D5, right.flags & 0x8D5); for (int i = 0; i < 65536; i++) if (after[i] != *(u8 *)(DATA + i)) { printf("  memory %x: %08x, should be %08x\n", i, *(u32 *)(DATA + (i & ~3)), *(u32 *)(after + (i & ~3))); break; } }
	}
	printf("%u pieces, %u left out, %ld wrong; %u blocks, %u bytes, %u faults, %u odd, %u by the interpreter\n", sum, missed, bad, jit_stats.blocks, jit_stats.bytes, jit_stats.faults, jit_stats.odd, jit_stats.steps); return bad != 0;
}
