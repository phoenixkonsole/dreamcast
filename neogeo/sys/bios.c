/* The system ROM: written anew after what is known about its calls, no part of the original is used or needed.
 * The programs in bios.S call bios_call here by writing to a place that does not exist.
 *
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#include <string.h>
#include <time.h>
#include "neo.h"
#include "c68k/c68k.h"
u16 bios_rom[0x8000] = {
#include "bios_code.h"
};
enum { SYSTEM_MODE = 0x10FD80, MVS = 0x10FD82, COUNTRY, DIPS, P1 = 0x10FD94, P2 = 0x10FD9A, STAT = 0x10FDAC, STATCHANGE, REQUEST, MODE,
	CREDIT = 0x10FDB0, START_FLAG = 0x10FDB4, MESS_POINT = 0x10FDBE, MESS_BUSY = 0x10FDC2, CARD = 0x10FDC4, ANSWER = 0x10FDC6, CARD_DATA = 0x10FDC8,
	CARD_SIZE = 0x10FDCC, CARD_GAME = 0x10FDCE, CARD_SUB = 0x10FDD0, DATE = 0x10FDD2, FRAMES = 0x10FE88, STAT_RAW = 0x10FEDC, CALL_START = 0x10FEE0,
	MESS_BUFFER = 0x10FF00, CDDA_READY = 0x10F6D9 };
#define VRAM_AT(a) wr16(0x3C0000, a)
#define VRAM_MOD(m) wr16(0x3C0004, m)
#define VRAM(v) wr16(0x3C0002, v)
#define D(n) C68K.D[n]
#define A(n) C68K.A[n]

/* ---- letters for programs that switch to those of the system ROM: 5 x 7 dots, a column is a byte */
static const u8 letters[96][5] = {
{0,0,0,0,0},{0,0,95,0,0},{0,7,0,7,0},{20,127,20,127,20},{36,42,127,42,18},{35,19,8,100,98},{54,73,86,32,80},{0,8,7,3,0},
{0,28,34,65,0},{0,65,34,28,0},{42,28,127,28,42},{8,8,62,8,8},{0,128,112,48,0},{8,8,8,8,8},{0,0,96,96,0},{32,16,8,4,2},
{62,81,73,69,62},{0,66,127,64,0},{114,73,73,73,70},{33,65,73,77,51},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,49},{65,33,17,9,7},
{54,73,73,73,54},{70,73,73,41,30},{0,0,20,0,0},{0,64,52,0,0},{0,8,20,34,65},{20,20,20,20,20},{0,65,34,20,8},{2,1,89,9,6},
{62,65,93,89,78},{124,18,17,18,124},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,65,62},{127,73,73,73,65},{127,9,9,9,1},{62,65,65,81,115},
{127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},{127,2,28,2,127},{127,4,8,16,127},{62,65,65,65,62},
{127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{3,1,127,1,3},{63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},
{99,20,8,20,99},{3,4,120,4,3},{97,89,73,77,67},{0,127,65,65,65},{2,4,8,16,32},{0,65,65,65,127},{4,2,1,2,4},{64,64,64,64,64},
{0,3,7,8,0},{32,84,84,120,64},{127,40,68,68,56},{56,68,68,68,40},{56,68,68,40,127},{56,84,84,84,24},{0,8,126,9,2},{24,164,164,156,120},
{127,8,4,4,120},{0,68,125,64,0},{32,64,64,61,0},{127,16,40,68,0},{0,65,127,64,0},{124,4,120,4,120},{124,8,4,4,120},{56,68,68,68,56},
{252,24,36,36,24},{24,36,36,24,252},{124,8,4,4,8},{72,84,84,84,36},{4,4,63,68,36},{60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},
{68,40,16,40,68},{76,144,144,144,124},{68,100,84,76,68},{0,8,54,65,0},{0,0,119,0,0},{0,65,54,8,0},{2,1,2,4,2},{127,127,127,127,127} };
static u8 board[0x4000];
static void make_letters(void) {                   /* 512 tiles: the letters at 0x20 and 0x120, colour 1 */
	static const u8 order[4] = { 0x10, 0x18, 0, 8 };
	for (int c = 0; c < 96; c++) for (int k = 0; k < 2; k++) {
		u8 *t = board + (0x20 + c + 256 * k) * 32;
		for (int x = 0; x < 5; x++) for (int y = 0; y < 8; y++) if (letters[c][x] >> y & 1) t[order[(x + 1) >> 1] + y] |= (x + 1) & 1 ? 0x10 : 1;
	}
	neo.board = board;
}
/* ---- what a disc finds in the memory of the letters before it loads its own, and some count on it: 0x300 to 0x30F are
 * full of one colour, 0x320 on are small letters, 0x360 and 0x460 on the upper and lower halves of tall ones, all in colour 8.
 * Drawn for this program; a row is a byte, the first three are in the upper half */
static const u8 tall[59][8] = {
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x18},{0x6C,0x6C,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00},{0x0C,0x18,0x30,0x30,0x30,0x30,0x18,0x0C},{0x30,0x18,0x0C,0x0C,0x0C,0x0C,0x18,0x30},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30},{0x00,0x00,0x00,0x7C,0x7C,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18},
{0x06,0x06,0x0C,0x0C,0x18,0x18,0x30,0x30},{0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C},{0x30,0x70,0x30,0x30,0x30,0x30,0x30,0x30},{0x7C,0xC6,0x06,0x30,0x60,0xC0,0xC0,0xFE},{0x7C,0xC6,0x06,0x06,0x06,0x06,0xC6,0x7C},
{0xC6,0xC6,0xC6,0xFE,0x06,0x06,0x06,0x06},{0xFE,0xC0,0xFC,0x06,0x06,0x06,0xC6,0x7C},{0x7C,0xC0,0xFC,0xC6,0xC6,0xC6,0xC6,0x7C},{0xFE,0x06,0x06,0x0C,0x18,0x18,0x18,0x18},{0x7C,0xC6,0x7C,0xC6,0xC6,0xC6,0xC6,0x7C},
{0x7C,0xC6,0xC6,0x7E,0x06,0x06,0xC6,0x7C},{0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x18},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x7C,0xC6,0x06,0x18,0x18,0x00,0x18,0x18},{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},{0x7C,0xC6,0xFE,0xC6,0xC6,0xC6,0xC6,0xC6},{0xFC,0xC6,0xFC,0xC6,0xC6,0xC6,0xC6,0xFC},
{0x7C,0xC6,0xC0,0xC0,0xC0,0xC0,0xC6,0x7C},{0xFC,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xFC},{0xFE,0xC0,0xFC,0xC0,0xC0,0xC0,0xC0,0xFE},{0xFE,0xC0,0xFC,0xC0,0xC0,0xC0,0xC0,0xC0},{0x7C,0xC0,0xDE,0xC6,0xC6,0xC6,0xC6,0x7E},
{0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0xC6,0xC6},{0x78,0x00,0x78,0x78,0x78,0x78,0x78,0x78},{0x06,0x06,0x06,0x06,0x06,0x06,0xC6,0x7C},{0xC6,0xCC,0xD8,0xF0,0xD8,0xCC,0xC6,0xC6},{0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xFE},
{0xC6,0xEE,0xFE,0xC6,0xC6,0xC6,0xC6,0xC6},{0xC6,0xE6,0xF6,0xCE,0xC6,0xC6,0xC6,0xC6},{0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C},{0xFC,0xC6,0xFC,0xC0,0xC0,0xC0,0xC0,0xC0},{0x7C,0xC6,0xC6,0xC6,0xC6,0xD6,0xCC,0x76},
{0xFC,0xC6,0xFC,0xCC,0xC6,0xC6,0xC6,0xC6},{0x7C,0xC6,0x60,0x38,0x0C,0x06,0xC6,0x7C},{0xFC,0x30,0x30,0x30,0x30,0x30,0x30,0x30},{0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C},{0xC6,0xC6,0xC6,0xC6,0x6C,0x6C,0x38,0x18},
{0xC6,0xC6,0xC6,0xD6,0xD6,0xFE,0xEE,0xC6},{0xC6,0x6C,0x38,0x6C,0xC6,0xC6,0xC6,0xC6},{0xC6,0x6C,0x78,0x30,0x30,0x30,0x30,0x30},{0xFE,0x06,0x18,0x30,0x60,0xC0,0xC0,0xFE} };
static void cd_letters(void) {
	static const u8 order[4] = { 0x10, 0x18, 0, 8 };
	memset(neo.fix, 0, neo.fix_size);
	for (int i = 0; i < 16; i++) memset(neo.fix + (0x300 + i) * 32, i * 0x11, 32);
	for (int i = 0; i < 64 * 32; i++) neo.fix[0x320 * 32 + i] = board[0x20 * 32 + i] * 8;
	for (int c = 0; c < 59; c++) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++)
		if (tall[c][y] << x & 0x80) neo.fix[((y < 3 ? 0x360 : 0x460) + c) * 32 + order[x >> 1] + ((y + 5) & 7)] |= x & 1 ? 0x80 : 8;
	gfx_fix_changed(0, neo.fix_size);
}
void bios_init(void) { make_letters(); }

/* A cartridge that leaves it to the system ROM of an arcade machine to tell it of START: it asks neither for that button
 * nor for the machine, but does use the places of the credits. At home nothing would ever begin */
int neo_arcade_only(void) {
	int credits = 0; const u16 *p = (const u16 *)neo.ram;
	if (neo.cd) return 0;
	for (u32 i = 0x80; i < 0x7FFFF; i++) {
		u32 lo = p[i + 1];
		if (p[i] == 0x38 && lo < 2) return 0;
		if (p[i] != 0x10) continue;
		if (lo == 0xFDAC || lo == 0xFDAD || lo == 0xFD82) return 0;
		if (lo >= 0xFDB4 && lo <= 0xFDB6) credits = 1;
	}
	return credits;
}

/* ---- start and what comes next */
static int next;
static void zone(void) {                           /* settings of the game as it wants them at first */
	u32 p = rd32(0x116 + 4 * neo.country);
	if (p & 1 || p < 0x100 || p >= 0x200000) return;
	for (int i = 0; i < 6; i++) wr8(DIPS + i, rd8(p + 16 + i));
	for (int i = 0; i < 10; i++) wr8(DIPS + 6 + i, rd8(p + 22 + i) >> 4);
}
static void begin(void) {
	if (neo.cd) {
		cd_letters(); int e = cd_start(); if (e) neo_say("disc: %d\n", e);
		neo.z80_stop = 0; z80_reset(); ym_reset(); neo.no_sprites = neo.no_fix = neo.dark = 0;
	}
	for (u32 a = 0x10F300; a < 0x110000; a += 2) wr16(a, 0);
	wr8(MVS, neo.mvs ? 0x80 : 0); wr8(COUNTRY, neo.country); zone();
	wr8(P1, 1); wr8(P2, 1); wr8(CREDIT, 1); wr8(CREDIT + 1, 1);
	wr32(MESS_POINT, MESS_BUFFER); wr8(CDDA_READY, 1); wr8(SYSTEM_MODE, 0x80);
	neo.palbank = 0; neo.use_board = 0; next = 1;
	bios_call(12); bios_call(11);
	for (int i = 0; i < 4096; i++) wr16(0x400000 + 2 * i, i & 15 ? 0x7FFF : 0x8000);
	wr16(0x401FFE, 0x8000);
	neo.ngh = rd16(0x108);
}
static void again(void) {
	int r = next == 1 && rd8(0x114) == 1 ? 1 : 2; next = 2;
	wr8(REQUEST, r); wr8(MODE, r == 2); wr8(SYSTEM_MODE, 0x80);
}

/* ---- every picture: the pads */
static void pad(u32 a, int now) {
	int was = rd8(a + 2), hit = now & ~was, again = hit, t = rd8(a + 5);
	if (now != was) t = 16; else if (now && !--t) { again = now; t = 8; }
	wr8(a, 1); wr8(a + 1, was); wr8(a + 2, now); wr8(a + 3, hit); wr8(a + 4, again); wr8(a + 5, t);
}
static void system_io(void) {
	pad(P1, neo.pad[0]); pad(P2, neo.pad[1]);
	int s = neo.start & 15, was = rd8(STAT_RAW), hit = s & ~was, show = neo.mvs ? 5 : 15;
	wr8(STAT_RAW, s); wr8(STAT_RAW + 1, hit); wr8(STAT, s & show); wr8(STATCHANGE, hit & show);
	wr32(FRAMES, rd32(FRAMES) + 1);
	if (neo.mvs && rd8(MODE) && hit & 5) { wr8(START_FLAG, (hit & 1) | (hit >> 1 & 2)); wr8(CALL_START, 1); }
	if (neo.cd) {                                  /* the sound program may ask for music from the disc */
		int f = rd8(0x107) & 0x7F; u32 a = f < 2 ? 0xFEF8 : rd16(0x13A); if (a == 0xFFFF) a = 0xFEF8;
		if (a) {
			int c = neo.z80[a] , t = neo.z80[(a + 1) & 0xFFFF];
			if (c | t) { neo.z80[a] = neo.z80[(a + 1) & 0xFFFF] = 0; cd_command(c, t); }
		}
	}
}

/* ---- lists that write to the text layer */
static u32 mess_list(u32 p, int depth) {
	static u16 format, value; static u32 from;
	for (int guard = 0; guard < 2000; guard++) {
		u16 w = rd16(p); p += 2;
		switch (w & 255) {
		case 0: return p;
		case 1: format = w >> 8 & 3; value = rd16(p); p += 2; break;
		case 2: VRAM_MOD((s16)w >> 8 & 0xFFFF); break;
		case 3: VRAM_AT(rd16(p)); p += 2; break;
		case 4: from = rd32(p); p += 4; goto out;
		case 5: VRAM_AT(neo.at + rd16(p)); p += 2; break;
		case 6: case 7: {
			if ((w & 255) == 7) from = p;
		out:;
			u32 start = from, line = neo.at;
			if (format & 2) for (int n = value, i = 0; i < 0x2000; i++) { u32 v = rd16(from); from += 2; if (format & 1 ? i >= n : v == value) { if (format & 1) from -= 2; break; } VRAM(v); }
			else for (int n = value & 255, i = 0; i < 0x2000; i++) { u32 v = rd8(from++); if (format & 1 ? i >= n : v == (u32)n) { if (format & 1) from--; break; } VRAM((value & 0xFF00) | v); }
			(void)start; VRAM_AT(line);            /* command 5 counts from where the line began */
			if ((w & 255) == 7) { p = (from + 1) & ~1; }
			break; }
		case 8: case 9: {
			u32 at = neo.at, a = p; int c, n = 0;
			VRAM_MOD(0x20);
			for (u32 q = p; (c = rd8(q)) != 0xFF && n < 64; q++, n++) VRAM((w & 0xFF00) | c);
			VRAM_AT(at + 1);
			for (int i = 0; i < n; i++) VRAM((w & 0xFF00) + 0x100 + rd8(a + i));
			VRAM_AT(at); p = (p + n + 2) & ~1; break; }
		case 10: if (depth < 5) mess_list(rd32(p), depth + 1); p += 4; break;
		case 11: return p;
		case 12: { u32 v = rd16(p); p += 2; for (int n = w >> 8; n--; ) VRAM(v); break; }
		case 13: { u32 v = rd16(p); p += 2; for (int n = w >> 8, i = 0; i < n; i++) VRAM((v & 0xFF00) | ((v + i) & 255)); break; }
		default: return p;
		}
	}
	return p;
}
static void mess_out(void) {
	if (rd8(MESS_BUSY)) return;
	u32 p = MESS_BUFFER, end = rd32(MESS_POINT);
	if (end <= MESS_BUFFER || end > 0x110000) return;
	while (p < end) { u32 l = rd32(p); p += 4; if (l) mess_list(l, 0); else p = mess_list(p, 0); }
	wr32(MESS_POINT, MESS_BUFFER);
}

/* ---- the memory card, 8 KB: name, 64 entries (game, number, pages), a list of the pages in use, pages of 64 bytes */
#define ENTRY(i) (neo.card + 32 + (i) * 4)
#define OWNER (neo.card + 32 + 64 * 4)              /* page: 0 free, else entry + 1 */
#define PAGE(i) (neo.card + 448 + (i) * 64)
enum { ENTRIES = 64, PAGES = 121 };
static int card_there(void) { return !memcmp(neo.card, "NEOCARD1", 8); }
static int card_find(int game, int sub) {
	for (int i = 0; i < ENTRIES; i++) { u8 *e = ENTRY(i); if (e[3] && (e[0] << 8 | e[1]) == game && e[2] == sub) return i; }
	return -1;
}
static void card_drop(int i) { ENTRY(i)[3] = 0; for (int p = 0; p < PAGES; p++) if (OWNER[p] == i + 1) OWNER[p] = 0; }
static void card(void) {
	int c = rd8(CARD), game = rd16(CARD_GAME), sub = rd8(CARD_SUB), size = rd16(CARD_SIZE), answer = 0, i; u32 at = rd32(CARD_DATA);
	if (!sub) sub = rd8(CARD_SUB + 1);
	if (c == 0) { memset(neo.card, 0, sizeof neo.card); memcpy(neo.card, "NEOCARD1", 8); neo.card_dirty = 1; }
	else if (!card_there()) answer = 0x81;
	else switch (c) {
	case 1: { int mask = 0; for (i = 0; i < ENTRIES; i++) { u8 *e = ENTRY(i); if (e[3] && (e[0] << 8 | e[1]) == game && e[2] < 16) mask |= 1 << e[2]; }
		wr16(CARD_SUB, mask); break; }
	case 2: {
		if ((i = card_find(game, sub)) < 0) { answer = 0x82; break; }
		for (int p = 0; p < PAGES && size > 0; p++) if (OWNER[p] == i + 1) for (int k = 0; k < 64 && size > 0; k++, size--) wr8(at++, PAGE(p)[k]);
		break; }
	case 3: {
		int need = (size + 63) / 64, have = 0;
		if ((i = card_find(game, sub)) >= 0) card_drop(i); else for (i = 0; i < ENTRIES && ENTRY(i)[3]; i++) ;
		for (int p = 0; p < PAGES; p++) have += !OWNER[p];
		if (i == ENTRIES || have < need || need > 120) { answer = 0x84; break; }
		u8 *e = ENTRY(i); e[0] = game >> 8; e[1] = game; e[2] = sub; e[3] = need ? need : 1;
		for (int p = 0; p < PAGES && size > 0; p++) if (!OWNER[p]) { OWNER[p] = i + 1; for (int k = 0; k < 64; k++, size--) PAGE(p)[k] = size > 0 ? rd8(at++) : 0; }
		neo.card_dirty = 1; break; }
	case 4: if ((i = card_find(game, sub)) < 0) answer = 0x82; else { card_drop(i); neo.card_dirty = 1; } break;
	case 5: {
		int n = size; for (i = 0; i < ENTRIES; i++) if (ENTRY(i)[3] && !n--) break;
		if (i == ENTRIES) { answer = 0x82; break; }
		for (int p = 0; p < PAGES; p++) if (OWNER[p] == i + 1) { for (int k = 0; k < 20; k++) wr8(at++, PAGE(p)[k]); break; }
		wr16(CARD_GAME, ENTRY(i)[0] << 8 | ENTRY(i)[1]); wr16(CARD_SUB, ENTRY(i)[2]); break; }
	case 6: for (i = 0; i < 16; i++) neo.card[8 + i] = rd8(at + i); neo.card_dirty = 1; break;
	case 7: for (i = 0; i < 16; i++) wr8(at + i, neo.card[8 + i]); break;
	}
	wr8(ANSWER, answer);
}
static void clock_read(void) {
	time_t t = time(NULL); struct tm *n = localtime(&t); int v[7] = { n->tm_year % 100, n->tm_mon + 1, n->tm_mday, n->tm_wday, n->tm_hour, n->tm_min, n->tm_sec };
	for (int i = 0; i < 7; i++) wr8(DATE + i, i == 3 ? v[i] : v[i] / 10 << 4 | v[i] % 10);
}

void bios_call(int n) {
	neo_stats.hle++;
	switch (n) {
	case 0: begin(); wr8(REQUEST, 0); wr8(MODE, 0); break;
	case 1: again(); break;
	case 2: system_io(); break;
	case 3: break;
	case 4: case 5: break;                         /* there is always enough money */
	case 6: clock_read(); break;
	case 8: card(); break;
	case 9: if (rd8(ANSWER) == 0x81) { wr8(CARD, 0); card(); } break;     /* a new card is prepared without asking */
	case 11:
		VRAM_AT(0x7000); VRAM_MOD(1); for (int i = 0; i < 0x500; i++) VRAM(i < 32 || i >= 0x4E0 ? 0x20 : 0xFF); break;
	case 12:
		VRAM_AT(0x8000); VRAM_MOD(1); for (int i = 0; i < 512; i++) VRAM(0xFFF);
		for (int i = 0; i < 512; i++) VRAM(0);
		for (int i = 0; i < 512; i++) VRAM(0xBE00);
		VRAM_AT(0); for (int i = 0; i < 64; i++) VRAM(i & 1 ? 0 : 0xFF); break;
	case 13: mess_out(); break;
	case 14: wr8(P1, 1); wr8(P2, 1); break;
	case 16: cd_upload(); break;
	case 17: { int e = cd_load(A(0)); if (e) neo_say("file of the disc: %d\n", e); wr8(CALL_START, 0); break; }
	case 18: cd_command(D(0) >> 8 & 255, D(0) & 255); break;
	case 19: lspc_catch_up(neo.line - 8, neo.line - 8); neo.no_fix = !(D(0) & 1); neo.no_sprites = !(D(0) & 2); neo.dark = !(D(0) & 4); break;
	case 20: case 21: break;
	case 10: case 7: break;
	default: neo_say("the program is lost: %08x, stack %08x %08x\n", C68K.PC - C68K.BasePC, rd32(A(7)), rd32(A(7) + 4));
	}
}
