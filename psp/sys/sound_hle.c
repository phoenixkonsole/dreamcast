/* Sound of the PSP. Nothing is mixed here: each channel, and each voice of the synthesizer (sceSasCore), is a voice of the sound chip.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "psp.h"
#define BUSY 0x80260002
#define NO_CHANNEL 0x80260005
#define BAD_CHANNEL 0x80260003
static struct Ch { u8 on, mono; int n, l, r, busy; u32 rate; } ch[9];                /* 8: the one with its own rate */
#define LEAD 1600                                   /* samples that lie ready at least: a picture may take long */
static void play(struct Ch *c, int i, u32 at, int l, int r, int wait) {
	if (!c->on) RET(0x80260001); int rest = snd_rest(i), lead = c->n < LEAD ? LEAD - c->n : 0;
	if (!wait && rest > c->n + lead) RET(BUSY);
	/* Who calculates sound the Dreamcast is too slow for would never wait, and nothing else of the program would get on: after half a second
	 * of sound without a wait it has to wait all the same, then the sound has gaps. Now and then it gets another try */
	if (at && good(at)) { if (l > 0xFFFF) l = 0x8000; if (r > 0xFFFF) r = 0x8000; snd_play(i, AT(at), c->n, !c->mono, l, r, c->rate); rest = snd_rest(i); }
	cpu.r[2] = c->n; if (wait && rest > c->n + lead) { c->busy = 0; wait_until(now_us() + (u64)(rest - c->n - lead) * 1000000 / c->rate, 0); cpu.r[2] = c->n; }
	else if (wait && (c->busy += c->n) > 22050) { if (c->busy > 200000) c->busy = 0; wait_until(now_us() + (u64)c->n * 1000000 / c->rate, 0); cpu.r[2] = c->n; }
}
static void h_sceAudioChReserve(void) {
	int i = A0; if (i < 0) { for (i = 7; i >= 0 && ch[i].on; i--) ; if (i < 0) RET(NO_CHANNEL); } if (i > 7) RET(BAD_CHANNEL); if (ch[i].on) RET(NO_CHANNEL);
	ch[i].on = 1; ch[i].n = A1; ch[i].mono = A2 == 0x10; ch[i].l = ch[i].r = 0x8000; ch[i].rate = 44100; snd_open(i); RET(i);
}
#define CH(k) struct Ch *c = &ch[(k) & 7]; if ((k) > 7) RET(BAD_CHANNEL); if (!c->on) RET(0x80260001)
static void h_sceAudioChRelease(void) { CH(A0); c->on = 0; snd_close(A0); RET(0); }
static void h_sceAudioOutput(void) { CH(A0); play(c, A0, A2, A1, A1, 0); }
static void h_sceAudioOutputBlocking(void) { CH(A0); play(c, A0, A2, A1, A1, 1); }
static void h_sceAudioOutputPanned(void) { CH(A0); play(c, A0, A3, A1, A2, 0); }
static void h_sceAudioOutputPannedBlocking(void) { CH(A0); play(c, A0, A3, A1, A2, 1); }
static int rest_of(int i) { int r = snd_rest(i); return r > ch[i].n ? ch[i].n : r; }
static void h_sceAudioGetChannelRestLen(void) { CH(A0); RET(rest_of(A0)); }
static void h_sceAudioGetChannelRestLength(void) { CH(A0); RET(rest_of(A0)); }
static void h_sceAudioSetChannelDataLen(void) { CH(A0); c->n = A1; RET(0); }
static void h_sceAudioChangeChannelConfig(void) { CH(A0); c->mono = A1 == 0x10; RET(0); }
static void h_sceAudioChangeChannelVolume(void) { CH(A0); c->l = A1; c->r = A2; RET(0); }
static void reserve8(int n, u32 rate) { if (ch[8].on) RET(0x80268002); ch[8].on = 1; ch[8].mono = 0; ch[8].n = n; ch[8].rate = rate ? rate : 44100; snd_open(8); RET(0); }
static void h_sceAudioOutput2Reserve(void) { reserve8(A0, 44100); }
static void h_sceAudioOutput2Release(void) { ch[8].on = 0; snd_close(8); RET(0); }
static void h_sceAudioOutput2OutputBlocking(void) { play(&ch[8], 8, A1, A0, A0, 1); }
static void h_sceAudioOutput2ChangeLength(void) { ch[8].n = A0; RET(0); }
static void h_sceAudioOutput2GetRestSample(void) { RET(rest_of(8)); }
static void h_sceAudioSRCChReserve(void) { reserve8(A0, A1); }
static void h_sceAudioSRCChRelease(void) { ch[8].on = 0; snd_close(8); RET(0); }
static void h_sceAudioSRCOutputBlocking(void) { play(&ch[8], 8, A1, A0, A0, 1); }

/* ---- the synthesizer: samples go into the memory of the sound chip once; envelopes are followed here and set as volumes */
#define TOP 0x40000000
enum { ATTACK, DECAY, SUSTAIN, RELEASE, OFF };
static struct Voice { u32 at, size; int n, loop, pitch, vol[2], on, paused, phase, ended, pcm, noise; u32 rate[4]; u8 mode[4]; s32 level, height; u64 pos; u32 sum; } voice[32];
static int grain = 256, sas_rate = 44100, outmode;
static void vag(struct Voice *v, int i) {           /* compressed samples: 28 in 16 bytes */
	static const s8 k[5][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } }; const u8 *p = AT(v->at); int blocks = v->size / 16, n = 0, s1 = 0, s2 = 0, loop = -1, again = v->loop; v->loop = -1;
	s16 *o = memalign(32, blocks * 56 + 64); if (!o) { v->n = 0; return; }
	for (int b = 0; b < blocks; b++, p += 16) {
		int f = p[0] >> 4, s = p[0] & 15, flag = p[1]; if (f > 4) f = 0; if (flag == 7) break; if (flag == 6) loop = n;
		for (int j = 0; j < 28; j++) { int d = p[2 + j / 2] >> (j & 1) * 4 & 15, x = ((s16)(d << 12) >> s) + ((s1 * k[f][0] + s2 * k[f][1]) >> 6); x = x < -32768 ? -32768 : x > 32767 ? 32767 : x; s2 = s1; s1 = x; o[n++] = x; }
		if (flag == 3) { if (loop < 0) loop = 0; v->loop = loop; break; } if (flag == 1) break;
	}
	if (again && v->loop < 0 && loop >= 0) v->loop = loop; v->n = n; voice_data(i, o, n, v->loop); free(o);
}
static void volumes(int i) { struct Voice *v = &voice[i]; int e = v->height >> 15; int l = v->paused ? 0 : v->vol[0] * e >> 15, r = v->paused ? 0 : v->vol[1] * e >> 15; voice_set(i, (u32)v->pitch * (u32)sas_rate / 44100, l, r); }
#define V(k) struct Voice *v = &voice[(k) & 31]; if ((k) > 31) RET(0x80420010)
static void h___sceSasInit(void) { grain = A1; sas_rate = cpu.r[8] ? cpu.r[8] : 44100; for (int i = 0; i < 32; i++) { voice_stop(i); memset(&voice[i], 0, sizeof *voice); voice[i].phase = OFF; voice[i].ended = 1; voice[i].pitch = 4096; } RET(0); }
static u32 look(const u8 *p, u32 n) { u32 h = n; for (u32 i = 0; i + 4 <= n; i += n > 4096 ? 64 : 16) { u32 w; memcpy(&w, p + i, 4); h = (h << 5 | h >> 27) ^ w; } return h; }
static void h___sceSasSetVoice(void) { V(A1); u32 s = look(AT(A2), A3); if (v->at == A2 && v->size == A3 && v->sum == s && !v->pcm && v->n) RET(0); voice_stop(A1); v->on = 0; v->at = A2; v->size = A3; v->loop = cpu.r[8]; v->pcm = 0; v->sum = s; vag(v, A1); RET(0); }
static void h___sceSasSetVoicePCM(void) { V(A1); voice_stop(A1); v->on = 0; v->at = A2; v->size = A3; v->loop = (s32)cpu.r[8] < 0 ? -1 : (s32)cpu.r[8]; v->pcm = 1; v->n = A3; voice_data(A1, AT(A2), A3, v->loop); RET(0); }
static void h___sceSasSetPitch(void) { V(A1); v->pitch = A2; if (v->on) volumes(A1); RET(0); }
static void h___sceSasSetVolume(void) { V(A1); v->vol[0] = abs((int)A2) * 8; v->vol[1] = abs((int)A3) * 8; if (v->on) volumes(A1); RET(0); }
static void h___sceSasSetKeyOn(void) { V(A1); if (!v->n) RET(0); v->on = 1; v->ended = 0; v->phase = ATTACK; v->height = v->mode[0] == 5 ? (s32)v->rate[0] : 0; v->pos = 0; volumes(A1); voice_start(A1); RET(0); }
static void h___sceSasSetKeyOff(void) { V(A1); if (v->on) v->phase = RELEASE; RET(0); }
static void h___sceSasSetNoise(void) { V(A1); v->noise = A2; RET(0); }
static void h___sceSasSetADSR(void) { V(A1); u32 k[4] = { A3, cpu.r[8], cpu.r[9], cpu.r[10] }; for (int i = 0; i < 4; i++) if (A2 >> i & 1) v->rate[i] = k[i]; RET(0); }
static void h___sceSasSetADSRmode(void) { V(A1); u32 k[4] = { A3, cpu.r[8], cpu.r[9], cpu.r[10] }; for (int i = 0; i < 4; i++) if (A2 >> i & 1) v->mode[i] = k[i]; RET(0); }
static void h___sceSasSetSL(void) { V(A1); v->level = A2; RET(0); }
static u32 rate_of(int n) { if (n == 0x7F) return 0; u32 r = (7u - (n & 3)) << 26 >> (n >> 2); return r ? r : 1; }
static void h___sceSasSetSimpleADSR(void) {
	V(A1); u32 a = A2, b = A3; v->rate[0] = rate_of(a >> 8 & 127); v->mode[0] = a & 0x8000 ? 2 : 0; v->rate[1] = (a >> 4 & 15) ? 0x80000000u >> (a >> 4 & 15) : 0x7FFFFFFF; v->mode[1] = 3; v->level = ((a & 15) + 1) << 26;
	v->rate[2] = rate_of(b >> 6 & 127); v->mode[2] = b >> 13 & 7; static const u8 m[8] = { 0, 0, 1, 1, 2, 2, 3, 3 }; v->mode[2] = m[v->mode[2]]; int r = b & 31; v->mode[3] = b & 32 ? 3 : 1; v->rate[3] = r == 31 ? 0 : v->mode[3] == 3 ? 0x80000000u >> r : r == 30 ? 0x40000000 : r == 29 ? 1 : 0x10000000u >> r; RET(0);
}
static void h___sceSasGetEndFlag(void) { u32 m = 0; for (int i = 0; i < 32; i++) m |= (u32)voice[i].ended << i; RET(m); }
static void h___sceSasGetEnvelopeHeight(void) { V(A1); RET(v->height); }
static void h___sceSasGetAllEnvelopeHeights(void) { for (int i = 0; i < 32; i++) M32(A1 + i * 4) = voice[i].height; RET(0); }
static void h___sceSasSetPause(void) { for (int i = 0; i < 32; i++) if (A1 >> i & 1) { voice[i].paused = A2 != 0; if (voice[i].on) volumes(i); } RET(0); }
static void h___sceSasGetPauseFlag(void) { u32 m = 0; for (int i = 0; i < 32; i++) m |= (u32)voice[i].paused << i; RET(m); }
static void h___sceSasGetGrain(void) { RET(grain); }
static void h___sceSasSetGrain(void) { grain = A1; RET(0); }
static void h___sceSasGetOutputmode(void) { RET(outmode); }
static void h___sceSasSetOutputmode(void) { outmode = A1; RET(0); }
static void h___sceSasRevType(void) { RET(0); }
static void h___sceSasRevParam(void) { RET(0); }
static void h___sceSasRevEVOL(void) { RET(0); }
static void h___sceSasRevVON(void) { RET(0); }
static void step(void) {
	for (int i = 0; i < 32; i++) {
		struct Voice *v = &voice[i]; if (!v->on || v->paused) continue; v->pos += (u64)grain * (u32)v->pitch; 
		for (int left = grain; left > 0; left -= 32) {
			int p = v->phase; if (p >= OFF) break; s64 h = v->height, r = (s64)v->rate[p] * 32;
			switch (v->mode[p]) { case 0: h += r; break; case 1: h -= r; break; case 2: h += h <= 0x30000000 ? r : r / 4; break; case 3: h -= (s64)((double)h * v->rate[p] / 4294967296. * 32) + 8; break; case 4: h += (s64)((double)(TOP - h) * v->rate[p] / 4294967296. * 32) + 8; break; case 5: h = v->rate[p]; break; }
			if (h > TOP) h = TOP; if (h < 0) h = 0; v->height = h;
			if (p == ATTACK && h >= TOP) v->phase = DECAY; else if (p == DECAY && h <= v->level) v->phase = SUSTAIN; else if (p == RELEASE && !h) v->phase = OFF;
		}
		if (v->phase == OFF || (v->loop < 0 && v->pos >> 12 >= (u64)v->n)) { v->on = 0; v->ended = 1; v->height = 0; v->phase = OFF; voice_stop(i); } else volumes(i);
	}
}
/* the sound chip plays the voices by itself: what the program passes on to a channel is silence, in time with them */
static void h___sceSasCore(void) { step(); memset(AT(A1), 0, grain * (outmode ? 2 : 4)); RET(0); }
static void h___sceSasCoreWithMix(void) { step(); s16 *s = AT(A1); int l = A2, r = A3; if (l != 4096 || r != 4096) for (int i = 0; i < grain; i++) { s[i * 2] = s[i * 2] * l >> 12; s[i * 2 + 1] = s[i * 2 + 1] * r >> 12; } RET(0); }
void sound_reset(void) { memset(ch, 0, sizeof ch); memset(voice, 0, sizeof voice); for (int i = 0; i < 32; i++) { voice[i].phase = OFF; voice[i].ended = 1; } snd_reset(); }

const Call sound_calls[] = {
	CALL(sceAudioChReserve), CALL(sceAudioChRelease), CALL(sceAudioOutput), CALL(sceAudioOutputBlocking), CALL(sceAudioOutputPanned), CALL(sceAudioOutputPannedBlocking), CALL(sceAudioGetChannelRestLen), CALL(sceAudioGetChannelRestLength), CALL(sceAudioSetChannelDataLen), CALL(sceAudioChangeChannelConfig), CALL(sceAudioChangeChannelVolume), CALL(sceAudioOutput2Reserve), CALL(sceAudioOutput2Release), CALL(sceAudioOutput2OutputBlocking), CALL(sceAudioOutput2ChangeLength), CALL(sceAudioOutput2GetRestSample), CALL(sceAudioSRCChReserve), CALL(sceAudioSRCChRelease), CALL(sceAudioSRCOutputBlocking),
	CALL(__sceSasInit), CALL(__sceSasSetVoice), CALL(__sceSasSetVoicePCM), CALL(__sceSasSetPitch), CALL(__sceSasSetVolume), CALL(__sceSasSetKeyOn), CALL(__sceSasSetKeyOff), CALL(__sceSasSetNoise), CALL(__sceSasSetADSR), CALL(__sceSasSetADSRmode), CALL(__sceSasSetSL), CALL(__sceSasSetSimpleADSR), CALL(__sceSasGetEndFlag), CALL(__sceSasGetEnvelopeHeight), CALL(__sceSasGetAllEnvelopeHeights), CALL(__sceSasSetPause), CALL(__sceSasGetPauseFlag), CALL(__sceSasGetGrain), CALL(__sceSasSetGrain), CALL(__sceSasGetOutputmode), CALL(__sceSasSetOutputmode), CALL(__sceSasRevType), CALL(__sceSasRevParam), CALL(__sceSasRevEVOL), CALL(__sceSasRevVON), CALL(__sceSasCore), CALL(__sceSasCoreWithMix), { NULL }
};
