/* Plays films without the PS2. A program that shows a film keeps the whole console busy: here that would be two pictures a second. So the creator has
 * left only its first pictures in the place where the program looks (ps2films.py), and the film lies behind everything else. When the program begins
 * to read it, it stands still, the film is played from here, and then the program has little left to show. Films of Sony (a program stream of MPEG-2
 * with plain sound or that of the sound chip) and of Electronic Arts (pieces with a name). (c) 2027 Pascal Papara. GPL v3 or later. */
#include <string.h>
#include "film.h"
#define SOUND_ROOM 65536u                           /* a power of two */
static u8 *video, *noise; static u32 video_n, video_most, done, seen;      /* the stream of pictures: bytes, room; so many belong to pictures that were shown; looked through for the next one */
static u32 in_, out_;                               /* of the sound: bytes that came and went */
static u8 hold[64]; static int held, over; static int ea, into, channels, hz, form; static u32 left;      /* of the piece that is coming: where it goes (1 pictures, 2 sound), what is missing */
static s64 first_v, first_s; static int played, hungry;      /* hungry: there is no complete picture */
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static int need(int n) { while (held < n) { const int r = film_more(hold + held, n - held); if (r < 0) over = 1; if (r <= 0) return 0; held += r; } return 1; }
static void noise_in(const u8 *p, u32 n) { for (; n; n--) noise[in_++ & (SOUND_ROOM - 1)] = *p++; }
static void noise_out(u8 *p, u32 n) { for (; n; n--) *p++ = noise[out_++ & (SOUND_ROOM - 1)]; }
static s64 stamp(const u8 *p) { return (s64)(p[0] >> 1 & 7) << 30 | (p[1] << 22) | (p[2] >> 1) << 15 | p[3] << 7 | p[4] >> 1; }
/* takes the film apart, as far as there is room. 0: it cannot go on now */
static int part(void) {
	static u8 some[2048];
	while (left && into != 1) {
		const u32 room = SOUND_ROOM - (in_ - out_); u32 n = left < sizeof some ? left : sizeof some; if (into == 2 && n > room) n = room; if (!n) return 0;
		const int r = film_more(some, n); if (r < 0) over = 1; if (r <= 0) return 0; if (into == 2) noise_in(some, r); left -= r;
	}
	if (left) {
		if (video_n == video_most) { if (!done || (done < video_most / 2 && !hungry)) return 0; memmove(video, video + done, video_n - done); video_n -= done; seen -= done; done = 0; }
		u32 n = video_most - video_n; if (n > left) n = left; const int r = film_more(video + video_n, n); if (r < 0) over = 1; if (r <= 0) return 0; video_n += r; left -= r; return 1;
	}
	if (ea) {
		if (!need(8)) return 0; const u32 n = le32(hold + 4); held = 0; if (n < 8 || n > 4 << 20) { over = 1; return 0; } left = n - 8; into = 0;
		if (!memcmp(hold, "MPCh", 4)) into = 1; else if (!memcmp(hold, "SCDl", 4) && hz) { if (left > SOUND_ROOM - 4) return 1; if (SOUND_ROOM - (in_ - out_) < 4) { held = 8; return 0; } noise_in((const u8 *)&left, 4); into = 2; } else if (!memcmp(hold, "SCEl", 4)) { over = 1; return 0; }
		else if (!memcmp(hold, "SCHl", 4) && left <= 1024) {      /* what the sound is: number, how many bytes, value */
			static u8 h[1024]; for (u32 k = 0; k < left;) { const int r = film_more(h + k, left - k); if (r < 0) { over = 1; return 0; } if (!r && film_wait()) { over = 1; return 0; } k += r; } const u8 *p = h + 4, *e = h + left; left = 0; hz = 22050; channels = 1; form = 0;
			while (p < e && *p != 0xFF) { const int what = *p++; if (what >= 0xFC || p >= e) { if (what == 0xFD || what == 0xFC || what == 0xFE) continue; break; } const int k = *p++; u32 v = 0; for (int i = 0; i < k && p < e; i++) v = v << 8 | *p++; if (what == 0x82) channels = v; else if (what == 0x84) hz = v; else if (what == 0xA0 || what == 0x83) form = v; }
			if (form != 10 || channels < 1 || channels > 2 || hz > 48000) hz = 0; else form = 4;
		}
		return 1;
	}
	if (!need(6)) return 0;
	if (hold[0] | hold[1] || hold[2] != 1) { memmove(hold, hold + 1, --held); return 1; }
	const int c = hold[3];
	if (c == 0xB9) { over = 1; return 0; }
	if (c == 0xBA) { if (!need(14)) return 0; left = hold[13] & 7; into = held = 0; return 1; }
	if (c < 0xBB) { memmove(hold, hold + 1, --held); return 1; }
	left = (u32)hold[4] << 8 | hold[5]; if (c != 0xE0 && c != 0xBD) { into = held = 0; return 1; } if (left < 3) { held = 0; into = 0; return 1; }
	if (!need(9)) return 0; const int more = hold[8]; if (more > 40 || (u32)more + 3 > left) { left -= 3; into = held = 0; return 1; } const int sound = c == 0xBD; if (!need(9 + more + sound * 4)) return 0; left -= 3 + more; held = 0; into = 1;
	if (hold[7] >> 6 && more >= 5) { const s64 t = stamp(hold + 9); s64 *f = sound ? &first_s : &first_v; if (*f < 0) *f = t; }
	if (!sound) return 1;
	if (left < 4) { into = 0; return 1; } left -= 4; into = hold[9 + more] == 0xFF && (hold[10 + more] & 0xF0) == 0xA0 ? 2 : 0; if (hold[10 + more] & 15 || (form < 0)) into = 0;      /* the first track only */
	if (into == 2 && !hz) {                         /* it begins with what it is */
		if (left < 40 || !need(40)) { if (left < 40) into = 0; else { held = 0; over = 1; } return 1; } left -= 40; held = 0;
		if (memcmp(hold, "SShd", 4) || memcmp(hold + 32, "SSbd", 4)) { into = 0; form = -1; return 1; } form = le32(hold + 8); hz = le32(hold + 12); channels = le32(hold + 16); if (le32(hold + 20) != 512 || channels < 1 || channels > 2 || hz < 4000 || hz > 48000 || form < 1 || form > 2) { into = hz = 0; form = -1; }
	}
	return 1;
}

/* ---- sound, as much as there is room for */
static s16 pcm[56 * 2 * 40]; static int pcm_n, pcm_at; static int was[2][2];
static int limit(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static int more_sound(void) {                       /* the next piece into pcm. 0: there is none */
	static u8 b[4096]; pcm_at = pcm_n = 0; if (!hz) return 0;
	if (form == 4) {
		static u32 n; static int known; if (in_ == out_) known = 0; if (!known) { if (in_ - out_ < 4) return 0; noise_out((u8 *)&n, 4); known = 1; } if (in_ - out_ < n) return 0; known = 0; const u32 from = out_, end = out_ + n; if (n < 12 + 4u * channels) { out_ = end; return 1; }
		noise_out(b, 8 + 4 * channels); const u32 samples = le32(b); u32 at_[2] = { le32(b + 8), channels > 1 ? le32(b + 12) : 0 }; if (samples > sizeof pcm / 4) { out_ = end; return 1; }
		static const s16 f[4][2] = { { 0, 0 }, { 240, 0 }, { 460, -208 }, { 392, -220 } };
		for (int c = 0; c < channels; c++) {
			const u32 begin = 8 + 4 * channels + at_[c]; if (begin + 4 > n) break; out_ = from + begin; u32 rest = n - begin - 4; noise_out(b, 4); int a = (s16)(b[0] | b[1] << 8), o = (s16)(b[2] | b[3] << 8);
			for (u32 i = 0; i < samples && rest >= 15; ) {
				noise_out(b, 1); rest--;
				if (b[0] == 0xEE) { if (rest < 60) break; noise_out(b, 60); rest -= 60; a = (s16)(b[0] << 8 | b[1]); o = (s16)(b[2] << 8 | b[3]); for (int k = 0; k < 28 && i < samples; k++, i++) pcm[i * 2 + c] = (s16)(b[4 + k * 2] << 8 | b[5 + k * 2]); continue; }
				const int x = f[b[0] >> 4 & 3][0], y = f[b[0] >> 4 & 3][1], sh = 20 - (b[0] & 15); noise_out(b, 14); rest -= 14;
				for (int k = 0; k < 28 && i < samples; k++, i++) { const int q = k & 1 ? b[k >> 1] & 15 : b[k >> 1] >> 4, v = limit((((q ^ 8) - 8) * (1 << sh) + a * x + o * y + 128) >> 8); o = a; a = v; pcm[i * 2 + c] = v; }
			}
		}
		out_ = end; if (channels == 1) for (u32 i = 0; i < samples; i++) pcm[i * 2 + 1] = pcm[i * 2]; pcm_n = samples; return 1;
	}
	const u32 n = 512 * channels; if (in_ - out_ < n) return 0; noise_out(b, n);
	for (int c = 0; c < channels; c++) {
		const u8 *s = b + c * 512; int i = 0;
		if (form == 1) for (; i < 256; i++) pcm[i * 2 + c] = (s16)(s[i * 2] | s[i * 2 + 1] << 8);
		else for (int k = 0; k < 32; k++, s += 16) {
			static const s8 f0[5] = { 0, 60, 115, 98, 122 }, f1[5] = { 0, 0, -52, -55, -60 }; const int sh = s[0] & 15, w = s[0] >> 4 > 4 ? 0 : s[0] >> 4;
			for (int j = 0; j < 28; j++, i++) { const int v = limit(((s16)((s[2 + j / 2] >> (j & 1) * 4) << 12) >> sh) + ((f0[w] * was[c][0] + f1[w] * was[c][1]) >> 6)); was[c][1] = was[c][0]; was[c][0] = v; pcm[i * 2 + c] = v; }
		}
		pcm_n = i;
	}
	if (channels == 1) for (int i = 0; i < pcm_n; i++) pcm[i * 2 + 1] = pcm[i * 2]; return 1;
}
static void sound(void) { for (;;) { if (pcm_at == pcm_n && !more_sound()) return; if (pcm_at == pcm_n) continue; const int r = snd_write(pcm + pcm_at * 2, (pcm_n - pcm_at) * 4); if (r <= 0) return; pcm_at += r / 4; } }

/* ---- pictures. Where the next one ends in the stream; 0: it is not complete */
static u32 next_end(void) {
	static int inside; if (seen == done) inside = 0; const u8 *v = video; u32 i = seen;
	for (; i + 4 <= video_n; i += 4) {
		i = mpeg_code(v + i, v + video_n) - v; if (i + 4 > video_n) break; const int c = v[i + 3];
		if (inside && (!c || c == 0xB3 || c == 0xB8 || c == 0xB7)) { seen = i; inside = 0; return i; } if (!c) inside = 1;
	}
	seen = i < video_n ? i : video_n; if (seen < done) seen = done; if (over && !left && video_n > done + 4 && inside) { inside = 0; seen = video_n; return video_n; } return 0;
}
static void play(u32 at_, u32 n) {
	u64 from = 0; u32 late = 0, worst = 0, taken = 0; int ready = 0, last = 0, begun = 0; u8 *room = film_begin(at_, n); if (!room) { say("film: no memory"); return; }
	noise = room; video = room + SOUND_ROOM; video_most = 320 << 10; u8 *const pictures = video + video_most + 64; mpeg_start(pictures, FILM_ROOM - (pictures - room));
	hungry = 0; video_n = done = seen = in_ = out_ = left = 0; held = over = into = channels = hz = form = pcm_n = pcm_at = played = 0; first_v = first_s = -1; memset(was, 0, sizeof was); need(4); ea = held >= 4 && !memcmp(hold, "SCHl", 4);
	while (held < 4 && !over) { if (film_wait()) goto end; need(4); ea = held >= 4 && !memcmp(hold, "SCHl", 4); }
	for (;;) {
		for (int k = 0; k < 24 && !over && part(); k++) ;
		if (!begun) {                               /* a little in advance */
			if (!over && video_n < video_most * 3 / 4 && in_ - out_ < SOUND_ROOM * 3 / 4) { if (film_wait()) break; continue; } begun = 1;
			if (hz) { snd_stream(hz, 16, 2); sound(); } from = film_us(); if (hz && first_v >= 0 && first_s >= 0) { const s64 d = first_v - first_s; if (d > 0 && d < 90000) from += d * 100 / 9; }
		}
		if (hz) sound();
		if (!ready) {
			const u32 e = next_end(), number = played + mpeg.left_out; const s64 behind = mpeg.rate ? (s64)(film_us() - from) - (s64)number * 1000000000 / mpeg.rate : 0;
			hungry = !e; if (e) {
				const u64 t = film_us(); ready = mpeg_picture(video + done, video + e, behind > 60000); done = e; if (!mpeg.w && played + mpeg.bad > 20) break;
				if (ready) film_picture(&mpeg.out, mpeg.w, mpeg.h, mpeg.line); const u32 us = film_us() - t; taken += us; if (us > worst) worst = us;
			} else if (over && !left) { if (last) break; last = 1; if ((ready = mpeg_rest())) film_picture(&mpeg.out, mpeg.w, mpeg.h, mpeg.line); continue; }
			else if (video_n - done >= video_most - 4) break;      /* one picture that is larger than all there is room for */
			else { if (film_wait()) break; continue; }
			if (!ready) continue; if (behind > 90000) late++; if (behind > 1500000) from += behind;      /* the disc could not follow */
		}
		const s64 wait = mpeg.rate ? (s64)(from + (u64)(played + mpeg.left_out) * 1000000000 / mpeg.rate - film_us()) : 0;
		if (wait > 4000) { if (film_wait()) break; continue; }
		film_show(); ready = 0; played++;
#ifdef FILM_MOST                                    /* for tests */
		if (played >= FILM_MOST) break;
#endif
#ifdef STATS
		if (!(played % 250)) { say("film: picture %d after %u ms, %u left out, %u late, %u bad, %u us for each, %u at most, %u KB of pictures, %u of sound waiting", played, (u32)((film_us() - from) / 1000), mpeg.left_out, late, mpeg.bad, taken / 250, worst, (video_n - done) >> 10, (in_ - out_) >> 10); taken = worst = 0; }
#endif
	}
end:
	say("film: %d x %d, %d shown, %u left out, %u late, %u bad, %u us for each, %u at most, sound %d Hz", mpeg.w, mpeg.h, played, mpeg.left_out, late, mpeg.bad, taken / (played + 1), worst, hz);
	film_end();
}
void film_look(u32 sector, u32 n) {
	static u32 last, when, busy; u32 at_, size; if (busy || !n || !image_film(sector, &at_, &size)) return; const u32 t = film_us() / 1000; if (last == sector && t - when < 5000) return;      /* programs look at the beginning more than once */
	busy = 1; play(at_, size); busy = 0; last = sector; when = film_us() / 1000;
}
