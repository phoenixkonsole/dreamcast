/* The CD unit without its BIOS: the routines a program calls at 3000..306C, the drive behind them, and the registers of BUTCH for programs
 * that bring their own. A disc has audio tracks only; data hides in them behind a mark that repeats. GPL v3 or later. */
#include "jag.h"

int cd_inside; CdIndex cd_index;
enum { SECTOR = 2352, TOC = 0x2C00, CALLS = 0x3000 };
static u8 buf[SECTOR]; static u32 buf_lba;                                   /* the sector under the head */
static struct Head { u32 lba, at; int on, wait; } head;                      /* at: bytes into the sector; wait: lines until it is there */
static struct Read {
	int on, find, raw, mode; u32 key, last, tries, track; int run;           /* find: looks for the mark */
	u32 dest, end, at, status, begin; int done, polled; u32 msf, a0, a1, d1;
} rd;
static int isr_mode; static u32 gpu_status;
/* BUTCH */
static u16 reg[0x80]; static u16 answers[256]; static u32 answer_r, answer_w; static int answer_wait;                         /* lines until the drive answers */
#define ANSWERS (answer_r != answer_w && !answer_wait)
static u32 seek_m, seek_s; static int seek_wait, fifo_reads, fifo_wait, fifo_ready, was_irq;

static u32 msf_lba(u32 m, u32 s, u32 f) { u32 n = (m * 60 + s) * 75 + f; return n >= 150 ? n - 150 : 0; }
static const CdTrack *track_at(u32 lba) { for (u32 i = 0; i < cd_index.tracks; i++) if (lba - cd_index.track[i].lba < cd_index.track[i].sectors) return &cd_index.track[i]; return NULL; }
static const CdTrack *session_track(int session) { for (u32 i = 0; i < cd_index.tracks; i++) if (cd_index.track[i].session == session) return &cd_index.track[i]; return NULL; }
static int sessions(void) { return cd_index.tracks ? cd_index.track[cd_index.tracks - 1].session : 0; }

/* the sector under the head: 1 there, 0 not yet, -1 none */
static int under(void) {
	if (buf_lba == head.lba) return 1;
	int k = cd_inside ? cd_sector(head.lba, buf) : -1;
	if (k > 0) buf_lba = head.lba;
	else if (k < 0) { memset(buf, 0, SECTOR); buf_lba = head.lba; return head.lba < cd_index.leadout ? 1 : -1; }    /* silence between the tracks */
	return k;
}
static void seek(u32 lba, int lines) { head.lba = lba; head.at = 0; head.wait = lines; cd_ahead(lba); }

/* ---- what the program finds in memory */
static void to_msf(u8 *p, u32 frames) { p[0] = frames / 4500; p[1] = frames / 75 % 60; p[2] = frames % 75; }
static void toc(u32 at) {
	for (int i = 0; i < 0x400; i += 2) put16(jag_ram, at + i, 0);
	jag_ram[(at + 2) ^ 1] = 1; jag_ram[(at + 3) ^ 1] = cd_index.tracks; jag_ram[(at + 6) ^ 1] = sessions();
	for (u32 i = 0; i < cd_index.tracks; i++) {
		const CdTrack *t = &cd_index.track[i]; u8 e[8]; if (!t->number || t->number > 99) continue;
		e[0] = t->number; to_msf(e + 1, t->lba + 150); e[4] = t->session - 1; to_msf(e + 5, t->sectors);
		for (int k = 0; k < 8; k++) jag_ram[(at + t->number * 8 + k) ^ 1] = e[k];
	}
	cpu_code_changed(at, 0x400);
}
static void clear(void) {
	memset(&rd, 0, sizeof rd); memset(&head, 0, sizeof head); memset(reg, 0, sizeof reg); buf_lba = ~0u; answer_r = answer_w = answer_wait = 0;
	seek_wait = fifo_reads = fifo_wait = fifo_ready = was_irq = 0; isr_mode = 0xFF; gpu_status = 0;
}
void cd_changed(void) { buf_lba = ~0u; if (rd.on) { rd.on = 0; } head.on = 0; }

/* word by word from a place on */
static int next_word(void) {
	if (head.at >= SECTOR) { head.at -= SECTOR; head.lba++; }
	if (under() <= 0) return -1;
	int w = mem16(buf, head.at); head.at += 2; return w;
}
int cd_boot(void) {
	static const char mark[] = "ATARI APPROVED DATA HEADER ATRI "; const CdTrack *t; int k = 0, w;
	jag_no_module(); clear();
	if (!cd_inside || !(t = session_track(2))) return -1;
	seek(t->lba, 0);
	while (k < 32) {                                                          /* the mark lies in the first sectors */
		if (head.lba > t->lba + 24 || (w = next_word()) < 0) return -1;
		if (w == (mark[k] << 8 | mark[k + 1])) k += 2; else k = w == (mark[0] << 8 | mark[1]) ? 2 : 0;
	}
	u32 load = next_word() << 16; load |= next_word(); u32 size = next_word() << 16; size |= next_word();
	if (load < 0x400 || load >= RAM_SIZE || load & 1 || size < 4 || size > RAM_SIZE - load) return -1;
	run_address = load; jag_reset();
	for (u32 to = load; to < load + size; to += 2) { if ((w = next_word()) < 0) return -1; put16(jag_ram, to, w); }
	for (u32 a = CALLS; a < 0x3E00; a += 2) if (a - load >= size) put16(jag_ram, a, a < CALLS + 0x80 ? 0x60FE : 0x4E75);      /* the 68000 waits there and we answer */
	toc(TOC); put16(jag_ram, 0x3E00, 0); put16(jag_ram, 0x3072, 0xFF);
	put16(jag_ram, 0x3727C, 0xFFFF); put32(gpu.ram, 0, 0x03D0DEAD);
	bus_w32(0xF1A150, 0x13, BLIT); bus_w32(0xF1A154, 0x15, BLIT);
	cpu_code_changed(0, RAM_SIZE);
	return 0;
}

/* ---- the routines */
static void report(u32 at) {      /* where a program that looks into the memory of the GPU finds the state */
	if (!gpu_status || !isr_mode) return;
	put32(gpu.ram, gpu_status & 0xFFC, at); put32(gpu.ram, (gpu_status + 4) & 0xFFC, rd.end); put32(gpu.ram, (gpu_status + 8) & 0xFFC, 0);
	risc_code_changed(&gpu, gpu_status & 0xFFC, 12); gpu.idle = 0;
}
static void start_read(u32 msf, u32 d1, u32 a0, u32 a1) {
	u32 lba = msf_lba(msf >> 16 & 0x7F, msf >> 8 & 0xFF, msf & 0xFF);
	if (msf >> 31 || a1 <= a0) { rd.on = 0; rd.at = rd.end = a1; rd.done = 1; seek(lba, 120); head.on = 1; report(a1); return; }
	if (rd.on && rd.msf == msf && rd.a0 == a0 && rd.a1 == a1 && rd.d1 == d1) return;         /* asks again although it is on its way */
	memset(&rd, 0, sizeof rd);
	rd.on = 1; rd.msf = msf; rd.a0 = a0; rd.a1 = a1; rd.d1 = d1; rd.dest = a0; rd.at = a0; rd.end = a1; rd.key = d1;
	/* the drive looks for the mark itself, or gives all from the place on; then halves of a long must at least not change places */
	rd.find = !(d1 >> 16) || d1 == a1 ? 0 : isr_mode & 0x80 ? 1 : 3; rd.begin = lba;
	if (rd.find == 3) rd.tries = 1980;
	seek(lba, 120); head.on = 1; report(a0 - 4);
}
int cd_call(u32 pc) {
	if (bus_r16(pc, BLIT) != 0x60FE) return 0;
#ifdef TRAP
	{ static u32 was[4]; u32 is[4] = { pc, cpu_get(0), cpu_get(1), cpu_get(9) }; if (memcmp(was, is, 16)) { memcpy(was, is, 16); fprintf(stderr, "CD %u:%d call %X from %X d0 %08X d1 %08X a0 %X a1 %X\n", jag_frames, jag_line, pc, bus_r32(cpu_get(15), BLIT), is[1], is[2], cpu_get(8), is[3]); } }
#endif
	switch (pc) {
	case 0x3000: isr_mode = 0; gpu_status = 0; break;
	case 0x3006: case 0x300C: cpu_set(1, 0); break;
	case 0x3012: head.on = 1; break;
	case 0x3018: cpu_set(1, 0); put16(jag_ram, 0x3E00, 1); break;
	case 0x301E: head.on = 0; rd.on = 0; break;
	case 0x3024: case 0x302A: break;                                          /* mute */
	case 0x3030: case 0x3036: head.on = pc == 0x3036; if (cpu_get(0) & 0xFFFF) put16(jag_ram, 0x3E00, 0); cpu_set(1, 0); break;
	case 0x303C: { u32 a0 = cpu_get(8); start_read(cpu_get(0), cpu_get(1), a0, cpu_get(9)); if (cpu_get(9) > a0) cpu_set(8, a0 - 4); break; }
	case 0x304E: cpu_set(8, rd.done && !rd.polled && rd.on == 0 && rd.a0 ? 0 : rd.at); if (rd.done) rd.polled = 1; cpu_set(9, 0); break;
	case 0x305A: toc(cpu_get(8)); break;
	case 0x3060: case 0x3066: isr_mode = pc == 0x3060 ? 0xFF : 1; gpu_status = cpu_get(8); put32(jag_ram, 0x3074, gpu_status); put16(jag_ram, 0x3072, isr_mode); break;
	}
	u32 sp = cpu_get(15); cpu_set(16, bus_r32(sp, BLIT)); cpu_set(15, sp + 4);
	return 1;
}
static void finish(void) {
#ifdef TRAP
	fprintf(stderr, "CD %u read done %X..%X at %u\n", jag_frames, rd.dest, rd.end, head.lba);
#endif
	u32 span = rd.end - rd.dest, at = rd.dest - 4 + ((span >> 5) + 1) * 32;
	rd.on = 0; rd.done = 1; rd.at = at; report(at);
}
/* the mark stands several times in a row, the data begins where it ends */
static void found(void) {
	if (rd.find == 3) { u32 k = (head.lba - rd.begin) * SECTOR + head.at; seek(rd.begin, 0); head.at = k & 2; }
	rd.find = 0;
}
static void search(void) {
	for (int k = 0; k < 4; k++) {                                             /* sectors a line */
		int s = under(); if (!s) return;
		if (s < 0 || rd.tries++ > 2000) {
			if (rd.find == 3) { rd.find = 0; seek(rd.begin, 0); return; }
			/* not here: perhaps another track of the program has it, then a mark that stands alone, then take it as it comes */
			while (rd.track < cd_index.tracks && cd_index.track[rd.track].session < 2) rd.track++;
			if (rd.track < cd_index.tracks) { seek(cd_index.track[rd.track++].lba, 0); rd.tries = 1960; rd.run = 0; continue; }
			if (rd.find == 1) { rd.find = 2; rd.tries = 0; rd.run = 0; seek(rd.begin, 0); continue; }
			rd.find = 0; seek(rd.begin, 0); return;
		}
		for (; head.at < SECTOR; head.at += 2) {
			u32 w = mem16(buf, head.at), have = rd.last << 16 | w; rd.last = w;
			if (rd.run > 0) {                                                 /* in a row: every second word completes one */
				rd.run++;
				if (rd.run & 1) { if (have == rd.key) continue; }
				else if (w == rd.key >> 16) continue;
				if (rd.run >= 6 && (!(rd.run & 1) || rd.key >> 16 == (rd.key & 0xFFFF))) { found(); return; }      /* two equal halves: any length */
				rd.run = have == rd.key;
			} else if (have == rd.key) {
				if (rd.find == 2) { head.at += 2; rd.find = 0; return; }
				rd.run = 1;
			}
		}
		head.at = 0; head.lba++;
	}
}
static int part;                          /* bytes the drive is ahead or behind */
static void stream(void) {
	if (rd.find) { search(); return; }
	part += 224 * LINE_CYCLES / 1690; int n = part / 10 & ~1; part -= n * 10;
	while (n > 0) {
		int s = under(); if (!s) return; if (s < 0) { finish(); return; }
		if (head.at >= SECTOR) { head.at = 0; head.lba++; cd_ahead(head.lba); continue; }
		if (rd.at < RAM_SIZE) { put16(jag_ram, rd.at & ~1u, mem16(buf, head.at)); cpu_code_changed(rd.at & ~1u, 2); }
		else bus_w16(rd.at, mem16(buf, head.at), BLIT);
		rd.at += 2; head.at += 2; n -= 2;
		if (rd.at >= rd.end) { finish(); return; }
	}
	report(rd.dest - 4 + ((rd.at - rd.dest) & ~31u));
}

/* ---- sound: a pair of samples each time the serial port asks */
static s16 left_, right_;
void cd_sample(s16 *l, s16 *r) { *l = left_; *r = right_; }
void cd_tick(void) {
	left_ = right_ = 0;
	if (!head.on || head.wait || rd.on) return;
	if (head.at >= SECTOR) { head.at = 0; head.lba++; cd_ahead(head.lba); }
	if (under() > 0 && track_at(head.lba)) { left_ = mem16(buf, head.at & ~3u); right_ = mem16(buf, (head.at & ~3u) + 2); head.at = (head.at & ~3u) + 4; }
}

/* ---- BUTCH */
static void answer(u32 v) { if (answer_r == answer_w) answer_wait = 4; if (answer_w - answer_r < 256) answers[answer_w++ & 255] = v; }
static void command(u32 v) {
#ifdef TRAP
	fprintf(stderr, "CD %u drive command %04X\n", jag_frames, v);
#endif
	u32 n = v & 255; const CdTrack *t;
	if (!cd_inside && v >> 12 != 1) { answer(0x0402); return; }              /* the lid is open, or no disc */
	switch (v >> 8) {
	case 0x01: for (u32 i = 0; i < cd_index.tracks; i++) if (cd_index.track[i].number == n) { seek(cd_index.track[i].lba, 0); head.on = 1; } answer(v); break;
	case 0x02: head.on = 0; answer(0x0200); break;
	case 0x03: {
		u32 first = 0, last = 0, end = 0; for (u32 i = 0; i < cd_index.tracks; i++) { t = &cd_index.track[i]; if (t->session == n + 1) { if (!first) first = t->number; last = t->number; end = t->lba + t->sectors + 150; } }
		if (!first) { answer(0x0400); break; }
		u8 e[3]; to_msf(e, end); answer(0x2000 | first); answer(0x2100 | last); for (int i = 0; i < 3; i++) answer((0x22 + i) << 8 | e[i]);
		break; }
	case 0x04: head.on = 0; answer(0x0400); break;
	case 0x05: head.on = 1; answer(0x0400); break;
	case 0x10: seek_m = n; break;
	case 0x11: seek_s = n; break;
	case 0x12: seek(msf_lba(seek_m, seek_s, n), 0); head.at = 2; head.on = 0; seek_wait = 100; fifo_ready = 0; break;
	case 0x14: for (u32 i = 0; i < cd_index.tracks; i++) if ((t = &cd_index.track[i])->session == n + 1) {
			u8 e[3]; to_msf(e, t->lba + 150); answer(0x6000 | t->number); answer(0x6100 | t->number); for (int k = 0; k < 3; k++) answer((0x62 + k) << 8 | e[k]); }
		if (answer_r == answer_w) answer(0x0400);
		break;
	case 0x15: answer(0x1700 | n); break;
	case 0x18: answer(0x0143); break;
	case 0x50: answer(0x0300 | sessions()); break;
	case 0x54: answer(0x5400 | sessions()); break;
	case 0x70: answer(v); break;
	default: answer(0x0400);
	}
}
static u32 fifo(void) {
	u32 v = 0;
	if (head.on && cd_inside) {
		if (head.at >= SECTOR) { head.at = 0; head.lba++; cd_ahead(head.lba); }
		if (under() > 0) { v = mem16(buf, head.at); head.at += 2; }
		if (fifo_ready && ++fifo_reads >= 16) { fifo_ready = 0; fifo_reads = 0; fifo_wait = 1; }
	}
	return v;
}
/* the little memory of the CD unit behind three wires at DFFF2C: 64 words, empty */
static struct { u32 in, n, out; int cs; } ee; static u16 ee_word[64]; static int ee_clock;
static void ee_write(u32 v) {
	int cs = v & 1, clock = v >> 1 & 1, d = v >> 2 & 1;
	if (!cs) { ee.n = ee.in = 0; ee.out = 1 << 16; }
	else if (clock && !ee_clock) {
		if (ee.n || d) { ee.in = ee.in << 1 | d; ee.n++; }
		if (ee.n == 9 && (ee.in >> 6 & 7) == 6) ee.out = ee_word[ee.in & 63];
		else if (ee.n > 9 && (ee.in >> (ee.n - 3) & 7) == 6) ee.out <<= 1;
		else if (ee.n == 25 && (ee.in >> 22 & 7) == 5) ee_word[ee.in >> 16 & 63] = ee.in;
	}
	ee_clock = clock;
}
u32 cd_read(u32 a) {
	if (!cd_inside) return 0xFFFF;
	switch (a) {
	case 0x02: return (reg[1] & 0x7F) | 1 << 12 | (head.on ? 3 << 10 : 0) | (ANSWERS ? 1 << 13 : 0) | (fifo_ready ? 1 << 9 : 0);
	case 0x0A: return ANSWERS ? answers[answer_r++ & 255] : 0x0400;
	case 0x12: return reg[0x12 >> 1] | (fifo_ready ? 16 : 0);
	case 0x24: case 0x26: case 0x28: case 0x2A: return fifo();
	case 0x2E: return ee.out >> 13 & 8;
	}
	return a < 0x40 ? reg[a >> 1] : 0xFFFF;
}
void cd_write(u32 a, u32 v) {
	if (a >= 0x40) return;
	if (a == 0x02) { reg[1] = v & 0x7F; was_irq = 0; return; }
	if (a == 0x12) v &= ~16;
	reg[a >> 1] = v;
	if (a == 0x0A) command(v);
	if (a == 0x2E) ee_write(v);
}
/* Some programs bring the routines along and put them at the same place, a table of jumps in front. Ours are quicker */
static void replace(void) {
	for (int i = 6; i < 0x6C; i += 6) if (mem16(jag_ram, CALLS + i) != 0x6000 || mem16(jag_ram, CALLS + i + 4) != 0x4E71) return;
	for (int i = 0; i < 0x6C; i += 6) put16(jag_ram, CALLS + i, 0x60FE);
	cpu_code_changed(CALLS, 0x80);
}
void cd_line(void) {
	if (mem16(jag_ram, CALLS) >> 8 == 0x60 && mem16(jag_ram, CALLS + 6) == 0x6000) replace();
	if (answer_wait) answer_wait--;
	if (head.wait) { if (under()) head.wait--; }
	else if (rd.on && head.on) stream();
	if (seek_wait && under() && !--seek_wait) { answer(0x0100); head.on = 1; fifo_wait = 2; }
	if (fifo_wait && head.on && reg[0x12 >> 1] & 4 && under() && !--fifo_wait) { fifo_ready = 1; fifo_reads = 0; }
	if (reg[1] & 1) {
		int irq = (reg[1] & 2 && fifo_ready) || (reg[1] & 0x20 && ANSWERS);
		if (irq && !was_irq) { risc_irq(&gpu, 1); jerry_irq(0); gpu.idle = 0; }
		was_irq = irq;
	}
}
void cd_state(int load) {
	KEEP(buf); KEEP(buf_lba); KEEP(head); KEEP(rd); KEEP(isr_mode); KEEP(gpu_status); KEEP(reg); KEEP(answers); KEEP(answer_r); KEEP(answer_w); KEEP(answer_wait);
	KEEP(seek_m); KEEP(seek_s); KEEP(seek_wait); KEEP(fifo_reads); KEEP(fifo_wait); KEEP(fifo_ready); KEEP(was_irq); KEEP(part); KEEP(left_); KEEP(right_); KEEP(ee); KEEP(ee_word); KEEP(ee_clock);
	if (load && cd_inside) cd_ahead(head.lba);
}
