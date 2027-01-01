/* The signal processor: not its instructions, but what its known programs do: the mixers of ASND and AESND, the two sound libraries of
 * homebrew. Others get the answers that let a program go on, without sound. (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "gc.h"
#include "gx.h"
int aram_read(u32 at); void dsp_raise(void);
enum { U_BOOT, U_ASND, U_AESND, U_OTHER };
static struct { int ucode; u32 from, code, len; int have, want, data; u32 mail[8]; int mails; u32 pb; int irq, fresh; int late; } d;
static s32 mix[1024 * 2]; static int mix_n;
static void say(u32 v, int irq) { if (d.mails < 8) d.mail[d.mails++] = v; if (irq) { d.irq = 1; ev_set(EV_DSP, NOW() + 4000); } }
static void no_voices(void); void dsp_reset(void) { no_voices(); memset(&d, 0, sizeof d); d.fresh = 1; }
void dsp_goes(void) { if (d.fresh) { d.fresh = 0; say(0x8071FEED, 0); } }        /* no longer halted: its ROM reports */
u32 dsp_mail_from(int take) { u32 v = d.mails ? d.mail[0] : d.from & 0x7FFFFFFF; if (take && d.mails) { d.from = v; memmove(d.mail, d.mail + 1, (--d.mails) * 4); } return v; }
int dsp_mail_waits(void) { return 0; }
void dsp_poke(void) { if (d.ucode) say(0xDCD10002, 1); }        /* another task wants to run */
int dsp_event(void) { int i = d.irq; d.irq = 0; return i; }

static s16 s16_at(u32 a) { return a < RAM_SIZE - 1 ? (s16)RAM16(a & ~1u) : 0; }
static inline s16 sample(u32 a, int bits16) { return bits16 ? s16_at(a) : a < RAM_SIZE ? (s16)(RAM8(a) << 8) : 0; }
static s16 clip16(s32 v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static void mix_out(u32 to, int n) { if (to >= RAM_SIZE - n * 4) return; for (int i = 0; i < n; i++) RAM32(to + i * 4) = (u32)(u16)clip16(mix[i * 2]) << 16 | (u16)clip16(mix[i * 2 + 1]); }

/* ASND: 1024 samples at a time, right before left. A voice has two pieces of memory, the second follows the first */
/* Most sounds of games are short and complete: those are voices of the sound chip, and here only the time goes on. Which voice it is nobody
 * says, but where it has to be by now. Pieces that follow each other are a stream, and streams are mixed */
static struct Own { u32 end, flags, at, count, freq, vol; int v, on, seen; } own[16]; static u32 streams[8]; static int nstreams;
#define KIND(flags, freq) ((flags) << 24 ^ (flags) >> 16 ^ (freq) << 4)
static void not_heard(void) { for (int i = 0; i < 16; i++) { if (own[i].on && !own[i].seen) { voice_stop(own[i].v); own[i].on = 0; } own[i].seen = 0; } }
static struct Own *own_voice(u32 at, u32 end, u32 flags, u32 freq, u32 count, u32 vol, u32 at2, u32 end2, int fresh) {
	const int loop = flags >> 8 & 1, more = at2 && !loop, step = flags >> 16; struct Own *e = NULL, *room = NULL;
	for (int i = 0; i < 16; i++) { if (!own[i].on) room = &own[i]; else if (!own[i].seen && own[i].at == at && own[i].end == end && own[i].count == count && own[i].flags == flags) { e = &own[i]; break; } }
	if (more) { u32 k = KIND(flags, freq); int i = 0; while (i < 8 && streams[i] != k) i++; if (i == 8) streams[nstreams++ & 7] = k; if (e) { voice_stop(e->v); e->on = 0; } return NULL; }
	if (e) { if (e->freq != freq || e->vol != vol) { voice_change(e->v, freq, vol & 0xFFFF, vol >> 16); e->freq = freq; e->vol = vol; } else voice_on(e->v); return e; }
	if (!fresh || !room || flags & 2 || !step || end <= at || (loop && (at2 != at || end2 != end)) || end > RAM_SIZE || freq < 200 || freq > 144000) return NULL;
	for (int i = 0; i < 8; i++) if (streams[i] == KIND(flags, freq)) return NULL;
	int v = voice_start(at, end - at, (flags & 1) | (flags >> 1 & 2), loop, freq, vol & 0xFFFF, vol >> 16); if (v < 0) return NULL;
	*room = (struct Own){ end, flags, at, count, freq, vol, v, 1, 0 }; return room;
}
static void asnd_voice(int first) {
	if (first) not_heard();
	u32 p = d.pb; if (p >= RAM_SIZE - 64) return; u32 *w = &RAM32(p); if (first) memset(mix, 0, sizeof mix); mix_n = 1024;
	u32 delay = w[1], flags = w[2], at = w[3], end = w[4], freq = w[5], count = w[7]; int r = (s16)(w[6] >> 16), l = (s16)w[6], vl = w[8] >> 16, vr = w[8] & 0xFFFF, step = flags >> 16, kind = flags & 7, i = 0;
	if (flags & 0x200) return;
	u32 at2 = w[9], end2 = w[10];
#define NEXT_PIECE() do { w[12] = at = at2; end = end2; vl = w[11] >> 16; vr = w[11] & 0xFFFF; w[8] = w[11]; if (!(flags & 0x100)) at2 = end2 = 0; } while (0)
	if (!at) { NEXT_PIECE(); if (!at) goto done; }
	struct Own *e = delay ? NULL : own_voice(at, end, flags, freq, count, (u32)vr << 16 | (vl & 0xFFFF), at2, end2, !count && !l && !r);
	if (e) {
		u32 t = count + freq * 1024; count = t % 48000; at += t / 48000 * step; l = r = 0; if (at >= end) { u32 over = at - end; NEXT_PIECE(); if (at) at += over; if (at >= end) at = at2; }
		e->seen = 1; e->at = at; e->count = count; if (!at) e->on = 0; goto done;
	}
	if (delay) { u32 k = delay < 1024 ? delay : 1024; delay -= k; i = k; if (k) l = r = 0; }
	for (; i < 1024; i++) {
		mix[i * 2] += r; mix[i * 2 + 1] += l; count += freq; if (count < 48000) continue;
		while (count >= 48000) { count -= 48000; if (at && count >= 48000) at += step; }
		if (at && at >= end) NEXT_PIECE();
		if (!at) { l = r = 0; continue; }
		int two = kind >> 1 & 1, wide = kind & 1, a = sample(at, wide), b = two ? sample(at + 1 + wide, wide) : a;
		if (kind & 4) { if (wide) a = (s16)__builtin_bswap16(a), b = (s16)__builtin_bswap16(b); else a = (s16)(a ^ 0x8000), b = (s16)(b ^ 0x8000); }
		l = (s16)(a * vl >> 8); r = (s16)(b * vr >> 8); at += step;
	}
done:
	w[1] = delay; w[3] = at; w[4] = end; w[6] = (u32)(u16)r << 16 | (u16)l; w[7] = count; w[9] = at2; w[10] = end2;
}
static void no_voices(void) { for (int i = 0; i < 16; i++) { if (own[i].on) voice_stop(own[i].v); own[i].on = 0; } }
/* AESND: 96 samples at a time, sounds come through the memory of the signal processor */
#define H(i) RAM16(p + (i) * 2)
#define W(i) ((u32)H(i) << 16 | H((i) + 1))
#define SETW(i, v) do { u32 v_ = (v); H(i) = v_ >> 16; H((i) + 1) = v_; } while (0)
static void aesnd_voice(int first) {
	u32 p = d.pb; if (p >= RAM_SIZE - 64) return; if (first) memset(mix, 0, sizeof mix); mix_n = 96;
	u32 flags = W(20), start = W(2), end = W(4), at = W(6), step = W(11), frac = H(13), delay = W(18); int l = (s16)H(14), r = (s16)H(15), vl = H(16), vr = H(17), wide = flags >> 1 & 1, two = flags & 1, uns = flags >> 2 & 1, i = 0;
	if (!(flags & 8) && flags >> 30 & 1 && start) {
		for (; i < 96 && delay; i++) delay--;
#define TAKE(v) do { u32 x_; if (wide) { u32 a_ = at * 2; x_ = (u32)aram_read(a_) << 8 | aram_read(a_ + 1); } else x_ = (u32)aram_read(at) << 8; if (uns) x_ ^= 0x8000; v = (s16)x_; if (++at > end) at = start; } while (0)
		for (; i < 96; i++) {
			mix[i * 2] += r; mix[i * 2 + 1] += l; frac += step; u32 k = frac >> 16; frac &= 0xFFFF; if (!k) continue;
			int a = 0, b = 0; while (k--) { TAKE(a); if (two) TAKE(b); else b = a; }
			l = a * vl >> 8; r = b * vr >> 8;
		}
		SETW(6, at); H(13) = frac; H(14) = l; H(15) = r; SETW(18, delay);
	}
	SETW(20, flags | 0x100000);
}
static void known_program(void) {                   /* which one is it? */
	d.ucode = U_OTHER; u32 a = PHYS(d.code), n = d.len ? d.len : 4096; if (a >= RAM_SIZE - 16) return; if (n > 8192) n = 8192; if (n > RAM_SIZE - a) n = RAM_SIZE - a;
	for (u32 i = 0; i + 2 < n; i += 2) { u32 w = RAM16(a + i); if (w == 0xFACE) { d.ucode = U_AESND; break; } if (w == 0xBB80) { d.ucode = U_ASND; break; } }
	d.late = 0; for (u32 i = 0; i + 4 < n; i += 2) if ((RAM16(a + i) | 0x100) == 0x0380 && RAM16(a + i + 2) == 0x0200) d.late = 1;        /* the newer AESND knows one command more and says differently that it is done */
	d.data = 0; say(0xDCD10000, 1);
}
void dsp_mail(u32 v) {
	if (d.ucode == U_BOOT) {                        /* the loader in its ROM: pairs of a command and a value */
		if (!d.have) { d.want = v & 0xFFFF; d.have = 1; return; } d.have = 0;
		switch (d.want) { case 0xA001: d.code = v; break; case 0xA002: d.len = v; break; case 0xD001: known_program(); break; }
		return;
	}
	if (d.data) {                                   /* belongs to the last command */
		if (d.data == 1) { d.pb = PHYS(v) & ~31u; d.data = 0; return; }
		if (d.data == 14) d.code = v; if (d.data == 13) d.len = v;        /* the next task: first what is saved of this one */
		if (++d.data == 21) { d.data = 0; known_program(); }
		return;
	}
	if (v >> 16 == 0xCDD1) { if ((v & 0xFFFF) == 1) d.data = 11; else if ((v & 0xFFFF) == 2) { dsp_reset(); } return; }
	if (d.ucode == U_ASND) switch (v & 0xFFFF) {
		case 0x123: d.data = 1; return; case 0x111: asnd_voice(1); say(0xDCD10004, 1); return; case 0x222: asnd_voice(0); say(0xDCD10004, 1); return;
		case 0x666: if (d.pb) mix_out(PHYS(RAM32(d.pb)), 1024); say(0xDCD10004, 1); return; case 0x999: say(0xDCD10003, 1); return; default: say(0xDCD10004, 1); return;
	}
	if (d.ucode == U_AESND) {
		if (v >> 16 == 0xDEAD) { say(0xDCD10003, 1); return; } if (v >> 16 != 0xFACE) return;
		switch (v & 0xFFFF) { case 0x80: d.data = 1; return; case 0x10: aesnd_voice(1); say(0xDCD10004, 1); return; case 0x20: aesnd_voice(0); say(0xDCD10004, 1); return; case 0x100: if (d.pb) { u32 p = d.pb; mix_out(PHYS(W(0)), 96); } say(d.late ? 0xDCD10002 : 0xDCD10004, 1); return; case 0x200: say(0xDCD10002, 1); return; }
		return;
	}
	if (v >> 16 == 0xFEED || v >> 16 == 0xDEAD) say(0xDCD10003, 1);
}
