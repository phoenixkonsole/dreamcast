/* Loops of the program that are known, done by code for the SH-4 that was written for them (part of jit.c). They are the ones that Microsoft's compiler puts into every program for strcmp,
 * strlen and strcpy, and the end of Ogg Vorbis, where floats become samples. Such a loop is a block of its own. The code here goes in front of it and does all rounds but the last one;
 * that is left to the translated block, and with it the flags, the registers that are used on the way, and everything out of the ordinary.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
/* does the program have these bytes there? -1: any */
static int bytes(u32 at, int n, const s16 *b) { if ((at & MASK) > REACH - 128) return 0; for (int k = 0; k < n; k++) if (b[k] >= 0 && G8(at + k) != b[k]) return 0; return 1; }
#define BYTES(at, ...) bytes(at, sizeof((s16[]){ __VA_ARGS__ }) / 2, (s16[]){ __VA_ARGS__ })
static int pointer(int r) { return r != ESP && r != EBP; }
#define REAL(g, r) do { MOV(G[g], r); NM(0x2009, r, 6); } while (0)
#define TO(b) *(b) |= (p - (b) - 2) & 255
#define BACK(b, to) (*(b) |= ((to) - (b) - 2) & 0xFFF)
static int native_(u32 at) {
	int c = G8(at); if (c != 0x8A && c != 0xD9) return 0; int m = G8(at + 1), x = m & 7, t = m >> 3 & 7;
	if (c == 0x8A && m < 0x40 && pointer(x)) {
		int m2 = G8(at + 3), y = m2 & 7, t2 = m2 >> 3 & 7, k = G8(at + 5), same = k & 7, w = k >> 3 & 7;      /* mov t,[x]; mov t2,[y]; mov w,t; cmp t,t2; jne; test w,w; je; the same with +1; add x,2; add y,2; test w,w; jne */
		if (G8(at + 2) == 0x8A && m2 < 0x40 && pointer(y) && y != x && G8(at + 4) == 0x8A && k >= 0xC0 && same == t && t2 != t && w != t && w != t2 && (t & 3) != x && (t2 & 3) != x && (w & 3) != x && (t & 3) != y && (t2 & 3) != y && (w & 3) != y
		    && BYTES(at + 6, 0x3A, 0xC0 | t << 3 | t2, 0x75, -1, 0x84, 0xC0 | w * 9, 0x74, -1, 0x8A, 0x40 | m, 1, 0x8A, 0x40 | m2, 1, 0x8A, k, 0x3A, 0xC0 | t << 3 | t2, 0x75, -1, 0x83, 0xC0 | x, 2, 0x83, 0xC0 | y, 2, 0x84, 0xC0 | w * 9, 0x75, 0xDC)) {
			REAL(x, 1); REAL(y, 2); u16 *top = p, *out[4]; for (int i = 0; i < 2; i++) { NM(0x6004, 0, 1); NM(0x6004, 3, 2); NM(0x3000, 3, 0); out[i * 2] = p; O(0x8B00); NM(0x2008, 0, 0); out[i * 2 + 1] = p; O(0x8900); }
			ADDI(2, G[x]); u16 *b = p; O(0xA000); ADDI(2, G[y]); BACK(b, top); for (int i = 0; i < 4; i++) TO(out[i]); return 1;
		}
		if ((t & 3) != x && BYTES(at + 2, 0x40 | x, 0x84, 0xC0 | t * 9, 0x75, 0xF9)) {        /* mov t,[x]; inc x; test t,t; jne */
			REAL(x, 1); u16 *top = p; NM(0x6004, 0, 1); NM(0x2008, 0, 0); u16 *b = p; O(0x8F00); ADDI(1, G[x]); *b |= (top - b - 2) & 255; ADDI(-1, G[x]); return 1;
		}
		if (G8(at + 2) == 0x88 && (m2 >> 3 & 7) == t) {                /* mov t,[x]; mov [y],t or [y+x],t; inc x; (inc y;) test t,t; jne */
			int sum = m2 < 0x40 && y == 4, sib = G8(at + 4), z = sum ? (sib & 7) == x ? sib >> 3 & 7 : sib & 7 : y; if (z == x || !pointer(z) || (t & 3) == x || (t & 3) == z || (sum && sib >= 0x40)) return 0;
			if (sum ? (sib & 7) == x || (sib >> 3 & 7) == x ? BYTES(at + 5, 0x40 | x, 0x84, 0xC0 | t * 9, 0x75, 0xF6) : 0 : m2 < 0x40 && (BYTES(at + 4, 0x40 | x, 0x40 | y, 0x84, 0xC0 | t * 9, 0x75, 0xF6) || BYTES(at + 4, 0x40 | y, 0x40 | x, 0x84, 0xC0 | t * 9, 0x75, 0xF6))) {
				REAL(x, 1); MOV(G[z], 2); if (sum) NM(0x300C, 2, G[x]); NM(0x2009, 2, 6); u16 *top = p; NM(0x6004, 0, 1); NM(0x2008, 0, 0); u16 *out = p; O(0x8900); NM(0x2000, 2, 0); ADDI(1, 2); if (!sum) ADDI(1, G[z]);
				u16 *b = p; O(0xA000); ADDI(1, G[x]); BACK(b, top); TO(out); return 1;
			}
		}
	}
	/* fld [ecx]; fmul factor; fstp double; fld it; fistp i; eax = i, not above 32767 and not below -32768; mov [edx],ax; add edx,ebx; add ecx,4; dec esi; jne */
	if (c == 0xD9 && m == 1 && BYTES(at + 2, 0xD8, 0x0D, -1, -1, -1, -1, 0xDD, 0x5D, -1, 0xDD, 0x45, -1, 0xDB, 0x5D, -1, 0x8B, 0x45, -1, 0x3D, 0xFF, 0x7F, 0, 0, 0x7E, 7, 0xB8, 0xFF, 0x7F, 0, 0, 0xEB, 0x0C, 0x3D, 0, 0x80, 0xFF, 0xFF, 0x7D, 5, 0xB8, 0, 0x80, 0xFF, 0xFF,
		0x66, 0x89, 2, 3, 0xD3, 0x83, 0xC1, 4, 0x4E, 0x75, 0xC7) && G8(at + 10) == G8(at + 13) && G8(at + 16) == G8(at + 19)) { lit(G32(at + 4) & MASK, 0); call(jit_samples); return 1; }
	return 0;
}
int jit_natives; static void native(u32 at) { if (native_(at)) jit_natives++; }
