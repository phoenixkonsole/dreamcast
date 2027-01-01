/* The CD unit as a program sees it at 1800: the drive behind its SCSI bus, the ADPCM voice with its 64 K,
 * the fader and the lock of the backup memory. Also the Arcade Card.
 * Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later. */
#include "cdu.h"
#include "disc.h"
u8 adpcm_ram[0x10000], *arcade_ram; int cdu_fast = 1;
void sound_catch_up(void);
DiscIndex disc;
const DiscTrack *disc_track_at(u32 lba) { const DiscTrack *t = NULL; for (int i = 0; i < disc.tracks; i++) if (disc.track[i].lba <= lba) t = disc.track + i; return lba < disc.leadout ? t : NULL; }
s32 disc_place(u32 lba) { const DiscTrack *t = disc_track_at(lba); return t && t->control & 4 && lba - t->lba < t->sectors ? (s32)(t->first + lba - t->lba) : -1; }

enum { FREE, COMMAND, BUSY, DATA, STATUS, MESSAGE };
static struct {
	u8 phase, req, ack, db, irq, mask, dma, reset, out[16], have, sense, result, mode, stopped, playing, waiting;
	u8 data[2048]; u16 at, n;                  /* what goes to the program now */
	u32 lba, count; s32 wait;                  /* sectors still to come, lines until the next one */
	u32 from, to, head;
} sc;
static struct { u16 addr, rd, wr, len; u8 cmd, freq, buf, half, end, on, low, play; u32 phase; s32 value, index, last; } ad;
static struct { u8 cmd; s32 volume, part; } fade;

static void irq_look(void) { if (sc.irq & sc.mask & 0x7C) irq_set(IRQ2); else irq_clear(IRQ2); }
static void ad_flags(void) { sc.irq = (sc.irq & ~12) | (ad.half ? 4 : 0) | (ad.end ? 8 : 0); irq_look(); }

/* ---- the drive */
static u32 bcd(u32 v) { return v / 10 << 4 | v % 10; }
static u32 unbcd(u32 v) { return (v >> 4) * 10 + (v & 15); }
static void phase(int p) {
	sc.phase = p; sc.req = p == COMMAND || p == DATA || p == STATUS || p == MESSAGE;
	if (p == DATA) sc.irq |= 0x40; else sc.irq &= ~0x40;
	if (p == STATUS) sc.irq |= 0x20; else if (p == FREE) sc.irq &= ~0x20;
	if (p == STATUS) sc.db = sc.result; else if (p == MESSAGE) sc.db = 0; else if (p == DATA) sc.db = sc.data[sc.at];
	irq_look();
}
static void finish(int error) { sc.result = error ? 1 : 0; sc.sense = error; phase(STATUS); }
static void give(int n) { sc.at = 0; sc.n = n; if (n) phase(DATA); else finish(0); }
static s32 seek_lines(u32 to) {               /* lines the head needs */
	u32 d = to > sc.head ? to - sc.head : sc.head - to; sc.head = to;
	return (d < 2 ? 40 : d < 100 ? 1600 : 3200 + d / 40) / cdu_fast;
}
int cdu_seek(u32 to) { return seek_lines(to); }
u32 cdu_track_start(int t) { for (int i = 0; i < disc.tracks; i++) if (disc.track[i].number == t) return disc.track[i].lba; return disc.leadout; }
static u32 place(const u8 *c) {               /* of the audio commands */
	switch (c[9] & 0xC0) {
	case 0x40: { s32 l = (unbcd(c[2]) * 60 + unbcd(c[3])) * 75 + unbcd(c[4]) - 150; return l < 0 ? 0 : l; }
	case 0x80: return cdu_track_start(unbcd(c[2]));
	case 0xC0: return disc.leadout;
	default: return c[3] << 16 | c[4] << 8 | c[5];
	}
}
static void msf(u8 *p, u32 l) { p[0] = bcd(l / 75 / 60); p[1] = bcd(l / 75 % 60); p[2] = bcd(l % 75); }
void cdu_play(u32 from, u32 to, int mode) { sc.from = from; sc.to = to; sc.mode = mode; sc.playing = 1; sc.stopped = 0; sc.head = from; disc_play(from, to, mode == 1); }
void cdu_play_from(u32 from, int go) { sc.from = from; sc.to = disc.leadout; sc.mode = 3; sc.head = from; sc.playing = go ? 1 : 2; if (go) disc_play(from, sc.to, 0); else disc_stop(); }
void cdu_play_to(u32 to, int mode) { sc.to = to; sc.mode = mode; sc.playing = 1; if (mode) disc_play(sc.playing == 1 && disc_playing() ? disc_position() : sc.from, to, mode == 1); else { disc_stop(); sc.playing = 0; } }
void cdu_pause(void) { if (sc.playing == 1) { sc.from = disc_position(); disc_stop(); sc.playing = 2; } }
int cdu_playing(void) { if (sc.playing == 1 && !disc_playing()) sc.playing = 3; return sc.playing; }      /* 0 never, 1 yes, 2 paused, 3 it came to the end */
void cdu_resume_to(u32 to, int mode) { cdu_play(sc.from, to, mode); }
int cdu_subq(u8 *p) {
	u32 l = cdu_playing() == 1 ? disc_position() : sc.playing == 2 ? sc.from : sc.head; const DiscTrack *t = disc_track_at(l);
	p[0] = sc.playing == 1 ? 0 : sc.playing == 2 ? 2 : 3; p[1] = t ? t->control << 4 | 1 : 1; p[2] = t ? bcd(t->number) : 1; p[3] = 1;
	msf(p + 4, t && l >= t->lba ? l - t->lba : 0); msf(p + 7, l + 150); return 10;
}
int cdu_info(int kind, int track, u8 *p) {
	switch (kind) {
	case 0: p[0] = bcd(disc.track[0].number); p[1] = bcd(disc.track[disc.tracks - 1].number); return 2;
	case 1: msf(p, disc.leadout + 150); return 3;
	default: { u32 n = unbcd(track); const DiscTrack *t = disc.track; for (int i = 0; i < disc.tracks; i++) if (disc.track[i].number == n) t = disc.track + i;
		if (n > disc.track[disc.tracks - 1].number || track == 0xAA) { msf(p, disc.leadout + 150); p[3] = 4; return 4; }
		msf(p, t->lba + 150); p[3] = t->control; return 4; }
	}
}
static int length_of(int c) { return c < 0x20 ? 6 : c >= 0xC0 ? 10 : 6; }
static void command(void) {
	const u8 *c = sc.out;
	if (!disc.tracks) { finish(4); return; }
	switch (c[0]) {
	case 0x00: finish(0); return;
	case 0x03: memset(sc.data, 0, 18); sc.data[0] = 0x70; sc.data[2] = sc.sense ? 2 : 0; sc.data[7] = 10; sc.data[12] = sc.sense; sc.sense = 0; give(c[4] ? c[4] < 18 ? c[4] : 18 : 4); return;
	case 0x08:
		sc.lba = (c[1] & 31) << 16 | c[2] << 8 | c[3]; sc.count = c[4] ? c[4] : 256;
		if (sc.playing == 1) { disc_stop(); sc.playing = 0; }
		disc_ahead(sc.lba); sc.wait = seek_lines(sc.lba); phase(BUSY); return;
	case 0xD8: cdu_play_from(place(c), c[1]); finish(0); return;
	case 0xD9: cdu_play_to(place(c), c[1]); if (c[1] == 2) { phase(BUSY); sc.count = 0; sc.waiting = 1; } else finish(0); return;
	case 0xDA: if (sc.playing) { cdu_pause(); finish(0); } else finish(0x2C); return;
	case 0xDD: { int n = cdu_subq(sc.data); give(c[1] && c[1] < n ? c[1] : n); return; }
	case 0xDE: { memset(sc.data, 0, 4); cdu_info(c[1], c[2], sc.data); give(4); return; }
	default: finish(0x20);
	}
}
static void next_byte(void) {                 /* the program has taken or given one */
	switch (sc.phase) {
	case COMMAND: if (sc.have < 16) sc.out[sc.have++] = sc.db; if (sc.have >= length_of(sc.out[0])) command(); else sc.req = 1; break;
	case DATA:
		if (++sc.at < sc.n) { sc.db = sc.data[sc.at]; sc.req = 1; }
		else if (sc.out[0] == 0x08 && sc.count) phase(BUSY);
		else finish(0);
		break;
	case STATUS: phase(MESSAGE); break;
	case MESSAGE: phase(FREE); break;
	}
}
static void drive_line(void) {
	if (sc.phase != BUSY) return;
	if (sc.waiting) { if (cdu_playing() != 1) { sc.waiting = 0; finish(0); } return; }
	if (sc.wait > 0 && --sc.wait > 0) return;
	int r = disc_sector(sc.lba, sc.data);
	if (!r) return;
	if (r < 0) { finish(0x16); return; }
	sc.lba++; sc.head = sc.lba; sc.count--; sc.wait = 209 / cdu_fast; give(2048);      /* 75 sectors a second */
}
static u8 take(void) {                        /* a byte with the handshake done by the hardware */
	u8 r = sc.db;
	if (sc.phase == DATA && sc.req) { sc.req = 0; next_byte(); }
	return r;
}
static void dma(void) {
	if (sc.dma & 3 && sc.phase == DATA) {
		while (sc.phase == DATA) { ad.half = ad.len < 0x8000; if (!(ad.cmd & 0x10) && ad.len < 0xFFFF) ad.len++; adpcm_ram[ad.wr++] = take(); }
		ad_flags();
	}
	if (sc.dma & 1 && sc.phase == STATUS) sc.dma &= ~1;
}

/* ---- ADPCM: the chip is an MSM5205 */
static s32 steps[49 * 16]; static const s8 move[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static void make_steps(void) {
	double s = 16; for (int i = 0; i < 49; i++, s *= 1.1) { int k = (int)s; for (int n = 0; n < 16; n++) { int d = k / 8 + (n & 1 ? k / 4 : 0) + (n & 2 ? k / 2 : 0) + (n & 4 ? k : 0); steps[i * 16 + n] = n & 8 ? -d : d; } }
}
static void ad_length(void) { ad.len = ad.addr; ad.end = 0; }
static void ad_control(u8 v) {
	if (v & 0x80) { u8 f = ad.freq; memset(&ad, 0, sizeof ad); ad.freq = f; ad_flags(); return; }
	if (!(v & 0x20)) ad.on = 0;
	else if (!ad.on) { ad.on = 1; ad.half = 0; ad.low = 0; ad.value = 0; ad.index = 0; ad.phase = 0; }
	if (v & 0x10) ad_length();
	if (v & 8 && !(ad.cmd & 8)) ad.rd = v & 4 ? ad.addr : ad.addr - 1;
	if (v & 2 && !(ad.cmd & 2)) ad.wr = v & 1 ? ad.addr : ad.addr - 1;
	ad.cmd = v; ad_flags();
}
static int nibble(void) {                     /* the next half byte is played; 0: that was the end */
	if (!ad.low) {
		ad.half = ad.len < 0x8000;
		if (!ad.len && !(ad.cmd & 0x10)) { if (ad.end) ad.half = 0; ad.end = 1; if (ad.cmd & 0x40) ad.on = 0; }
		ad.play = adpcm_ram[ad.rd++];
		if (ad.len && !(ad.cmd & 0x10)) ad.len--;
	}
	if (!ad.on) return 0;
	const int n = ad.low ? ad.play & 15 : ad.play >> 4; ad.low ^= 1;
	ad.value += steps[ad.index * 16 + n]; if (ad.value > 2047) ad.value = 2047; if (ad.value < -2048) ad.value = -2048;
	ad.index += move[n & 7]; if (ad.index < 0) ad.index = 0; if (ad.index > 48) ad.index = 48;
	return 1;
}
void adpcm_mix(s32 (*to)[2], int from, int n) {
	(void)from;
	if (!ad.on) { if (ad.last) { while (n-- && ad.last) { ad.last -= ad.last >> 4 ? ad.last >> 4 : ad.last > 0 ? 1 : -1; (*to)[0] += ad.last; (*to++)[1] += ad.last; } } return; }
	const u32 step = (u32)(32087.5f / (16 - (ad.freq & 15)) * 65536 / RATE); const u8 f0 = ad.half | ad.end << 1;
	const s32 vol = (fade.cmd & 2 && fade.cmd & 8 ? fade.volume : 256) * 5;
	s32 cur = ad.value * vol >> 8;
	while (n--) {
		ad.phase += step;
		while (ad.phase >= 0x10000) { ad.phase -= 0x10000; if (!nibble()) goto out; cur = ad.value * vol >> 8; }
		ad.last += (cur - ad.last) >> 1;          /* a little smoother than steps */
		(*to)[0] += ad.last; (*to++)[1] += ad.last;
	}
out:
	if ((ad.half | ad.end << 1) != f0) ad_flags();
}
int adpcm_busy(void) { return ad.on; }
int adpcm_flags(void) { return ad.half | ad.end << 1; }
void adpcm_set(int cmd) { sound_catch_up(); ad_control(cmd); }
void adpcm_address(u16 a) { ad.addr = a; if (ad.cmd & 0x10) ad_length(); }
void adpcm_rate(int f) { sound_catch_up(); ad.freq = f & 15; }

u32 adpcm_left(void) { return ad.len; }
void adpcm_feed(const u8 *p, int n) { while (n--) adpcm_ram[ad.wr++] = *p++, ad.len += ad.len < 0xFFFF; ad.end = 0; ad.half = ad.len < 0x8000; ad_flags(); }
void cdu_at(u32 lba) { sc.head = lba; }
void cdu_stop_all(void) { disc_stop(); sc.playing = 0; adpcm_set(0x80); adpcm_set(0); cdu_fade(0); }
int cdu_quiet(void) { const int r = sc.irq; sc.mask &= ~(sc.irq & 0x7C); irq_look(); return r; }

/* ---- the fader */
static void fade_set(u8 v) { if (!(v & 8)) fade.volume = 256; else if (!(fade.cmd & 8)) fade.volume = 256; fade.cmd = v; fade.part = 0; disc_volume(256); }
void cdu_fade(u8 v) { fade_set(v); }
static void fade_line(void) {
	if (!(fade.cmd & 8) || !fade.volume) return;
	if (++fade.part < (fade.cmd & 4 ? 153 : 368)) return;      /* lines for a step of 256: 2.5 or 6 seconds */
	fade.part = 0; fade.volume--; if (!(fade.cmd & 2)) disc_volume(fade.volume);
}

/* ---- the registers */
u8 cdu_read(int a) {
	u8 r;
	if ((a & 0xC0) == 0xC0) switch (a & 15) { case 1: case 5: return 0xAA; case 2: case 6: return 0x55; case 3: return 0; case 7: return 3; default: return 0xFF; }     /* the mark of the Super System Card */
	switch (a & 15) {
	case 0: return sc.phase == FREE ? 0 : 0x80 | (sc.req ? 0x40 : 0) | (sc.phase == COMMAND ? 0x10 : sc.phase == DATA ? 8 : sc.phase == STATUS ? 0x18 : sc.phase == MESSAGE ? 0x38 : 0);
	case 1: return sc.db;
	case 2: return sc.mask;
	case 3: pce_bram(0); r = sc.irq; sc.irq ^= 2; return r;
	case 4: return sc.reset;
	case 5: case 6: return 0;
	case 7: return 0;
	case 8: return take();
	case 10: r = ad.buf; ad.buf = adpcm_ram[ad.rd++]; ad.half = ad.len < 0x8000; if (!(ad.cmd & 0x10)) { if (ad.len) ad.len--; else { ad.end = 1; ad.half = 0; if (ad.cmd & 0x40) ad.on = 0; } } ad_flags(); return r;
	case 11: return sc.dma;
	case 12: return (ad.end ? 1 : 0) | (ad.on ? 8 : 0);
	case 13: return ad.cmd;
	}
	return 0;
}
void cdu_write(int a, u8 v) {
	switch (a & 15) {
	case 0: sc.have = 0; sc.waiting = 0; if (sc.phase == FREE || sc.phase == BUSY || sc.phase == DATA || sc.phase == STATUS || sc.phase == MESSAGE || sc.phase == COMMAND) phase(COMMAND); sc.irq &= ~0x60; irq_look(); break;
	case 1: sc.db = v; break;
	case 2:
		if (v & 0x80 && !sc.ack && sc.req) sc.req = 0, sc.ack = 1;
		else if (!(v & 0x80) && sc.ack) { sc.ack = 0; next_byte(); }
		sc.mask = v; irq_look(); break;
	case 4: if (v & 2) { phase(FREE); sc.ack = 0; sc.waiting = 0; sc.irq &= ~0x70; if (sc.playing) disc_stop(); sc.playing = 0; irq_look(); } sc.reset = v; break;
	case 7: if (v & 0x80) pce_bram(1); break;
	case 8: if (!(ad.cmd & 0x80)) adpcm_address((ad.addr & 0xFF00) | v); break;
	case 9: if (!(ad.cmd & 0x80)) adpcm_address((ad.addr & 0xFF) | v << 8); break;
	case 10: ad.half = ad.len < 0x8000; if (!(ad.cmd & 0x10) && ad.len < 0xFFFF) ad.len++; adpcm_ram[ad.wr++] = v; ad_flags(); break;
	case 11: sc.dma = v; dma(); break;
	case 13: adpcm_set(v); break;
	case 14: adpcm_rate(v); break;
	case 15: fade_set(v); break;
	}
}
void cdu_line(void) {
	static int n;
	drive_line(); if (sc.dma & 3) dma();
	bios_line(); fade_line();
	if (ad.on && !(++n & 7)) sound_catch_up();
}
void cdu_reset(void) {
	memset(&sc, 0, sizeof sc); memset(&ad, 0, sizeof ad); memset(&fade, 0, sizeof fade); fade.volume = 256; make_steps();
	memset(adpcm_ram, 0, sizeof adpcm_ram); if (arcade_ram) memset(arcade_ram, 0, 0x200000);
	disc_stop(); disc_volume(256);
}

/* ---- the Arcade Card: 2 M behind four doors */
static struct { u32 base; u16 off, inc; u8 ctl; } door[4]; static u32 shifter; static u8 shift, turn;
static u32 through(int n) {
	__typeof__(door[0]) *d = door + n; u32 a = d->base;
	if (d->ctl & 2) a += d->off + (d->ctl & 8 ? 0xFF0000 : 0);
	if (d->ctl & 1) { if (d->ctl & 0x10) d->base = (d->base + d->inc) & 0xFFFFFF; else d->off += d->inc; }
	return a & 0x1FFFFF;
}
u8 arcade_port_read(int n) { return arcade_ram[through(n)]; }
void arcade_port_write(int n, u8 v) { arcade_ram[through(n)] = v; }
static void add_off(int n) { door[n].base = (door[n].base + door[n].off + (door[n].ctl & 8 ? 0xFF0000 : 0)) & 0xFFFFFF; }
u8 arcade_read(int a) {
	a &= 0xFF; if (!arcade_ram) return 0xFF;
	if (a < 0x80) { __typeof__(door[0]) *d = door + (a >> 4 & 3); switch (a & 15) { case 0: case 1: return arcade_port_read(a >> 4 & 3); case 2: return d->base; case 3: return d->base >> 8; case 4: return d->base >> 16; case 5: return d->off; case 6: return d->off >> 8; case 7: return d->inc; case 8: return d->inc >> 8; case 9: return d->ctl; } return 0; }
	if (a >= 0xE0) switch (a & 31) { case 0: case 1: case 2: case 3: return shifter >> (a & 3) * 8; case 4: return shift; case 5: return turn; case 28: case 29: return 0; case 30: return 0x10; case 31: return 0x51; }
	return 0xFF;
}
void arcade_write(int a, u8 v) {
	a &= 0xFF; if (!arcade_ram) return;
	if (a < 0x80) {
		const int n = a >> 4 & 3; __typeof__(door[0]) *d = door + n;
		switch (a & 15) {
		case 0: case 1: arcade_port_write(n, v); break;
		case 2: d->base = (d->base & 0xFFFF00) | v; break; case 3: d->base = (d->base & 0xFF00FF) | v << 8; break; case 4: d->base = (d->base & 0xFFFF) | v << 16; break;
		case 5: d->off = (d->off & 0xFF00) | v; if ((d->ctl & 0x60) == 0x20) add_off(n); break;
		case 6: d->off = (d->off & 0xFF) | v << 8; if ((d->ctl & 0x60) == 0x40) add_off(n); break;
		case 7: d->inc = (d->inc & 0xFF00) | v; break; case 8: d->inc = (d->inc & 0xFF) | v << 8; break;
		case 9: d->ctl = v & 0x7F; break;
		case 10: if ((d->ctl & 0x60) == 0x60) add_off(n); break;
		}
		return;
	}
	if (a >= 0xE0) switch (a & 31) {
		case 0: case 1: case 2: case 3: shifter = (shifter & ~(0xFFu << (a & 3) * 8)) | (u32)v << (a & 3) * 8; break;
		case 4: shift = v & 15; if (shift) shifter = shift < 8 ? shifter << shift : shifter >> (16 - shift); break;
		case 5: turn = v & 15; if (turn) { int k = turn < 8 ? turn : 32 - (16 - turn); shifter = shifter << k | shifter >> (32 - k); } break;
	}
}
void cdu_state(void) { ST(sc); ST(ad); ST(fade); ST(adpcm_ram); ST(door); ST(shifter); ST(shift); ST(turn); }
void cdu_state_done(void) { if (sc.playing == 1) disc_play(sc.from, sc.to, sc.mode == 1); else disc_stop(); disc_volume(fade.cmd & 8 && !(fade.cmd & 2) ? fade.volume : 256); }
