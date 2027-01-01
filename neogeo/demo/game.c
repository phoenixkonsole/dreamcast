/* Sea Patrol, a small game of our own for the tests of the emulator: it may be given to everybody.
 * (c) 2027 Pascal Papara. GPL v2 or later. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long u32; typedef signed short s16;
#include "gfx.h"
#define B(a) (*(volatile u8 *)(a))
#define W(a) (*(volatile u16 *)(a))
#define AT W(0x3C0000)
#define DATA W(0x3C0002)
#define STEP W(0x3C0004)
#define COLOURS ((volatile u16 *)0x400000)
volatile u16 ticks; volatile u8 called; u8 saved[16];
enum { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, FIRE = 0x70 };
enum { WATER_AT = 1, FAR_AT = 21, NEAR_AT = 53, THINGS = 85, SLOTS = 72 };
enum { ENEMIES = 14, SHOTS = 12, SPITS = 14, BOOMS = 12 };
enum { NONE, FISH, DIVER, JELLY, MINE };
typedef struct { s16 x, y, vx, vy; u8 kind, life, t, hit; } Thing;      /* places in 1/16 dots */
static Thing enemy[ENEMIES], shot[SHOTS], spit[SPITS], boom[BOOMS], power, boss;
static struct { u16 tile, attr, y, x; } slot[SLOTS]; static u16 used, before;
static u8 score[7], best[7], lives, level, stage, safe, codes[16], code_in, code_out, shake;
static u16 noise, x, y, far_x, near_x, beat, clock;

static u16 dice(void) { noise ^= noise << 7; noise ^= noise >> 9; noise ^= noise << 8; return noise; }
static s16 quotient(s16 a, s16 b) { int q = a; __asm__("divs.w %1, %0" : "+d"(q) : "d"(b)); return q; }
static void sound(u8 c) { codes[code_in++ & 15] = c; }

/* ---- pictures */
static void text(u16 col, u16 row, u16 palette, const char *s) {
	STEP = 32; AT = 0x7000 + (col << 5) + row; while (*s) DATA = palette << 12 | (u8)*s++;
}
static void number(u16 col, u16 row, u16 palette, const u8 *n) { char s[8]; for (u16 i = 0; i < 7; i++) s[i] = '0' + n[i]; s[7] = 0; text(col, row, palette, s); }
static void clear_text(void) { STEP = 1; AT = 0x7000; for (u16 i = 0; i < 0x500; i++) DATA = 0x20; }
static void columns(u16 first, u16 count, u16 tile, u16 high, u16 palette, u16 top, u16 chained) {
	STEP = 1;
	for (u16 i = 0; i < count; i++) {
		AT = (first + i) << 6; for (u16 k = 0; k < high; k++) { DATA = tile + k; DATA = palette << 8; }
		if (first != WATER_AT) tile += high;
		AT = 0x8000 + first + i; DATA = 0xFFF; AT = 0x8200 + first + i; DATA = chained && i ? 0x40 : (496 - top) << 7 | high; AT = 0x8400 + first + i; DATA = i << 11;
	}
}
static void sprite(u16 tile, u16 palette, s16 px, s16 py) {
	if (used >= SLOTS || px <= -16 || px >= 320 || py <= -16 || py >= 224) return;
	slot[used].tile = tile; slot[used].attr = palette << 8; slot[used].y = (496 - py) << 7 | 1; slot[used++].x = px << 7;
}
static void colours(void) {
	static const u8 water[3] = { 8, 14, 16 };
	for (u16 p = 0; p < 18; p++) for (u16 i = 0; i < 16; i++) COLOURS[p * 16 + i] = palettes[p][i];
	u16 w = water[(u16)(stage + 2) % (u16)3];
	for (u16 i = 0; i < 16; i++) { COLOURS[8 * 16 + i] = palettes[w][i]; COLOURS[9 * 16 + i] = palettes[w == 8 ? 9 : w + 1][i]; }
	COLOURS[0] = 0x8000; COLOURS[4095] = 0x8000;
}
static void scene(void) {
	STEP = 1; AT = 0x8200; for (u16 i = 0; i < 0x200; i++) DATA = 0;
	clear_text(); colours();
	columns(WATER_AT, 20, WATER, 14, 8, 0, 0); columns(FAR_AT, 32, FAR, 5, 9, 112, 1); columns(NEAR_AT, 32, NEAR, 3, 10, 176, 1);
}

/* ---- a tune of two voices: 0 holds the note */
static const u8 high[64] = { 29,0,32,0,36,0,32,0, 34,0,32,29,0,0,27,0, 25,0,29,0,32,0,29,0, 31,0,29,27,0,0,24,0,
	29,0,32,0,36,0,37,0, 39,0,37,36,0,0,32,0, 34,0,37,0,36,0,32,0, 29,0,31,0,29,0,0,0 };
static const u8 deep[16] = { 5,5,13,13, 1,1,3,3, 5,5,8,8, 10,10,5,5 };
static void music(void) {
	if (++beat & 7) return;
	u16 n = beat >> 3 & 63;
	if (high[n]) sound(0x40 + high[n]); else if (n & 1) sound(0x20);
	if (n & 1) sound(0x21); else sound(0x80 + deep[n >> 2] + (n & 2 ? 12 : 0));
}

/* ---- one picture: waits for the screen, then shows all */
static u8 pad, start, was_start;
static void show(void) {
	u16 t = ticks; while (ticks == t) ;
	B(0x300001) = 0;
	STEP = 0x200; AT = 0x8400 + FAR_AT; DATA = (0 - (far_x >> 2)) << 7; AT = 0x8400 + NEAR_AT; DATA = (0 - near_x) << 7;
	for (u16 i = 0; i < used; i++) {
		STEP = 1; AT = (THINGS + i) << 6; DATA = slot[i].tile; DATA = slot[i].attr;
		STEP = 0x200; AT = 0x8000 + THINGS + i; DATA = 0xFFF; DATA = slot[i].y; DATA = slot[i].x;
	}
	for (u16 i = used; i < before; i++) { AT = 0x8200 + THINGS + i; DATA = 0; }
	before = used; used = 0; clock++;
	if (code_in != code_out) B(0x320000) = codes[code_out++ & 15];
	pad = B(0x10FD96);
	u8 s = B(0x10FD82) ? 0 : B(0x10FDAC) & 1; start = (s && !was_start) || called; was_start = s; called = 0;
	dice();
}

/* ---- what happens */
static void add(u16 place, u8 n) { for (s16 i = place; i >= 0; i--) { score[i] += n; if (score[i] < 10) break; score[i] -= 10; n = 1; } }
static Thing *fresh(Thing *t, u16 n) { for (; n--; t++) if (!t->kind) return t; return 0; }
static void burst(s16 px, s16 py) { Thing *b = fresh(boom, BOOMS); if (b) { b->kind = 1; b->x = px; b->y = py; b->t = 0; } }
static void come(u8 kind, s16 px, s16 py) {
	Thing *e = fresh(enemy, ENEMIES); if (!e) return;
	e->kind = kind; e->x = px << 4; e->y = py << 4; e->t = dice(); e->hit = 0; e->vy = 0;
	e->vx = -(kind == FISH ? 28 : kind == DIVER ? 34 : kind == JELLY ? 14 : 12) - stage * 3; e->life = kind == MINE ? 5 : kind == JELLY ? 3 : 1;
	if (kind == JELLY) e->vy = py;
}
static void wave_of(void) {
	u16 r = dice(), py = 24 + (r >> 8 & 127);
	switch (r & 3) {
	case 0: for (u16 i = 0; i < 5; i++) come(FISH, 324 + i * 22, py); break;
	case 1: for (u16 i = 0; i < 3; i++) come(DIVER, 324 + i * 30, 20 + (dice() & 127)); break;
	case 2: for (u16 i = 0; i < 2 + (stage > 1); i++) come(JELLY, 324 + i * 36, 50 + (dice() & 63)); break;
	default: for (u16 i = 0; i < 3; i++) come(MINE, 324 + i * 40, 20 + (dice() & 127)); break;
	}
}
static void aim(s16 px, s16 py, u16 speed) {
	Thing *s = fresh(spit, SPITS); if (!s) return;
	s16 dx = ((s16)x - px) >> 4, dy = ((s16)y - py) >> 4; u16 ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, big = (ax > ay ? ax + (ay >> 1) : ay + (ax >> 1)) + 1;
	s->kind = 1; s->x = px; s->y = py; s->vx = quotient(dx * (s16)speed, big); s->vy = quotient(dy * (s16)speed, big);
}
static int near(const Thing *a, s16 bx, s16 by, s16 w, s16 h) { s16 dx = a->x - bx, dy = a->y - by; return dx < w << 4 && dx > -(w << 4) && dy < h << 4 && dy > -(h << 4); }
static void fire(s16 dy, s16 vy) { Thing *s = fresh(shot, SHOTS); if (s) { s->kind = 1; s->x = x + (24 << 4); s->y = y + dy; s->vx = 112; s->vy = vy; } }

static void things(u8 alive) {
	for (Thing *s = shot; s < shot + SHOTS; s++) if (s->kind) {
		s->x += s->vx; s->y += s->vy; if (s->x > 320 << 4) { s->kind = 0; continue; }
		if (boss.kind && boss.life && near(s, boss.x + (24 << 4), boss.y + (18 << 4), 26, 18)) {
			s->kind = 0; boss.hit = 3; if (!--boss.life) { sound(0x12); boss.t = 0; add(3, 5); } else sound(0x14);
			continue;
		}
		for (Thing *e = enemy; e < enemy + ENEMIES; e++) if (e->kind && e->x < 312 << 4 && near(s, e->x, e->y, 13, 10)) {
			s->kind = 0; e->hit = 2;
			if (!--e->life) {
				burst(e->x, e->y); sound(0x11); add(4, e->kind == MINE ? 3 : e->kind);
				if (!power.kind && !(dice() & 7)) { power.kind = 1; power.x = e->x; power.y = e->y; }
				e->kind = 0;
			} else sound(0x14);
			break;
		}
		if (s->kind) sprite(SHOT, 6, s->x >> 4, s->y >> 4);
	}
	u8 hurt = 0;
	for (Thing *e = enemy; e < enemy + ENEMIES; e++) if (e->kind) {
		e->x += e->vx; e->t++; u16 tile = 0, k = e->t >> 3 & 1;
		switch (e->kind) {
		case FISH: e->y += wave[(e->x >> 6) & 63] >> 3; tile = k ? FISH1 : FISH0; break;
		case DIVER: if (e->x > (s16)x) e->y += e->y < (s16)y ? 9 : -9; tile = k ? FISH1 : FISH0; break;
		case JELLY: e->y = (e->vy << 4) + wave[e->t >> 1 & 63] * 5; tile = e->t & 16 ? JELLY1 : JELLY0; if (e->t == 40 && e->x > 80 << 4) aim(e->x, e->y, 20 + stage * 3); break;
		case MINE: tile = e->t & 16 ? MINE1 : MINE0; break;
		}
		if (e->x < -(16 << 4)) { e->kind = 0; continue; }
		u16 p = e->hit ? 13 : e->kind == JELLY ? 3 : e->kind == MINE ? 4 : 2; if (e->hit) e->hit--;
		sprite(tile, p, e->x >> 4, e->y >> 4);
		if (near(e, x + (8 << 4), y, 17, 10)) { hurt = 1; if (alive && !safe) { burst(e->x, e->y); e->kind = 0; } }
	}
	for (Thing *s = spit; s < spit + SPITS; s++) if (s->kind) {
		s->x += s->vx; s->y += s->vy; if (s->x < -256 || s->x > 320 << 4 || s->y < -256 || s->y > 180 << 4) { s->kind = 0; continue; }
		if (near(s, x + (8 << 4), y, 12, 6)) { hurt = 1; if (alive && !safe) s->kind = 0; }
		sprite(SPIT, 6, s->x >> 4, s->y >> 4);
	}
	if (power.kind) {
		power.x -= 14; if (power.x < -256) power.kind = 0; else sprite(POWER, 6, power.x >> 4, (power.y >> 4) + (wave[clock & 63] >> 5));
		if (alive && near(&power, x + (8 << 4), y, 22, 14)) { power.kind = 0; if (level < 3) level++; add(4, 5); sound(0x13); }
	}
	if (boss.kind) {
		boss.t++; s16 bx = boss.x >> 4, by = boss.y >> 4;
		if (boss.life) {
			if (boss.x > 244 << 4) boss.x -= 12;
			boss.y = (64 << 4) + wave[(clock >> 2) & 63] * 8;
			if (boss.x <= 250 << 4 && !(boss.t & (stage > 2 ? 31 : 63))) { aim(boss.x + 64, boss.y + (28 << 4), 30 + stage * 4); if (stage > 1) aim(boss.x + 64, boss.y + (8 << 4), 24 + stage * 4); }
			if (!boss.t) { come(DIVER, 324, 30); come(DIVER, 324, 140); }
			if (near(&boss, x - (13 << 4), y - (12 << 4), 43, 26)) hurt = 1;
		} else {
			boss.y += 6; if (!(boss.t & 3)) burst(boss.x + ((dice() & 63) << 4), boss.y + ((dice() & 31) << 4)); if (!(boss.t & 15)) sound(0x12);
			if (boss.t > 110) boss.kind = 0;
		}
		if (boss.life || boss.t & 2) for (u16 i = 0; i < 4; i++) for (u16 k = 0; k < 3; k++) sprite((clock & 16 ? BOSS1 : BOSS0) + i * 3 + k, boss.hit ? 13 : 7, bx + i * 16, by + k * 16);
		if (boss.hit) boss.hit--;
	}
	for (Thing *b = boom; b < boom + BOOMS; b++) if (b->kind) { sprite(BOOM0 + (b->t >> 2), 5, b->x >> 4, b->y >> 4); if (++b->t == 20) b->kind = 0; }
	if (alive) {
		if (safe) safe--; else if (hurt) { shake = 1; }
		if (!(safe & 4)) { u16 t = clock & 4 ? BOAT1 : BOAT0; sprite(t, 1, (s16)x >> 4, (s16)y >> 4); sprite(t + 1, 1, ((s16)x >> 4) + 16, (s16)y >> 4); }
	}
}
static void nothing_there(void) {
	for (u16 i = 0; i < ENEMIES; i++) enemy[i].kind = 0;
	for (u16 i = 0; i < SHOTS; i++) shot[i].kind = 0;
	for (u16 i = 0; i < SPITS; i++) spit[i].kind = 0;
	for (u16 i = 0; i < BOOMS; i++) boom[i].kind = 0;
	power.kind = boss.kind = 0;
}
static void move_on(void) { far_x += 2; near_x += 2; music(); }

static void title(void) {
	stage = 1; scene(); nothing_there(); B(0x10FDAF) = 1;
	text(9, 27, 0, "(C) 2027 PASCAL PAPARA"); text(6, 23, 0, "STICK: MOVE   A: HOLD TO FIRE"); text(12, 4, 0, "BEST"); number(18, 4, 12, best);
	for (;;) {
		for (u16 i = 0; i < 10; i++) for (u16 k = 0; k < 4; k++) sprite(LOGO + i * 4 + k, 11, 80 + i * 16, 48 + k * 16 + (wave[(clock + i * 3) & 63] >> 5));
		s16 b = (clock & 511) - 40; sprite(clock & 4 ? BOAT1 : BOAT0, 1, b, 128); sprite((clock & 4 ? BOAT1 : BOAT0) + 1, 1, b + 16, 128);
		for (u16 i = 0; i < 3; i++) sprite(((clock >> 3) + i) & 1 ? FISH1 : FISH0, 2, b - 60 - i * 24, 128 + (wave[(clock + i * 9) & 63] >> 4));
		show(); move_on();
		text(14, 19, 12, clock & 32 ? "PRESS START" : "           "); if (start) return;
	}
}
static void play(void) {
	static const char *const names[3] = { "STAGE 1", "STAGE 2", "STAGE 3" };
	for (u16 i = 0; i < 7; i++) score[i] = 0;
	lives = 3; level = 1; x = 40 << 4; y = 90 << 4; safe = 120; B(0x10FDAF) = 2; B(0x10FDB6) = 1;
	for (stage = 1; ; stage++) {
		u16 time = 0, out = 0, hold = 0, wait = 1; scene(); nothing_there(); text(2, 3, 12, "SCORE"); text(28, 3, 12, "BOATS");
		for (;;) {
			u8 alive = !out;
			if (alive) {
				if (pad & UP && y > 18 << 4) y -= 32;
				if (pad & DOWN && y < 158 << 4) y += 32;
				if (pad & LEFT && x > 4 << 4) x -= 32;
				if (pad & RIGHT && x < 250 << 4) x += 32;
				if (pad & FIRE) { if (!(hold++ & 7)) { fire(0, 0); if (level > 1) fire(level == 2 ? 80 : -48, level == 2 ? 0 : -14); if (level > 2) fire(48, 14); sound(0x10); } } else hold = 0;
			}
			if (time < 2000) { if (time > 90 && !--wait) { wave_of(); wait = stage > 2 ? 70 : 95; } }
			else if (time == 2100) { boss.kind = 1; boss.x = 330 << 4; boss.y = 64 << 4; boss.life = 30 + (stage > 5 ? 5 : stage) * 15; boss.t = 1; }
			else if (time > 2100 && !boss.kind) break;
			time++;
			things(alive);
			if (shake) {
				shake = 0; burst(x, y); burst(x + 256, y); sound(0x12); out = 90; if (level > 1) level--; lives--;
			}
			show(); move_on(); number(8, 3, 0, score); { char n[2] = { '0' + lives, 0 }; text(34, 3, 0, n); }
			if (time == 2) text(16, 12, 12, names[(u16)(stage - 1) % (u16)3]);
			if (time == 90) text(16, 12, 12, "       ");
			if (time == 2010) text(13, 12, 12, "! BIG FISH !");
			if (time == 2100) text(13, 12, 12, "            ");
			if (out && !--out) { if (!lives) goto over; x = 40 << 4; y = 90 << 4; safe = 150; }
			if (start && alive && !B(0x10FD82)) {
				text(17, 14, 12, "PAUSE"); sound(0x20); sound(0x21);
				do { used = before; show(); } while (!start);
				text(17, 14, 12, "     ");
			}
		}
	}
over:
	text(15, 13, 12, "GAME OVER"); sound(0x20); sound(0x21);
	for (u16 i = 0; i < 7; i++) { if (score[i] > best[i]) { for (u16 k = 0; k < 7; k++) best[k] = score[k]; text(13, 15, 0, "NEW BEST SCORE"); break; } if (score[i] < best[i]) break; }
	for (u16 i = 0; i < 240; i++) { things(0); show(); far_x += 1; }
	B(0x10FDB6) = 2;
}
void game(void) {
	for (volatile u16 *p = (volatile u16 *)0x100000; p < (volatile u16 *)0x101000; p++) *p = 0;
	noise = 0x1D2B; best[3] = 5;
	W(0x3C0006) = 0; sound(3);
	for (;;) { title(); play(); }
}
