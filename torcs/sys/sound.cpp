/* Engines, tyres, crashes on the AICA. (c) 2026 Pascal Papara, GPL v3 */
#include "dc.h"
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/aica_comm.h>
#include <stdlib.h>
#include <initializer_list>
#include <string.h>
#include "sound.h"
#include "files.h"
#include "data.h"

struct Sample { sfxhnd_t s; int rate; uint32_t samples; };
struct Loop { int ch; const Sample *of; int vol; };
enum { SKID, ROAD, GRASS, GRAVEL, SCRAPE, AXLE, TURBO, BACKFIRE, CRASH, BOTTOM = CRASH + 6, GEAR, NSOUND };
static const char *const names[NSOUND] = { "skid", "road", "grass", "gravel", "scrape", "axle", "turbo", "backfire", "crash1", "crash2", "crash3", "crash4", "crash5", "crash6", "bottom", "gear" };
static Sample sounds[NSOUND], engines[MOST_CARS];
static bool shared[MOST_CARS];
enum { NENGINE = 4 };
static Loop engine[NENGINE], tyres, ground, scrape, turbo;
static int engine_car[NENGINE];

static Sample load(const char *f)
{
	const SoundRec *r = (const SoundRec *)f;
	Sample s = { SFXHND_INVALID, 0, 0 };
	if (!r || !r->samples) return s;
	s.rate = r->rate;
	s.samples = r->samples;
	s.s = snd_sfx_load_raw_buf((char *)(r + 1), r->samples * 2, r->rate, 16, 1);
	return s;
}

static void loop_set(Loop *l, const Sample *s)
{
	if (l->of == s) return;
	if (l->ch < 0) l->ch = snd_sfx_chn_alloc(); else snd_sfx_stop(l->ch);
	l->of = s;
	l->vol = 0;
	if (l->ch < 0 || !s || s->s == SFXHND_INVALID) return;
	sfx_play_data_t d = {};
	d.chn = l->ch; d.idx = s->s; d.vol = 0; d.pan = 128; d.loop = 1; d.freq = s->rate;
	snd_sfx_play_ex(&d);
}

static void loop_at(Loop *l, float pitch, float vol, float pan)
{
	int v = vol <= 0 ? 0 : vol > 255 ? 255 : (int)vol;
	if (l->ch < 0 || !l->of || (!v && !l->vol)) return;
	l->vol = v;
	AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
	cmd->cmd = AICA_CMD_CHAN; cmd->timestamp = 0; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = l->ch;
	chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN;
	chan->freq = (int)(l->of->rate * pitch); chan->vol = v; chan->pan = pan < 0 ? 0 : pan > 255 ? 255 : (int)pan;
	snd_sh4_to_aica(tmp, cmd->size);
}

int sound_init(void)
{
	snd_init();
	for (int i = 0; i < NSOUND; i++) {
		char name[32] = "sound/";
		strcat(name, names[i]);
		sounds[i] = load(tc_file(name, 0));
	}
	for (auto &e : engines) e.s = SFXHND_INVALID;
	for (auto l : { &engine[0], &engine[1], &engine[2], &engine[3], &tyres, &ground, &scrape, &turbo }) l->ch = -1;
	for (auto &c : engine_car) c = -1;
	loop_set(&tyres, &sounds[SKID]);
	loop_set(&scrape, &sounds[SCRAPE]);
	loop_set(&turbo, &sounds[TURBO]);
	printf("TC sound memory free: %d KB\n", (int)snd_mem_available() / 1024);
	return 0;
}

void sound_no_cars(void)
{
	for (int i = 0; i < NENGINE; i++) { loop_set(&engine[i], 0); engine_car[i] = -1; }
	for (int i = 0; i < MOST_CARS; i++) {
		if (engines[i].s != SFXHND_INVALID && !shared[i]) snd_sfx_unload(engines[i].s);
		engines[i].s = SFXHND_INVALID;
		shared[i] = false;
	}
}

void sound_car(int slot, const char *file)
{
	static uint32_t sum[MOST_CARS];
	unsigned size;
	const char *f = tc_in(file, "engine", &size);
	if (!f) return;
	uint32_t h = size;
	for (unsigned i = 0; i + 4 <= size; i += 4) h = h * 31 + *(const uint32_t *)(f + i);
	sum[slot] = h;
	for (int i = 0; i < slot; i++) if (engines[i].s != SFXHND_INVALID && sum[i] == h) { engines[slot] = engines[i]; shared[slot] = true; return; }
	engines[slot] = load(f);
	shared[slot] = false;
	for (int i = 0; engines[slot].s == SFXHND_INVALID && i < slot; i++) if (engines[i].s != SFXHND_INVALID) { engines[slot] = engines[i]; shared[slot] = true; }
}

static void once(int s, float vol, float pan) { if (vol > 4 && sounds[s].s != SFXHND_INVALID) snd_sfx_play(sounds[s].s, vol > 255 ? 255 : (int)vol, (int)pan); }

void sound_beep(int kind, int volume) { once(kind == 2 ? BACKFIRE : GEAR, (kind ? 200 : 110) * volume / 10.0f, 128); }

void sound_race(const tCarElt *const *who, int players, const float (*cam)[3], int volume)
{
	const float k = volume / 10.0f;
	if (!players || !tc.s) {
		for (auto &e : engine) loop_at(&e, 1, 0, 128);
		for (auto l : { &tyres, &ground, &scrape, &turbo }) loop_at(l, 1, 0, 128);
		return;
	}
	/* the nearest engines; a channel stays with its car as long as it is among them */
	const int n = tc.s->_ncars;
	float loud[MOST_CARS], side[MOST_CARS], skid = 0, off = 0, rub = 0, blow = 0;
	for (int i = 0; i < n; i++) {
		tCarElt *car = &tc.carList[i];
		loud[i] = 0;
		side[i] = 128;
		float near_ = 1e9f;
		for (int p = 0; p < players; p++) {
			const float x = car->_pos_X - cam[p][0], y = car->_pos_Y - cam[p][1], z = car->_pos_Z - cam[p][2], d = sqrtf(x * x + y * y + z * z) + .1f;
			if (d >= near_) continue;
			near_ = d;
			const float yaw = who[p]->_yaw;
			side[i] = car == who[p] ? 128 : 128 + 90 * (x * sinf(yaw) - y * cosf(yaw)) / d;
			if (players > 1) side[i] = p ? 178 : 78;
		}
		const float far_ = 1 / (1 + near_ * near_ / 260);
		bool mine = false;
		for (int p = 0; p < players; p++) mine |= who[p] == car;
		if (!(car->_state & RM_CAR_STATE_NO_SIMU)) loud[i] = (90 + 90 * car->_accelCmd) * (mine ? 1 : far_ * .9f);
		for (int w = 0; w < 4; w++) skid = MAX(skid, car->_skid[w] * far_);
		if (mine) {
			for (int w = 0; w < 4; w++) {
				const tTrackSeg *s = car->priv.wheel[w].seg;
				if (s && s->surface && (s->surface->kRoughness > .02f || s->surface->kRollRes > .02f)) off = MAX(off, MIN(1.0f, car->pub.speed / 40));
			}
			const char *t = GfParmGetStr(car->_carHandle, SECT_ENGINE, PRM_TURBO, "false");
			if (*t == 't') blow = MAX(blow, car->_accelCmd * car->_enginerpm / car->_enginerpmMax);
		}
		const int hit = car->priv.collision;
		if (hit) {
			if (hit & 1) rub = MAX(rub, far_);
			if (hit & 8) once(CRASH + rand() % 6, 230 * far_ * k, side[i]);
			else if (hit & 16) once(BOTTOM, 160 * far_ * k, side[i]);
			else if (hit & 2) once(CRASH, 120 * far_ * k, side[i]);
			car->priv.collision = 0;
		}
		static int gear[MOST_CARS];
		if (mine && gear[i] != car->_gear) { once(GEAR, 80 * k, side[i]); if (car->_gear < gear[i] && car->_gear > 0 && car->_enginerpm > car->_enginerpmRedLine * .7f) once(BACKFIRE, 60 * k, side[i]); gear[i] = car->_gear; }
	}
	bool want[MOST_CARS] = {};
	for (int j = 0; j < NENGINE && j < n; j++) {
		int best = -1;
		for (int i = 0; i < n; i++) if (!want[i] && loud[i] > 3 && (best < 0 || loud[i] > loud[best])) best = i;
		if (best >= 0) want[best] = true;
	}
	for (int j = 0; j < NENGINE; j++) if (engine_car[j] >= 0 && (engine_car[j] >= n || !want[engine_car[j]])) { engine_car[j] = -1; loop_at(&engine[j], 1, 0, 128); }
	for (int i = 0; i < n; i++) if (want[i]) {
		int j;
		for (j = 0; j < NENGINE && engine_car[j] != i; j++) { }
		if (j == NENGINE) {
			for (j = 0; j < NENGINE && engine_car[j] >= 0; j++) { }
			if (j == NENGINE) continue;
			engine_car[j] = i;
			loop_set(&engine[j], &engines[i]);
		}
		const tCarElt *car = &tc.carList[i];
		static float scale[MOST_CARS];
		static void *of[MOST_CARS];
		if (of[i] != car->_carHandle) { of[i] = car->_carHandle; scale[i] = GfParmGetNum(car->_carHandle, "Sound", "rpm scale", NULL, 1); }
		loop_at(&engine[j], MAX(.1f, scale[i] * car->_enginerpm / 600), loud[i] * k, side[i]);
	}
	const Sample *g = tc.track && strstr(tc.track->category, "dirt") ? &sounds[GRAVEL] : &sounds[GRASS];
	if (ground.of != g) loop_set(&ground, g);
	loop_at(&tyres, .85f + .3f * MIN(1.0f, skid), skid > .1f ? MIN(1.0f, skid) * 120 * k : 0, 128);
	loop_at(&ground, .7f + .5f * off, off * 130 * k, 128);
	loop_at(&scrape, 1, rub * 150 * k, 128);
	loop_at(&turbo, .6f + .8f * blow, blow * blow * 45 * k, 128);
}
