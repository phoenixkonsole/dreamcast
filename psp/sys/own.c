/* Slow places of programs that are known: what they do there is done by this machine. A place is recognized by its address and its code, so
 * nothing happens to a program that only looks like one of these. Quake has a file of its own, quake.c.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stddef.h>
#include "psp.h"
#include "native.h"
#define OP_JR_RA 0x03E00008u
#define A(n) cpu.r[4 + (n)]

/* ---- OpenTyrian. Its music comes from a calculated FM chip with 44100 values a second, which needs a third of this machine. It does half
 * of them now, and those between come from here. Its pictures have 320 x 200 points with a palette; they become a texture with 16 bits */
static s16 last_value;
static void h_tyrian_between(void) {
	s16 *b = (s16 *)AT(A(0)); int n = (int)A(1) / 2; if (n < 1 || !good(A(0)) || !good(A(0) + n * 4 - 1)) return; s16 end = b[n - 1];
	for (int i = n - 1; i > 0; i--) { int v = b[i]; b[i * 2] = (v + b[i - 1]) >> 1; b[i * 2 + 1] = v; } int v = b[0]; b[0] = (v + last_value) >> 1; b[1] = v; last_value = end;
}
#define TYRIAN_TEXTURE 0x088BC9B0u
static void h_tyrian_picture(void) {
	u32 s = A(0), f, p, colours, from; cpu.pc = 0x0882F76C; if (!good(s + 20)) return; f = M32(s + 4); from = M32(s + 20); if (!good(f) || !good(from) || !good(from + 63999)) return; p = M32(f); if (!good(p + 4)) return; colours = M32(p + 4); if (!good(colours) || !good(colours + 1023)) return;
	static u16 c[256]; const u8 *k = AT(colours); for (int i = 0; i < 256; i++, k += 4) c[i] = 0x8000 | (k[2] >> 3) << 10 | (k[1] >> 3) << 5 | k[0] >> 3;
	const u32 *q = (const u32 *)AT(from & ~3u); for (int y = 0; y < 200; y++) { u32 *d = (u32 *)AT(TYRIAN_TEXTURE + y * 1024); for (int x = 0; x < 80; x++) { u32 v = *q++; d[0] = c[v & 255] | (u32)c[v >> 8 & 255] << 16; d[1] = c[v >> 16 & 255] | (u32)c[v >> 24] << 16; d += 2; } }
}
/* one value further: the loudness and the place in its wave of each of the 18 generators */
typedef struct { u8 pad0[15], mul; u32 count, step; u8 pad1[17], stays, state; u8 pad2[9]; s32 volume; u32 level; u8 ar, ar_row, dr, dr_row, rr, rr_row, pad3[10], vib, pad4[7]; } Gen;
_Static_assert(sizeof(Gen) == 84 && offsetof(Gen, state) == 42 && offsetof(Gen, volume) == 52 && offsetof(Gen, rr) == 64 && offsetof(Gen, vib) == 76, "as the program has it");
static void h_tyrian_step(void) {
	u8 *chip = AT(A(0)); u32 *t = (u32 *)(chip + 1656); const u8 *row = AT(0x08897D0C); s32 more = (s32)M32(0x088A3AF4) % 2; int n = more * 9 + 9; u32 timer = t[1] + t[2], over = t[3], count = t[0];
	while (timer >= over) {
		timer -= over; count++; u8 *c = chip; for (int i = 0; i < n; i++) {
			Gen *g = (Gen *)(c + (i & 1) * 84); if (i & 1) c += 184; int sh, sel;
			switch (g->state) {
			case 4: sh = g->ar; if (count & ((1u << sh) - 1)) break; g->volume += (~g->volume * row[g->ar_row + (count >> sh & 7)]) >> 3; if (g->volume <= 0) { g->volume = 0; g->state = 3; } break;
			case 3: sh = g->dr; if (count & ((1u << sh) - 1)) break; g->volume += row[g->dr_row + (count >> sh & 7)]; if ((u32)g->volume >= g->level) g->state = 2; break;
			case 2: if (g->stays) break; /* falls through */
			case 1: sh = g->rr; if (count & ((1u << sh) - 1)) break; sel = g->volume + row[g->rr_row + (count >> sh & 7)]; if (sel >= 511) { sel = 511; if (g->state == 1) g->state = 0; } g->volume = sel; break;
			}
		}
	}
	t[0] = count; t[1] = timer; u8 *c = chip; const s8 *bend = (const s8 *)AT(0x08897C8C + M32(0x088A3B08));
	for (int i = 0; i < n; i++) {
		Gen *g = (Gen *)(c + (i & 1) * 84); u32 f = *(u32 *)(c + 168); if (i & 1) c += 184; int b;
		if (g->vib && (b = bend[(f >> 7 & 7) * 16])) { f += b; g->count += (*(u32 *)(chip + 1676 + (f & 1023) * 4) >> (7 - (f >> 10 & 7))) * g->mul; } else g->count += g->step;
	}
}
static void tyrian(void) {
	static const u32 music[] = { 0x27BDFFE8, 0xAFBF0014, 0xAFB00000, 0xAFB10004, 0x00808821, 0x00A08021, 0x00002021, 0x02202821, 0x0E20505D | 0, 0x00103042,      /* calculates half of them, a0 a1 a2: chip, where, how many */
		0x02202021, 0x02002821, 0x8FBF0014, 0x8FB00000, 0x8FB10004, 0x27BD0018, OP_JR_RA };
	for (unsigned i = 0; i < sizeof music / 4; i++) M32(0x08811374 + i * 4) = music[i]; M32(0x08811374 + 32) = 3u << 26 | (0x08814374 & 0x0FFFFFFF) >> 2; M32(0x08811374 + sizeof music) = OP_SYSCALL(hle_own(h_tyrian_between));
	M32(0x08811694) = OP_JR_RA; M32(0x08811698) = OP_SYSCALL(hle_own(h_tyrian_step)); M32(0x08811504) = 0x34060000 | 22050; last_value = 0; M32(0x0882F99C) = OP_JR_RA; M32(0x0882F9A0) = OP_SYSCALL(hle_own(h_tyrian_picture));
}

/* ---- The Eye of Typhoon: it reads its files byte by byte, and each goes through four functions. What lies ready is given at once; for all
 * the rest the program goes its own way */
static void h_typhoon_read(void) {
	u32 to = A(0), n = A(1) * A(2), h = A(3), k = M32(0x09037B40), all = M32(0x08FDFAFC), list = M32(0x08FDF834), ra = cpu.r[31]; (void)ra;
	if (k < 12 && n - 1 < 4096 && good(to) && good(to + n - 1) && (M32(0x09037B38) == 1234 || !M32(0x08C1D5BC)) && all - 1 < 1000 && good(list) && good(list + all * 48)) {
		u32 *pos = (u32 *)AT(0x08FDFACC + k * 4), *sum = (u32 *)AT(0x09037B04 + k * 4);
		if (*pos && *pos < 32768 && n <= 32768 - *pos) for (u32 i = 0; i < all; i++, list += 48) if (M32(list + 44) == h) {
			if (!M32(list + 36) || M32(list + 32) || M32(list + 12) == 258) break; const u8 *s = AT(0x08FD7010 + *pos); u8 *d = AT(to); if (n < 16) for (u32 j = 0; j < n; j++) d[j] = s[j]; else memcpy(d, s, n);
			M32(0x08FDF810) = list; *pos += n; *sum += n; if ((s32)M32(0x08FD6FA0 + k * 4) < (s32)*sum) M32(0x08FD6FD0 + k * 4) = 0; cpu.r[2] = n; return;
		}
	}
	cpu.r[2] = M32(0x08FDFAFC); cpu.pc = 0x08963988;      /* behind the two instructions whose place the call has taken */
}
static void typhoon(void) { M32(0x08963980) = OP_JR_RA; M32(0x08963984) = OP_SYSCALL(hle_own(h_typhoon_read)); }

static const struct { const char *name; void (*f)(void); struct { u32 at, n, sum; } look[3]; } known[] = {
	{ "OpenTyrian", tyrian, { { 0x08811374, 86, 0x54688a06 }, { 0x0882F99C, 54, 0xb6937bfe }, { 0x08811694, 280, 0x43ec08c5 } } },
	{ "The Eye of Typhoon", typhoon, { { 0x08963980, 60, 0x63ac45fd }, { 0x08964BC4, 150, 0x20c6b3a0 }, { 0x089638F0, 36, 0x3377d5a5 } } },
};
void own_look(u32 from, u32 to) {
	for (unsigned i = 0; i < sizeof known / sizeof *known; i++) {
		int ok = 1; for (int j = 0; j < 3 && ok; j++) { u32 at = known[i].look[j].at, n = known[i].look[j].n; ok = at >= from && at + n * 4 <= to && native_sum(at, n) == known[i].look[j].sum; }
		if (ok) { known[i].f(); say("%s: some of its work is done by this machine", known[i].name); return; }
	}
}
