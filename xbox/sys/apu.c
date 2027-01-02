/* The sound processor of the Xbox (MCPX APU), which DirectSound uses: up to 256 voices, each with its own speed, loudness and loop. The voices
 * are not mixed here: the platform gives each of them to the AICA, which is made for that. What the two DSPs behind them do (echo, Dolby
 * Digital) is left out, they only answer. (c) 2026 Pascal Papara. GPL v3 or later. */
#include <math.h>
#include "krnl.h"
#include "voice.h"
Voice voice[VOICES];
enum { ISTS = 0x1000, IEN = 0x1004, FECTL = 0x1100, FEDECMETH = 0x1300, FEDECPARAM = 0x1304, FETFORCE1 = 0x1504, SECTL = 0x2000, FENADDR = 0x115C, VPVADDR = 0x202C, VPSGEADDR = 0x2030, VPSSLADDR = 0x2034, GPSADDR = 0x2040, GPFADDR = 0x2044, TOP2D = 0x2054, TOP3D = 0x2060, TOPMP = 0x206C };
static u32 reg1[0x400], reg2[0x400]; static u32 *reg(u32 a) { return a < 0x2000 ? &reg1[a >> 2 & 0x3FF] : &reg2[a >> 2 & 0x3FF]; }
#define RG(a) (*reg(a))
static u32 current, before, ssl_page; static u64 last; static u32 part; static u8 gone[VOICES]; static int gone_n, active;
#define AT(v) ((RG(VPVADDR) & 0x03FFFFFF) + (v) * 128u)
static u32 dsp[0x1000];
void apu_reset(void) { for (int i = 0; i < VOICES; i++) if (voice[i].on) voice_stop(i); memset(voice, 0, sizeof voice); memset(reg1, 0, sizeof reg1); memset(reg2, 0, sizeof reg2); memset(gone, 0, sizeof gone); memset(dsp, 0, sizeof dsp); gone_n = active = 0; RG(TOP2D) = RG(TOP3D) = RG(TOPMP) = 0xFFFF; last = real_us(); current = before = 0; }
static void irq(u32 bit) { RG(ISTS) |= bit; cpu.look = 1; }
int apu_irq(void) { return RG(IEN) & 1 && RG(ISTS) & RG(IEN) & ~1u; }
u32 voice_page(u32 l) { u32 t = (RG(VPSGEADDR) & 0x03FFFFFF) + (l >> 12) * 8; return t + 4 > RAM_SIZE ? 0 : (G32(t) & 0x03FFF000) | (l & 4095); }
static u32 gain(u32 v) { static u16 t[256]; if (!t[0]) for (int i = 0; i < 256; i++) t[i] = 256 * powf(10, i * 16 / -1280.f) + .5f; return v >= 0xFFF ? 0 : t[v >> 4]; }      /* 64 steps are one decibel */
static void loud(int n) {
	Voice *v = &voice[n]; u32 a = AT(n), b = G32(a), f = G32(a + 4), x = G32(a + 0x60), y = G32(a + 0x64), z = G32(a + 0x68);
	u32 bin[8] = { b & 31, b >> 5 & 31, b >> 10 & 31, b >> 16 & 31, b >> 21 & 31, b >> 26 & 31, f & 31, f >> 5 & 31 };
	u32 vol[8] = { x >> 4 & 0xFFF, x >> 20, y >> 4 & 0xFFF, y >> 20, z >> 4 & 0xFFF, z >> 20, (x & 15) | (y & 15) << 4 | (z & 15) << 8, (x >> 16 & 15) | (y >> 16 & 15) << 4 | (z >> 16 & 15) << 8 };
	u32 l = 0, r = 0, seen = 0;
	for (int i = 0; i < 8; i++) {
		u32 g = gain(vol[i]), k = bin[i]; if (seen >> k & 1 && v->channels == 1) continue; seen |= 1u << k;
		switch (k) { case 0: case 6: if (g > l) l = g; break; case 1: case 7: if (g > r) r = g; break;              /* in front: straight, or for the crosstalk of 3D sounds */
		case 2: g = g * 181 >> 8; if (g > l) l = g; if (g > r) r = g; break; case 4: case 8: g = g * 181 >> 8; if (g > l) l = g; break; case 5: case 9: g = g * 181 >> 8; if (g > r) r = g; break; }
	}
	v->left = l; v->right = r;
}
static void speed(int n) { voice[n].step = 65536 * exp2f((s16)(G32(AT(n) + 0x7C) >> 16) / 4096.f); }
static void format(int n) {
	Voice *v = &voice[n]; u32 f = G32(AT(n) + 4); int box = f >> 30, size = f >> 28 & 3;
	v->channels = f >> 27 & 1 ? 2 : 1; v->loop = f >> 25 & 1; v->stream = f >> 24 & 1; v->format = box == 2 ? V_ADPCM : box == 0 ? V_U8 : box == 1 ? V_S16 : size == 2 ? V_S24 : V_S32;
}
static void tell(int n, int which) { u32 a = (RG(FENADDR) & 0x03FFFFFF) + 16 * (2 + n * 4 + which); if (a + 16 <= RAM_SIZE && RG(FENADDR)) { G8(a + 15) = 1; irq(1 << 6); } }
static int segment(int n) {                         /* the next piece of a stream; 0: there is none */
	Voice *v = &voice[n];
	for (int tries = 0; tries < 2; tries++) {
		int s = v->ssl; if (v->seg[s] < v->segs[s]) {
			u32 t = (RG(VPSSLADDR) & 0x03FFFFFF) + (v->seg_base[s] + v->seg[s]) * 8, a = G32(t), d = G32(t + 4); u32 samples = d & 0xFFFF, box = d >> 16 & 3, block = (d >> 18 & 31) + 1; (void)block;
			v->format = box == 2 ? V_ADPCM : box == 0 ? V_U8 : box == 1 ? V_S16 : V_S32; v->channels = d >> 23 & 1 ? 2 : 1; v->base = a; v->at = 0; v->to = samples ? samples - 1 : 0; return 1;
		}
		if (!v->segs[s]) return 0;
		v->segs[s] = v->seg[s] = 0; tell(n, s); v->ssl ^= 1;
	}
	return 0;
}
static void off(int n) {
	Voice *v = &voice[n]; u32 a = AT(n); G32(a + 0x54) &= ~(1u << 21); if (!v->on) return;
	v->on = 0; active--; voice_stop(n); tell(n, v->stream ? v->ssl : 0); if (!gone[n]) { gone[n] = 1; gone_n++; }
}
static void start(int n) {
	Voice *v = &voice[n]; u32 a = AT(n); format(n); loud(n); speed(n); if (!v->on) active++; v->on = 1; v->number++; v->rest = 0; v->paused = G32(a + 0x54) >> 18 & 1; if (gone[n]) { gone[n] = 0; gone_n--; }
	v->base = G32(a + 0x20) & 0xFFFFFF; v->from = G32(a + 0x24) & 0xFFFFFF; v->at = G32(a + 0x58) & 0xFFFFFF; v->to = G32(a + 0x5C) & 0xFFFFFF;
	if (verbose > 1) say("voice %d: base %x at %x loop %x to %x format %d x %d%s%s, speed %x, loud %d %d\n", n, v->base, v->at, v->from, v->to, v->format, v->channels, v->loop ? " loop" : "", v->stream ? " stream" : "", v->step, v->left, v->right);
	if (v->stream) { if (segment(n)) voice_start(n); else v->to = v->at = 0; } else voice_start(n);
}
static void unlink_(int n) { (void)n; }
static void pio(u32 m, u32 v) {
	u32 a = AT(current); Voice *o = &voice[current & 255];
#define PART(off, mask) (G32(a + (off)) = (G32(a + (off)) & ~(mask)) | (v & (mask)))
	switch (m) {
	case 0x120: before = v; return;
	case 0x124: { u32 n = v & 0xFFFF, l = before >> 16 & 3; if (n >= VOICES) return; u32 e = AT(n); unlink_(n);
		if (l) { u32 *top = reg(l == 1 ? TOP2D : l == 2 ? TOP3D : TOPMP); G32(e + 0x7C) = (G32(e + 0x7C) & 0xFFFF0000) | (*top & 0xFFFF); *top = n; } else if ((before & 0xFFFF) < VOICES) { u32 b = AT(before & 0xFFFF); G32(e + 0x7C) = (G32(e + 0x7C) & 0xFFFF0000) | (G32(b + 0x7C) & 0xFFFF); G32(b + 0x7C) = (G32(b + 0x7C) & 0xFFFF0000) | n; }
		G32(e + 0x54) |= 1u << 21; start(n); return; }
	case 0x128: if ((v & 0xFFFF) < VOICES) off(v & 0xFFFF); return;
	case 0x12C: if ((v & 0xFFFF) < VOICES) off(v & 0xFFFF); return;
	case 0x140: { u32 n = v & 0xFFFF; if (n >= VOICES) return; u32 e = AT(n); G32(e + 0x54) = (G32(e + 0x54) & ~(1u << 18)) | (v & 1u << 18); if (voice[n].paused != (v >> 18 & 1)) { voice[n].paused = v >> 18 & 1; if (voice[n].on) voice_change(n); } return; }
	case 0x190: ssl_page = v & 0x3FFFC0; return;
	case 0x2F8: current = v & 255; return;
	case 0x300 ... 0x31C: G32(a + m - 0x300) = v; if (o->on) { if (m == 0x300) { loud(current); voice_change(current); } if (m == 0x304 && !o->stream) { format(current); voice_change(current); } } return;
	case 0x320: case 0x35C: { int s = m == 0x35C; o->segs[s] = v & 255; o->seg[s] = 0; o->seg_base[s] = v >> 8; if (!o->segs[!s] && o->segs[s]) o->ssl = s; if (o->on && o->stream && !o->segs[!s] && v & 255 && o->at >= o->to) { if (segment(current)) voice_start(current); } return; }
	case 0x360: case 0x364: case 0x368: G32(a + m - 0x300) = v; if (m == 0x368 && o->on) { loud(current); voice_change(current); } return;
	case 0x36C: case 0x370: case 0x374: case 0x378: G32(a + m - 0x300) = v; return;
	case 0x37C: PART(0x7C, 0xFFFF0000); if (o->on) { speed(current); voice_change(current); } return;
	case 0x3A0: PART(0x20, 0xFFFFFF); if (o->on && !o->stream && o->base != (v & 0xFFFFFF)) { o->base = v & 0xFFFFFF; voice_start(current); } return;
	case 0x3A4: PART(0x24, 0xFFFFFF); if (o->on && !o->stream && o->from != (v & 0xFFFFFF)) { o->from = v & 0xFFFFFF; voice_start(current); } return;
	case 0x3D8: case 0x3A8: PART(0x58, 0xFFFFFF); if (o->on && !o->stream) { o->at = v & 0xFFFFFF; voice_start(current); } return;
	case 0x3DC: case 0x3AC: PART(0x5C, 0xFFFFFF); if (o->on && !o->stream && o->to != (v & 0xFFFFFF)) { o->to = v & 0xFFFFFF; voice_start(current); } return;
	}
	if (m >= 0x600 && m < 0x700) { u32 t = (RG(VPSSLADDR) & 0x03FFFFFF) + ssl_page / 64 * 512 * 0 + (ssl_page + ((m - 0x600) >> 3)) * 8 + (m & 4); if (t + 4 <= RAM_SIZE) G32(t) = v; return; }
	if (verbose > 1) say("apu method %x = %x\n", m, v);
}
static void page_word(u32 table, u32 at, int say_no) { u32 t = RG(table) & 0x03FFFFFF; if (!t || t + 8 > RAM_SIZE) return; u32 p = (G32(t + (at >> 12) * 8) & 0x03FFF000) | (at & 4095); if (p < 0x10000 || p + 4 > RAM_SIZE) return; if (G32(p)) G32(p) = 0; (void)say_no; }
void apu_poll(void) {
	u64 t = real_us(); if (t - last < 1000) return; u64 us = t - last; last = t; if (us > 100000) us = 100000; u32 n = (us * 48 + part) / 1000; part = (us * 48 + part) % 1000;
	page_word(GPSADDR, 0x810, 0);                 /* the DSP has taken the order */
	if (active) voice_mix(n);
	for (int i = 0, left = active; i < VOICES && left > 0; i++) {
		Voice *v = &voice[i]; if (!v->on) continue; left--; if (v->paused) continue;
		if (v->stream && v->at >= v->to) { if (!segment(i)) continue; voice_start(i); }
		u64 k = (u64)v->step * n + v->rest; v->rest = k & 0xFFFF; v->at += k >> 16;
		while (v->at > v->to) {
			u32 over = v->at - v->to - 1;
			if (v->stream) { v->seg[v->ssl]++; u32 rest = v->rest; if (!segment(i)) { v->at = v->to = 0; if (!(G32(AT(i) + 4) >> 23 & 1)) { off(i); } break; } voice_start(i); v->at = over < v->to ? over : v->to; v->rest = rest; if (over > v->to) break; }
			else if (v->loop && v->to >= v->from) { u32 len = v->to - v->from + 1; v->at = v->from + over % len; }
			else { v->at = v->to; off(i); break; }
		}
		u32 a = AT(i); G32(a + 0x58) = (G32(a + 0x58) & 0xFF000000) | (v->at & 0xFFFFFF);
	}
	if (gone_n && RG(FETFORCE1) & 0x8000 && (RG(FECTL) & 0xE0) != 0xE0 && (RG(FECTL) & 0xE0) != 0x80) for (int i = 0; i < VOICES; i++) if (gone[i]) { gone[i] = 0; gone_n--; RG(FECTL) = (RG(FECTL) & ~0xFE0u) | 0xFE0; RG(FEDECMETH) = 0x8000; RG(FEDECPARAM) = i; irq(1 << 4); break; }
}
u32 apu_read(u32 a, int n) {
	(void)n; if (verbose == 3) say("apu? %x\n", a);
	if (a == ISTS) return (RG(ISTS) & ~1u) | apu_irq(); if (a == 0x200C) return (u32)(real_us() * 48 / 1000); if (a == 0x20010) return 0x80;
	if (a < 0x3000) return a < 0x1000 ? 0 : RG(a); if (a >= 0x30000 && a < 0x34000) return dsp[(a - 0x30000) >> 2]; return 0;
}
void apu_write(u32 a, u32 v, int n) {
	if (verbose == 3) say("apu %x = %x\n", a, v); if (n != 4) return;
	if (a == ISTS) { RG(ISTS) &= ~v; return; } if (a == IEN) cpu.look = 1;
	if (a >= 0x1000 && a < 0x3000) RG(a) = v; else if (a >= 0x20000 && a < 0x30000) pio(a - 0x20000, v); else if (a >= 0x30000 && a < 0x34000) dsp[(a - 0x30000) >> 2] = v;
}
