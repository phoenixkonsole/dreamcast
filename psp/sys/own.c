/* Slow places of programs that are known: what they do there is done by this machine. A place is recognized by its address and its code, so
 * nothing happens to a program that only looks like one of these. Quake has a file of its own, quake.c.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include <stddef.h>
#include "psp.h"
#include "native.h"
#define OP_JR_RA 0x03E00008u
#define A(n) cpu.r[4 + (n)]
#define R(n) cpu.r[n]
static void whole(u32 at, void (*f)(void)) { M32(at) = OP_JR_RA; M32(at + 4) = OP_SYSCALL(hle_own(f)); }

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

/* ---- Wild Wheels: it mixes 30 voices and its music (IMA ADPCM) itself, 768 values at a time */
typedef struct { u32 data; s32 length, loop, pos; u32 frac, step; s32 l, r, to_l, to_r, active; } WwVoice;
#define WW_SUM 0x088BE080u
static void h_wheels_voices(void) {
	WwVoice *v = (WwVoice *)AT(cpu.r[22]); s32 *sum = (s32 *)AT(cpu.r[30]); cpu.pc = 0x088106CC;
	for (int i = 0; i < 30; i++, v++) {
		if (!v->active || (v->loop && !(v->l | v->r | v->to_l | v->to_r))) continue; const s16 *d = (const s16 *)AT(v->data); s32 pos = v->pos, last = v->length - 1; u32 frac = v->frac, step = v->step; s32 *o = sum;
		for (int k = 0; k < 768; k += 32) {
			int l = v->l + (v->to_l - v->l) * k / 768, r = v->r + (v->to_r - v->r) * k / 768, n = 32;
			while (n) {
				if (pos >= last) { if (!v->loop) goto over; pos -= last; if (pos >= last) pos = 0; }
				int m = n; if ((s32)((step * n + frac) >> 16) + pos + 1 >= last) m = 1; n -= m;
				do { const s16 *p = d + pos; int a = p[0], x = ((p[1] - a) * (s32)(frac >> 1) >> 15) + a; frac += step; pos += frac >> 16; frac &= 0xFFFF; o[0] += l * x >> 12; o[1] += r * x >> 12; o += 2; } while (--m);
			}
		}
		if (0) over: v->active = 0;
		v->pos = pos; v->frac = frac; v->l = v->to_l; v->r = v->to_r;
	}
}
typedef struct { u32 head, data, pos, frac, pad; s32 l, r, il, ir; s16 was_l, was_r, is_l, is_r; } WwMusic;
static inline int adpcm(int *value, int *index, int b) {
	const s16 *steps = (const s16 *)AT(0x08876528); const s8 *moves = (const s8 *)AT(0x08876520); int s = steps[*index], d = s >> 3; if (b & 1) d += s >> 2; if (b & 2) d += s >> 1; if (b & 4) d += s; int v = *value + (b & 8 ? -d : d), i = *index + moves[b & 7];
	*index = i < 0 ? 0 : i > 88 ? 88 : i; return *value = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}
static void h_wheels_music(void) {
	WwMusic *m = (WwMusic *)AT(cpu.r[16]); s32 *o = (s32 *)AT(cpu.r[30]); u32 step = cpu.r[4], frac = cpu.r[21]; int from = (s32)cpu.r[19], more = *(const s32 *)&cpu.f[0] - from, at = 0; const u32 *head = (const u32 *)AT(m->head); const u8 *data = AT(m->data); u32 pos = m->pos;
	int l0 = m->was_l, l1 = m->is_l, r0 = m->was_r, r1 = m->is_r; int vl = m->l, vr = m->r, il = m->il, ir = m->ir;
	for (int i = 0; i < 768; i++, o += 2, at += more) {
		int f = frac >> 1, v = from + at / 768; o[0] += (((l1 - l0) * f >> 15) + l0) * v >> 12; o[1] += (((r1 - r0) * f >> 15) + r0) * v >> 12; frac += step;
		if (frac >= 65536) { frac -= 65536; if (pos >= head[0]) { const s16 *h = (const s16 *)head; vl = h[8]; vr = h[9]; il = h[10]; ir = h[11]; pos = head[1]; } int b = data[pos++]; l0 = l1; r0 = r1; l1 = adpcm(&vl, &il, b); r1 = adpcm(&vr, &ir, b >> 4); }
	}
	m->was_l = l0; m->is_l = l1; m->was_r = r0; m->is_r = r1; m->l = vl; m->r = vr; m->il = il; m->ir = ir; m->pos = pos; m->frac = frac; cpu.r[21] = frac; cpu.pc = 0x08810490;
}
static void h_wheels_out(void) {
	const s32 *s = (const s32 *)AT(cpu.r[30]); s16 *o = (s16 *)AT(cpu.r[20]); cpu.pc = 0x08810770;
	for (int i = 0; i < 1536; i++) { int v = *s++; if (v > 19000) { v = (v - 19000) / 6 + 19000; if (v > 32767) v = 32767; } else if (v < -19000) { v = (v + 19000) / 6 - 19000; if (v < -32768) v = -32768; } *o++ = v; }
}
/* The corners of a part to where they are on the track; the last one is left to the program, so its registers are as it expects them */
static void h_wheels_places(void) {
	u32 at = M32(R(29) + 260); R(6) = at; u32 n = R(7); if (n < 2) return; n--; const float *m = (const float *)AT(at); const s16 *s = (const s16 *)AT(R(2) + 8); float *o = (float *)AT(R(5)); R(2) += n * 16; R(5) += n * 12; R(7) = 1;
	float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10], p = m[12], q = m[13], r = m[14];
	do { float x = s[0], y = s[1], z = s[2]; s += 8; o[0] = a * x + d * y + g * z + p; o[1] = b * x + e * y + h * z + q; o[2] = c * x + f * y + i * z + r; o += 3; } while (--n);
}
/* beyond which edges of the picture each of them is */
static void h_wheels_edges(void) {
	const float *v = (const float *)AT(R(7)); u16 *o = (u16 *)AT(R(8)), *end = (u16 *)AT(R(10)); const float *c = (const float *)cpu.f, k = c[1], wide = c[22], high = c[21], near = c[20], far = c[3];
	do { float x = v[0] * k, y = v[1] * k, z = v[2], w = z * wide, h = z * high, t = -z * far, ax = x < 0 ? -x : x, ay = y < 0 ? -y : y; v += 3; *o++ = (near < z) | (x < w) << 1 | (-w < x) << 2 | (y < h) << 3 | (-h < y) << 4 | (t < ax || t < ay) << 5; } while (o != end);
	R(7) = (u32)(uintptr_t)v; R(8) = R(10); cpu.pc = 0x088099AC;
}
/* looks for a stretch of the track, and divides 4 times for each place of it */
static void h_wheels_stretch(void) {
	u32 w = M32(0x088C0000 - 24228), list = M32(w + 196); int n = (s32)M32(w + 12), from = (s32)A(0), before = (s32)A(1), behind = (s32)A(2); cpu.r[2] = 0; if (n <= 0) return;
	int i = from - behind + 3, end = from + 8 + before, j = (i - 8) % n; if (j < 0) j += n;
#define KIND(x) M8(list + (x) * 36 + 32)
	for (; i != end; i++) {
		int was = j; if (++j == n) j = 0; if (KIND(j) != 3 || KIND(was) == 3) continue; int k = i - 6, x = j + 1 == n ? 0 : j + 1; while (KIND(x) == 3 && i >= k) { k++; if (++x == n) x = 0; }
		if (from < i - 7 - before || behind + k < from) continue; M32(A(3)) = i - 7; M32(R(8)) = k; cpu.r[2] = 1; return;
	}
#undef KIND
}
static void h_wheels_strips(void) {                 /* all strips of a model behind its first: one command for each, as sceGuSendCommandi() writes it */
	const u16 *n = (const u16 *)AT(R(16)); u32 left = M32(R(21) + 40) - R(22) - 1, gu = M32(0x088BAC70) + 4, to = M32(gu), all = 0, ix = M32(0x0892B444); u32 *w = (u32 *)AT(to); cpu.pc = 0x088095DC;
	if ((s32)left <= 0) return; for (u32 i = 0; i < left; i++) { u32 k = *++n; w[i] = 0x04040000 | k; all += k; }
	M32(gu) = to + left * 4; M32(0x0892B444) = ix + all * 2; M32(0x0892BBD0) += all - left * 2; M32(0x0892BBD4) += all; M32(0x0892BBDC) += left;
}
static void wheels(void) { ge_models = 1; M32(0x088095BC) = OP_SYSCALL(hle_own(h_wheels_strips)); M32(0x088097F0) = OP_SYSCALL(hle_own(h_wheels_places)); M32(0x08809880) = OP_SYSCALL(hle_own(h_wheels_edges)); whole(0x0880CFC0, h_wheels_stretch); M32(0x08810490) = OP_SYSCALL(hle_own(h_wheels_voices)); M32(0x0881034C) = OP_SYSCALL(hle_own(h_wheels_music)); M32(0x088106E8) = OP_SYSCALL(hle_own(h_wheels_out)); }

/* ---- Ragdoll Cannon: the mixer of SDL, and two functions of Chipmunk (Copyright (c) 2007 Scott Lembcke, MIT license), which it calls for each
 * joint and each contact many times for a picture */
static void h_sdl_mix(void) {
	const s16 *s = (const s16 *)AT(A(1)); s16 *d = (s16 *)AT(cpu.r[8]); int v = (s32)A(3), n = A(2) >> 1; cpu.pc = 0x08844F04;
	if (((u32)(uintptr_t)s | (u32)(uintptr_t)d) & 1) { const u8 *a = (const u8 *)s; u8 *b = (u8 *)d; for (; n > 0; n--, a += 2, b += 2) { int x = (s16)((s16)(a[0] | a[1] << 8) * v / 128) + (s16)(b[0] | b[1] << 8); x = x > 32767 ? 32767 : x < -32768 ? -32768 : x; b[0] = x; b[1] = x >> 8; } return; }
	if (v == 128) for (; n > 0; n--) { int x = *s++ + *d; *d++ = x > 32767 ? 32767 : x < -32768 ? -32768 : x; } else if (v) for (; n > 0; n--) { int x = (s16)(*s++ * v / 128) + *d; *d++ = x > 32767 ? 32767 : x < -32768 ? -32768 : x; }
}
typedef struct { float x, y; } V2;
typedef struct { u32 f[3]; float mass, m, inertia; u32 g[2]; V2 v; u32 h[3]; float w; u32 j[4]; V2 bias; float w_bias; } Body;      /* mass, inertia: 1 by them; offsets 12 and 20 */
_Static_assert(offsetof(Body, mass) == 12 && offsetof(Body, inertia) == 20 && offsetof(Body, v) == 32 && offsetof(Body, w) == 52 && offsetof(Body, bias) == 72 && offsetof(Body, w_bias) == 80, "as the program has it");
#define PUSH(b, V, W, r, jx, jy) ((b)->V.x += (b)->mass * (jx), (b)->V.y += (b)->mass * (jy), (b)->W += (b)->inertia * ((r).x * (jy) - (r).y * (jx)))
static void h_joint(void) {
	struct J { u32 k; u32 a, b; u32 p[7]; V2 r1, r2, k1, k2, acc; float most; V2 bias; } *j = AT(A(0)); Body *a = AT(j->a), *b = AT(j->b); V2 r1 = j->r1, r2 = j->r2;
	float x = j->bias.x - ((b->v.x - b->w * r2.y) - (a->v.x - a->w * r1.y)), y = j->bias.y - ((b->v.y + b->w * r2.x) - (a->v.y + a->w * r1.x));
	float ox = j->acc.x, oy = j->acc.y, nx = ox + (x * j->k1.x + y * j->k1.y), ny = oy + (x * j->k2.x + y * j->k2.y);
	if (j->most * j->most < nx * nx + ny * ny) { cpu.r[29] -= 256; M32(cpu.r[29] + 232) = cpu.r[16]; cpu.pc = 0x088B1588; return; }
	j->acc.x = nx; j->acc.y = ny; nx -= ox; ny -= oy; PUSH(a, v, w, r1, -nx, -ny); PUSH(b, v, w, r2, nx, ny);
}
static void h_contacts(void) {
	struct Hit { u32 p[2]; V2 n; float deep; V2 r1, r2; float nmass, tmass, bounce, jn, jt, jbias, bias; u32 h; } *h; _Static_assert(sizeof *h == 68, "as the program has it");
	u32 *arb = AT(A(0)); int n = (s32)arb[0]; if (n <= 0) return; h = AT(arb[1]); Body *a = AT(M32(arb[2] + 4)), *b = AT(M32(arb[3] + 4)); float u = ((float *)arb)[4], sx = ((float *)arb)[5], sy = ((float *)arb)[6], e = cpu.f[12];
	for (; n > 0; n--, h++) {
		V2 N = h->n, r1 = h->r1, r2 = h->r2; float x = (b->bias.x - b->w_bias * r2.y) - (a->bias.x - a->w_bias * r1.y), y = (b->bias.y + b->w_bias * r2.x) - (a->bias.y + a->w_bias * r1.x);
		float o = h->jbias, j = (h->bias - (x * N.x + y * N.y)) * h->nmass + o; if (!(j >= 0)) j = 0; h->jbias = j; j -= o; float jx = N.x * j, jy = N.y * j; PUSH(a, bias, w_bias, r1, -jx, -jy); PUSH(b, bias, w_bias, r2, jx, jy);
		x = (b->v.x - b->w * r2.y) - (a->v.x - a->w * r1.y); y = (b->v.y + b->w * r2.x) - (a->v.y + a->w * r1.x);
		o = h->jn; j = o - (x * N.x + y * N.y + h->bounce * e) * h->nmass; if (!(j >= 0)) j = 0; h->jn = j; float most = j * u; j -= o;
		float t0 = h->jt, t = t0 - ((x + sx) * -N.y + (y + sy) * N.x) * h->tmass; if (t < -most) t = -most; if (t > most) t = most; h->jt = t; t -= t0;
		jx = N.x * j - N.y * t; jy = N.y * j + N.x * t; PUSH(a, v, w, r1, -jx, -jy); PUSH(b, v, w, r2, jx, jy);
	}
}
static void ragdoll(void) { M32(0x08844E84) = OP_SYSCALL(hle_own(h_sdl_mix)); whole(0x088B1580, h_joint); whole(0x088B3470, h_contacts); }

/* ---- Neon Snake: 8 effects are added to the music, and the music is brought to 44100 values a second */
static void h_snake_mix(void) {
	s16 *o = (s16 *)AT(A(0)); int n = (s32)(cpu.r[12] - A(0)) >> 2; u32 *v = (u32 *)AT(0x0889AB0C); static s32 sum[2048]; cpu.pc = 0x0880A040; if (n > 2048) n = 2048; int any = 0;
	for (int i = 0; i < 8; i++, v += 3) { if (!v[0]) continue; if (!any) { memset(sum, 0, n * 4); any = 1; } const s16 *s = (const s16 *)AT(v[0]) + v[2]; int m = (s32)(v[1] - v[2]); if (m < 1) m = 1; if (m > n) m = n; for (int k = 0; k < m; k++) sum[k] += s[k]; v[2] += m; if ((s32)v[2] >= (s32)v[1]) v[0] = 0; }
	if (any) for (int k = 0; k < n; k++, o += 2) { int x = sum[k] * 200 >> 8, l = o[0] + x, r = o[1] + x; o[0] = l > 32767 ? 32767 : l < -32768 ? -32768 : l; o[1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r; }
}
#define SN(o) M32(0x08900000 - (o))
static void h_snake_rate(void) {                    /* as long as nothing but the next value of this piece is wanted */
	u32 sp = cpu.r[29]; cpu.r[2] = M32(sp + 36); cpu.pc = 0x0880D448; union { u32 w; float f; } vol = { SN(20972) }; float want = !SN(20992) ? 0 : SN(20996) ? 0.3f : 1.0f; if ((s32)A(0) >= 0 || vol.f != want) return;
	u32 at = SN(20964), step = SN(20968), count = SN(20956); int two = SN(20960) == 2, i = (s32)M32(sp + 48), n = (s32)M32(sp + 68); s16 *o = (s16 *)AT(cpu.r[21]), *o0 = o; const s16 *b = (const s16 *)AT(0x08900000 - 20952); int v = (int)(vol.f * 0.6f * 4096 + 0.5f); if (count < 2 || at >> 16 >= count - 1) return;
	while (i < n - 1 && at >> 16 < count - 1) { int f = (at & 65535) >> 1, k = at >> 16; if (two) { const s16 *p = b + k * 2; o[0] = (((p[2] - p[0]) * f >> 15) + p[0]) * v >> 12; o[1] = (((p[3] - p[1]) * f >> 15) + p[1]) * v >> 12; } else { const s16 *p = b + k; o[0] = o[1] = (((p[1] - p[0]) * f >> 15) + p[0]) * v >> 12; } o += 2; i++; at += step; }
	SN(20964) = at; M32(sp + 48) = i; cpu.r[21] += (o - o0) * 2;
}
/* The music is an mp3, and its last two steps are most of the work. First: the 32 bands of each of the 18 moments */
static void h_snake_bands(void) {
	const float *sec = (const float *)AT((R(10) + 5012)), *c = (const float *)cpu.f; const u32 fr = R(9), to = R(11); const float c4 = c[4], c5 = c[5], c12 = c[12];
	for (u32 g = fr; g != to; g += 2304) for (u32 col = g - 72; col != g; col += 4) {
		float *y = (float *)AT((col - 2016)), t[4][8], *x = t[0]; const float *q = sec;
		for (int i = 0; i < 8; i++, x++, q += 3) { float x0 = y[i * 18], x1 = y[(15 - i) * 18], x2 = y[(16 + i) * 18], x3 = y[(31 - i) * 18], t0 = x0 + x3, t1 = x1 + x2, t2 = (x1 - x2) * q[0], t3 = (x0 - x3) * q[1]; x[0] = t0 + t1; x[8] = (t0 - t1) * q[2]; x[16] = t3 + t2; x[24] = (t3 - t2) * q[2]; }
		x = t[0]; for (int i = 0; i < 4; i++, x += 8) {
			float a = x[0] - x[7], b = x[0] + x[7], d = x[1] - x[6], e = x[1] + x[6], f = x[2] - x[5], h = x[2] + x[5], k = x[3] - x[4], l = x[3] + x[4], m = a + d, n, o, p;
			k = f + k - m * c5; d = (d + f) * c4; n = b - l; b += l; o = ((e - h) + n) * c4; e += h; f = k * c12 + m; p = a - d; a += d; k -= f * c5;
			x[0] = b + e; x[4] = (b - e) * c4; x[1] = (f + a) * c[11]; x[7] = (a - f) * c[6]; x[2] = (n + o) * c[10]; x[6] = (n - o) * c[7]; x[3] = (p - k) * c[9]; x[5] = (k + p) * c[8];
		}
		for (int i = 0; i < 7; i++, y += 72) { float s = t[3][i] + t[3][i + 1]; y[0] = t[0][i]; y[18] = t[2][i] + s; y[36] = t[1][i] + t[1][i + 1]; y[54] = t[2][i + 1] + s; }
		y[0] = t[0][7]; y[18] = t[2][7] + t[3][7]; y[36] = t[1][7]; y[54] = t[3][7];
	}
	u32 a = R(17) + 2304, e = M32(R(29) + 16516); memcpy(AT(R(29) + 7708), AT(a), e - a); cpu.pc = 0x0880BDEC;
}
/* Second: from the bands to samples, 8 of them with 64 products each at a time */
static inline s16 sample_of(float x) { if (x >= 32766.5f) return 32767; if (x <= -32767.5f) return -32768; int i = (int)(x + .5f); return i - (i < 0); }
static void h_snake_window(void) {
	const u32 sp = R(29); const float *w = (const float *)AT(R(5)), *end = (const float *)AT(M32(sp + 16424)), *p13 = (const float *)AT(R(13)), *p12 = (const float *)AT(R(12)), *p11 = (const float *)AT(R(11)), *p10 = (const float *)AT(R(10)); float *z = (float *)AT(R(8)); const char *v = (const char *)AT(R(7));
	s16 *o[8] = { (s16 *)AT(R(17)), (s16 *)AT(R(16)), (s16 *)AT(R(20)), (s16 *)AT(R(19)), (s16 *)AT(M32(sp + 16392)), (s16 *)AT(R(25)), (s16 *)AT(M32(sp + 16396)), (s16 *)AT(R(18)) }; const int up = (int)R(15) / 2, down = (int)R(14) / 2;
	for (; w != end; z -= 4, v -= 16, p13 += 18, p12 += 18, p11 -= 18, p10 -= 18) {
		z[62] = p13[0]; z[63] = p12[0]; z[64] = p13[1]; z[65] = p12[1]; z[126] = p11[1]; z[127] = p10[1]; z[0] = p11[0]; z[1] = p10[0];
		float a0 = 0, a1 = 0, a2 = 0, a3 = 0, b0 = 0, b1 = 0, b2 = 0, b3 = 0; const float *h = (const float *)(v + 3840), *l = (const float *)v;
		for (int k = 0; k < 4; k++) {
			float p = w[0], q = w[1], x, y;
#define TAP(i, op) x = h[i]; y = l[i]; a##i += q * x; b##i op p * x; a##i += p * y;
			TAP(0, +=) b0 -= q * y; TAP(1, +=) b1 -= q * y; TAP(2, +=) b2 -= q * y; TAP(3, +=) b3 -= q * y; h -= 64; l += 64; p = w[2]; q = w[3]; w += 4;
			TAP(0, -=) b0 += q * y; TAP(1, -=) b1 += q * y; TAP(2, -=) b2 += q * y; TAP(3, -=) b3 += q * y; h -= 64; l += 64;
#undef TAP
		}
		*o[0] = sample_of(a0); *o[1] = sample_of(a1); *o[2] = sample_of(a2); *o[3] = sample_of(a3); *o[4] = sample_of(b0); *o[5] = sample_of(b1); *o[6] = sample_of(b2); *o[7] = sample_of(b3);
		o[0] += down; o[1] += down; o[2] += down; o[3] += down; o[4] += up; o[5] += up; o[6] += up; o[7] += up;
	}
	cpu.pc = 0x0880C5A4;
}
static void snake(void) { M32(0x0880BBA4) = OP_SYSCALL(hle_own(h_snake_bands)); M32(0x0880C018) = OP_SYSCALL(hle_own(h_snake_window)); M32(0x08809FA8) = OP_SYSCALL(hle_own(h_snake_mix)); M32(0x0880D444) = OP_SYSCALL(hle_own(h_snake_rate)); }

static void doll(void) { lua_here(); }

/* ---- Duke Nukem 3D: the lines of its walls, floors and pictures, and the loops of its sound. The call stands at the head of a loop and does all of it */
static void h_duke_wall(void) {                     /* a texture downwards */
	u32 x = R(7), step = R(4); const int sh = R(10) & 31, row = (int)R(3); int n = (int)R(6) + 1; const u8 *t = AT(R(8)), *pal = AT(R(5)); u8 *d = AT(R(9)); cpu.pc = 0x08804424; R(6) = ~0u;
	if (n & 1) { *d = pal[t[x >> sh]]; d += row; x += step; n--; }
	for (; n > 0; n -= 2) { u32 a = t[x >> sh]; x += step; u32 b = t[x >> sh]; x += step; a = pal[a]; *d = a; d += row; b = pal[b]; *d = b; d += row; }
}
static void h_duke_wall_holes(void) {
	u32 x = R(7), step = R(4); const int sh = R(10) & 31, row = (int)R(3); int n = (int)R(6) + 1; const u8 *t = AT(R(8)), *pal = AT(R(5)); u8 *d = AT(R(9)); cpu.pc = 0x08804494; R(6) = ~0u;
	do { u32 a = t[x >> sh]; x += step; if (a != 255) *d = pal[a]; d += row; } while (--n);
}
static void h_duke_floor(void) {                    /* from right to left, with sides of 2^n */
	u32 x = R(7), y = R(8), dx = R(5), dy = R(10); const int a = R(14) & 31, b = R(12) & 31, c = R(13) & 31; const u8 *t = AT(R(11)), *pal = AT(R(6)); u8 *d = (u8 *)AT(R(9)) + 1; int n = (int)R(4) + 1; cpu.pc = 0x08804394; R(4) = ~0u;
	do { u32 v = t[(y >> a << b) + (x >> c)]; y -= dy; x -= dx; *--d = pal[v]; } while (--n);
}
static void h_duke_slab(void) {                     /* a turned picture */
	s32 y = (s32)R(4), x = (s32)R(5), dy = (s32)R(11), dx = (s32)R(10), w = (s32)R(13); const u8 *t = AT(R(7)), *pal = AT(R(12)); u8 *d = AT(R(8)); const int row = (int)R(9); int n = (int)R(6) - 1; cpu.pc = 0x08804854; R(6) = 1;
	do { u32 v = t[(y >> 16) * w + (x >> 16)]; y += dy; x += dx; *d = pal[v]; d += row; } while (--n);
}
static void h_duke_slab_holes(void) {
	s32 y = (s32)R(4), x = (s32)R(5), dy = (s32)R(13), dx = (s32)R(10), w = (s32)R(12); const u8 *t = AT(R(7)), *pal = AT(R(11)); u8 *d = AT(R(8)); const int row = (int)R(9); int n = (int)R(6) - 1; cpu.pc = 0x08804904; R(6) = 1;
	do { u32 v = t[(y >> 16) * w + (x >> 16)]; y += dy; x += dx; if (v != 255) *d = pal[v]; d += row; } while (--n);
}
static void duke_sum(const s16 *s, s32 *d, int n, int l, int r) { do { int v = *s++; d[0] += v * l; d[1] += v * r; d += 2; } while (--n); }
static void h_duke_sum(void) { duke_sum(AT(R(7)), AT(R(6)), (int)R(16), (int)R(10), (int)R(9)); cpu.pc = 0x088CB2C0; }
static void h_duke_sum_all(void) { int n = (int)R(8); duke_sum(AT(R(20)), AT(R(18)), n, (int)R(7), (int)R(9)); R(20) += n * 2; R(18) += n * 8; cpu.pc = 0x088CB120; }
static void duke_rate(u32 pos, u32 to, u32 from, int step, int n) {       /* another rate, with values between two */
	int p = (int)pos; const s16 *s = (const s16 *)AT(from); s16 *d = (s16 *)AT(to); do { const s16 *a = s + (p >> 12); int v = a[0], k = p & 4095; p += step; *d++ = (((a[1] - v) * k) >> 12) + v; } while (--n);
}
static void h_duke_rate_a(void) { duke_rate(R(6), R(7), R(12), (int)R(9), (int)R(10)); R(8) = R(10); cpu.pc = 0x088CD3B0; }
static void h_duke_rate_b(void) { duke_rate(R(11), R(12), R(17), (int)R(9), (int)R(7)); R(13) = R(7); cpu.pc = 0x088CD53C; }
static void h_duke_rate_c(void) { duke_rate(R(7), R(8), R(18), (int)R(6), (int)R(10)); R(9) = R(10); cpu.pc = 0x088CD620; }
static void h_duke_rate_d(void) { duke_rate(R(7), R(8), R(18), (int)R(6), (int)R(10)); R(9) = R(10); cpu.pc = 0x088CD6E8; }
static void h_duke_end(void) { const s32 *s = (const s32 *)AT(R(5)); s16 *d = (s16 *)AT(R(4)); int n = (int)R(6); do { int v = *s++ >> 13; if (v != (s16)v) v = v < 0 ? -32768 : 32767; *d++ = v; } while (--n); cpu.pc = 0x088CB710; }
static void h_duke_effects(void) {                  /* 8 bits to 16 with a table for each side, added to what is there */
	s16 *d = (s16 *)AT(R(8)); int right = (int)M32(0x08F30A64) / 2, on = (int)M32(0x088F8F1C) / 2, n = (int)R(7); const s16 *l = (const s16 *)AT(R(25)), *r = (const s16 *)AT(R(24)); const u8 *s = AT(R(6)); u32 x = R(10), dx = R(12);
	do { int i = s[x >> 16], a = d[0] + l[i], b; x += dx; if (a != (s16)a) a = a < 0 ? -32768 : 32767; b = d[right] + r[i]; if (b != (s16)b) b = b < 0 ? -32768 : 32767; d[0] = a; d[right] = b; d += on; R(8) += on * 2; } while (--n);
	cpu.pc = 0x088C3654;
}
static void duke(void) {
	static const struct { u32 at; void (*f)(void); } to[] = { { 0x088043FC, h_duke_wall }, { 0x08804464, h_duke_wall_holes }, { 0x0880435C, h_duke_floor }, { 0x08804818, h_duke_slab }, { 0x088048C0, h_duke_slab_holes }, { 0x088CB284, h_duke_sum }, { 0x088CB0E4, h_duke_sum_all },
		{ 0x088CD370, h_duke_rate_a }, { 0x088CD4FC, h_duke_rate_b }, { 0x088CD5E0, h_duke_rate_c }, { 0x088CD6A8, h_duke_rate_d }, { 0x088CB6EC, h_duke_end }, { 0x088C35AC, h_duke_effects } };
	for (unsigned i = 0; i < sizeof to / sizeof *to; i++) M32(to[i].at) = OP_SYSCALL(hle_own(to[i].f));
}

/* ---- ThrottleX: its music comes from MikMod with echoes, its voices are added by a loop of its own */
static void h_throttle_echo(void) {                 /* eight echoes, and the sound gets them */
	const u32 sp = R(29); const int part = (int)R(25); u32 n = R(24), end = M32(sp + 48); s32 *o = (s32 *)AT(R(21)), *b[8]; int size[4], at[4] = { (int)R(30), (int)R(23), (int)R(22), (int)R(15) };
	static const u8 left[4] = { 28, 24, 20, 16 }; for (int i = 0; i < 4; i++) { b[i] = (s32 *)AT(M32(sp + left[i])); b[i + 4] = (s32 *)AT(M32(sp + 12 - i * 4)); size[i] = (int)M32(sp + 44 - i * 4); if (size[i] < 1) return; }
#define ECHO(x) ((x) * part / 128)
	do {
		int l = o[0] >> 3, r = o[1] >> 3; n++; for (int i = 0; i < 4; i++) { s32 *p = b[i] + at[i]; *p = l + ECHO(*p); }
		b[4][at[0]] = r + ECHO(b[4][at[0]]); b[5][at[1]] = r + ECHO(b[6][at[1]]); b[6][at[2]] = r + ECHO(b[7][at[2]]); b[7][at[3]] = r + ECHO(b[7][at[3]]);      /* as it is there */
		for (int i = 0; i < 4; i++) if (++at[i] >= size[i]) at[i] = 0;
		o[0] += b[0][at[0]] - b[1][at[1]] + b[2][at[2]] - b[3][at[3]]; o[1] += b[4][at[0]] - b[5][at[1]] + b[6][at[2]] - b[7][at[3]]; o += 2;
	} while (n != end);
#undef ECHO
	R(24) = n; cpu.pc = 0x089AED78;
}
static void h_throttle_add(void) {                  /* one voice to both sides, 4 values at a time */
	s32 *d = (s32 *)AT(R(11)); u32 at = R(8), step = R(15); const s8 *s = (const s8 *)AT(R(16)); const s32 *l = (const s32 *)AT(R(12)), *r = (const s32 *)AT(R(13)); int n = (int)(R(20) - R(14)) * 4;
	R(11) += n * 8; R(14) = R(20); for (int i = 0; i < n; i++) { u32 v = (u8)s[(s32)at >> 11]; at += step; d[0] += l[v]; d[1] += r[v]; d += 2; } R(8) = at; cpu.pc = 0x089AF92C;
}
typedef struct { u32 mono, pad, length, pad2, step, at, part, pad3, data; } TxVoice;
static void h_throttle_voices(void) {
	s16 *o = (s16 *)AT(A(0)); int n = (int)A(1); M32(0x08E12050) = A(0); static s32 sum[256];
	for (; n > 0; n -= 128) {
		int c = n > 128 ? 128 : n; memset(sum, 0, c * 8);
		for (int i = 0; i < 16; i++) {
			if (!M32(0x08E12010 + i * 4)) continue; TxVoice *v = (TxVoice *)AT(0x08E11DD0 + i * 36); const s16 *d = (const s16 *)AT(v->data); u32 at = v->at, part = v->part, step = v->step, length = v->length, mono = v->mono == 1; s32 *p = sum;
			for (int k = 0; k < c; k++, p += 2) { part += step; at += part >> 16; part &= 65535; if (at >= length) { M32(0x08E12010 + i * 4) = 0; break; } if (mono) { int x = d[at]; p[0] += x; p[1] += x; } else { p[0] += d[at * 2]; p[1] += d[at * 2 + 1]; } } v->at = at; v->part = part;
		}
		const s32 *p = sum; for (int k = 0; k < c * 2; k++) { int x = *p++; if (x != (s16)x) x = x < 0 ? -32768 : 32767; *o++ = x; }
	}
}
static void throttle(void) { M32(0x089AEADC) = OP_SYSCALL(hle_own(h_throttle_echo)); M32(0x089AF834) = OP_SYSCALL(hle_own(h_throttle_add)); whole(0x08900768, h_throttle_voices); }

/* Not for speed. Its font has a pound sign, and this loop takes the signs of a text as signed: what belongs to number 163 is written 93 bytes before
 * the table, into what lies there. When Lua looks at that next, the program is lost */
static void flyer(void) { M32(0x08807BE4) = 0x92820000; }       /* lbu for lb */

static const struct { const char *name; void (*f)(void); struct { u32 at, n, sum; } look[3]; } known[] = {
	{ "OpenTyrian", tyrian, { { 0x08811374, 86, 0x54688a06 }, { 0x0882F99C, 54, 0xb6937bfe }, { 0x08811694, 280, 0x43ec08c5 } } },
	{ "The Eye of Typhoon", typhoon, { { 0x08963980, 60, 0x63ac45fd }, { 0x08964BC4, 150, 0x20c6b3a0 }, { 0x089638F0, 36, 0x3377d5a5 } } },
	{ "Wild Wheels", wheels, { { 0x088100F8, 450, 0x28f458d6 }, { 0x0880FF70, 108, 0x1615514e }, { 0x088097F0, 3656, 0x6408daf7 } } },
	{ "Ragdoll Cannon", ragdoll, { { 0x08844E84, 33, 0x3a74eaab }, { 0x088B1580, 314, 0x6786bbe5 }, { 0x088B3470, 558, 0x65187f4f } } },
	{ "Neon Snake", snake, { { 0x08809F80, 50, 0xa90538c0 }, { 0x0880D2FC, 400, 0x4b6c0f17 }, { 0x0880BB38, 720, 0x18e26957 } } },
	{ "Duke Nukem 3D", duke, { { 0x08804300, 568, 0x30a8bd6f }, { 0x088CB040, 440, 0x6a1798e8 }, { 0x088CD2C0, 360, 0x5b037084 } } },
	{ "ThrottleX", throttle, { { 0x08900768, 93, 0xb3a6cbd5 }, { 0x089AEA80, 200, 0xd9abe667 }, { 0x089AF540, 252, 0x8a1f9c6f } } },
	{ "Flyer", flyer, { { 0x08807BA8, 120, 0xb236e5bb }, { 0x08807EA8, 90, 0xa3b555d4 }, { 0x08829C38, 30, 0xc6c8aa31 } } },
	{ "Midnight Doll", doll, { { 0x08823178, 1340, 0x86e25f33 }, { 0x0881FE80, 72, 0x53176994 }, { 0x08810268, 210, 0x4419fffe } } },
};
void own_look(u32 from, u32 to) {
	for (unsigned i = 0; i < sizeof known / sizeof *known; i++) {
		int ok = 1; for (int j = 0; j < 3 && ok; j++) { u32 at = known[i].look[j].at, n = known[i].look[j].n; ok = at >= from && at + n * 4 <= to && native_sum(at, n) == known[i].look[j].sum; }
		if (ok) { known[i].f(); say("%s: some of its work is done by this machine", known[i].name); return; }
	}
}
