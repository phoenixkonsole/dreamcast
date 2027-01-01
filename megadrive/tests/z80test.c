/* The fast loop of z80.c against its plain interpreter, with random programs: make -C megadrive/tests z80-test */
#include <stdio.h>
#include <stdlib.h>
#include "../sys/z80.c"
static u32 log_[2]; static int now; static u32 reads;
u32 z80_read(u32 a) { reads = reads * 69069 + 1; Z.quiet = 0; log_[now] = log_[now] * 31 + a; return (a * 7 ^ a >> 5) & 255; }
void z80_write(u32 a, u32 v) { log_[now] = (log_[now] * 31 + a) * 31 + v; }
static void plain(int n) {
	Z.left += n;
	while (Z.left > 0) {
		if (Z.irq && Z.iff1 && !Z.after_ei) { Z.halted = 0; Z.iff1 = Z.iff2 = 0; push(Z.pc); Z.irq = 0; Z.pc = Z.im == 2 ? rd16(Z.i << 8 | 0xFF) : 0x38; Z.left -= 13; }
		Z.after_ei = 0; if (Z.halted) { Z.left = 0; break; }
		if (Z.pc < 0x4000) Z.pc &= 0x1FFF; Z.left -= step(); if (Z.pc < 0x4000) Z.pc &= 0x1FFF;
	}
}
/* the first instruction after which both differ */
static int same(Z80 a, Z80 b) { a.r = b.r = 0; a.quiet = b.quiet = 0; if (a.pc < 0x4000) a.pc &= 0x1FFF; if (b.pc < 0x4000) b.pc &= 0x1FFF; return !memcmp(&a, &b, sizeof a); }
static void search(Z80 s, const u8 *start) {
	for (int n = 1; n < 2736; n++) {
		Z = s; memcpy(z80_ram, start, 0x2000); now = 0; plain(n - 1); u32 pc = Z.pc; u8 op[4]; for (int i = 0; i < 4; i++) op[i] = rd(pc + i);
		Z = s; memcpy(z80_ram, start, 0x2000); plain(n); Z80 two = Z; Z = s; memcpy(z80_ram, start, 0x2000); z80_run(n);
		if (!same(Z, two)) { printf("%02x %02x %02x %02x %02x  ", start[0], start[1], start[2], start[3], start[4]), printf("   at %d: before %04x %02x %02x %02x %02x: pc %04x %04x af %02x%02x %02x%02x hl %04x %04x sp %04x %04x left %d %d\n", n, pc, op[0], op[1], op[2], op[3], Z.pc, two.pc, Z.a, Z.f, two.a, two.f, Z.hl.w, two.hl.w, Z.sp, two.sp, Z.left, two.left); return; }
	}
	printf("   not without interrupts\n");
}
int main(int c, char **v) {
	static u8 start[0x2000], got[0x2000]; int wrong = 0, runs = 0, from = c > 1 ? atoi(v[1]) : 0, many = c > 2 ? atoi(v[2]) : 20000;
	for (int t = from; t < from + many; t++) {
		srand(t); for (int i = 0; i < 0x2000; i++) start[i] = rand() >> 7;
		if (t & 1) for (int i = 0; i < 0x1FF0; i++) { int k = rand() % 40; if (k == 0) { start[i] = 0x20 + rand() % 4 * 8; start[i + 1] = -(rand() % 12); i++; } else if (k < 14) start[i] = 0x40 + rand() % 0x80; else if (k == 15) { start[i] = rand() & 1 ? 0xDD : 0xFD; start[i + 1] = 0x46 | (rand() & 0xB8); i += 2; } else if (k == 16) start[i] = 0xCB, i++; else if (k == 17) start[i] = rand() & 1 ? 0xFB : 0xF3;
			else if (k == 18) { static const u8 o[] = { 9, 0x19, 0x21, 0x23, 0xE1, 0xE5, 0x34, 0x35, 0x36, 0xCB, 0xCB }; int q = rand() % 19; start[i] = rand() & 1 ? 0xDD : 0xFD; start[i + 1] = q < 11 ? o[q] : 0x86 | (q - 11) << 3; i += 3; } }
		start[0x1FFC] = start[0x1FFD] = start[0x1FFE] = start[0x1FFF] = 0;      /* no instruction goes over the end of the memory: the fast loop does not know that */
		Z80 one, two; z80_reset(); Z.sp = 0x1F00; Z.bc.w = rand(); Z.de.w = rand(); Z.hl.w = rand() & 0x3FFF; Z.ix.w = rand() & 0x3FFF; Z.iy.w = rand(); Z.i = rand() & 31; Z.left = 0; Z80 s = Z;
		for (int b = 0; b < sizeof start; b++) if (start[b] == 0xED && (start[(b + 1) & 0x1FFF] & 0xF7) == 0x57) start[b] = 0;     /* R is only a rough count */
		log_[0] = log_[1] = 0;
		memcpy(z80_ram, start, 0x2000); now = 0; for (int i = 0; i < 12; i++) { if (i % 4 == 3) Z.irq = 1; z80_run(228); } one = Z; memcpy(got, z80_ram, 0x2000);
		Z = s; memcpy(z80_ram, start, 0x2000); now = 1; for (int i = 0; i < 12; i++) { if (i % 4 == 3) Z.irq = 1; plain(228); } two = Z;
		one.r = two.r = 0; one.quiet = two.quiet = 0; if (one.pc < 0x4000) one.pc &= 0x1FFF; if (two.pc < 0x4000) two.pc &= 0x1FFF; runs++;
		if (memcmp(&one, &two, sizeof one) || memcmp(got, z80_ram, 0x2000) || log_[0] != log_[1]) {
			if (wrong++ < 8) printf("%d: pc %04x %04x af %02x%02x %02x%02x bc %04x %04x de %04x %04x hl %04x %04x sp %04x %04x left %d %d ram %d log %d\n", t, one.pc, two.pc, one.a, one.f, two.a, two.f, one.bc.w, two.bc.w, one.de.w, two.de.w, one.hl.w, two.hl.w, one.sp, two.sp, one.left, two.left, memcmp(got, z80_ram, 0x2000), log_[0] != log_[1]), search(s, start);
		}
	}
	printf("%d programs, %d wrong\n", runs, wrong); return wrong != 0;
}
